#ifndef APPSERVICE_H
#define APPSERVICE_H

#include <QObject>
#include <QString>
#include <QList>
#include <atomic>
#include <functional>

#include "loracommonstruct.h"
#include "tasktemplate.h"
#include "tasktypes.h"

class DeviceManager;
class TcpManager;
class TaskManager;
class DataService;
class ITaskParamSource;

// UI 展示用的设备摘要：只读，不作为命令句柄。
struct DeviceSummary {
    DeviceId id = 0;
    bool online = false;
    quint8 mcuId = 0;
    QString fwVersion;
    quint8 chipCount = 0;
};

// 单芯片状态摘要：UI 展示用，字段取自固件上报的 lora_ap_stat_t。
struct ChipStatusSummary {
    quint8  chip = 0;
    quint8  kind = 0;            // 当前任务类型（ap_lora_packet_type_t）
    quint8  phase = 0;
    quint8  result = 0;
    bool    running = false;
    quint8  errCode = 0;
    quint32 tableLen = 0;
    quint32 roundCnt = 0;
    quint32 roundLimit = 0;      // 0 = 无限轮
    quint32 hits = 0;
    quint32 curIdx = 0;
    quint32 tickMs = 0;
};

// UI 用例入口：只暴露“查设备 / 开任务 / 停任务”等用例。
class AppService : public QObject
{
    Q_OBJECT
public:
    // 模板启动异步回调：tplId>0 成功；0 失败，失败原因经 error 透出。
    // 回调在主线程（UI）执行，可直接弹窗/刷新页面。
    using SessionStartDone = std::function<void(qint64 tplId, const QString &error)>;

    explicit AppService(DeviceManager *devices, TcpManager *tcp,
                        TaskManager *tasks, DataService *data,
                        QObject *parent = nullptr);

    int  deviceCount() const;
    // 全部在线设备的摘要（异步门面：T4 组装、结果回投主线程回调执行）。
    // 设备状态由 DeviceManager 在 T4 更新，UI 不得同步直调本对象读取业务状态。
    void devicesAsync(const std::function<void(const QList<DeviceSummary> &devs)> &done);
    // 全部在线设备的全部芯片（device_chip_item 候选过滤的"在线全集"来源）
    // 仅限 T4 内联使用（启动模板/候选校验），UI 不得直接调用（跨线程）。
    QList<ChipRef> allOnlineChips() const;
    // 全部在线设备的全部芯片（异步门面：T4 读取、结果回投主线程回调执行）。
    // 模板在线表等 UI 用例入口；不再经 DataService 中转（设备层职责回归 AppService）。
    void onlineChipsAsync(const std::function<void(const QList<ChipRef> &)> &done);

    bool queryDeviceInfo(DeviceId id,
                         std::function<void(bool ok, int errorCode,
                                            const DeviceSummary &info)> cb);

    // 查询某台设备的全部芯片运行状态（CH_STATUS 主动查询）。
    // sentDone：帧是否写进 TCP 的结果（异步回投，仅当 sendFrame 执行时才有值）；
    // 留给需要"查询下发失败"即时提示的调用方订阅，不订阅则忽略。
    bool queryChStatus(DeviceId id,
                       std::function<void(bool ok, int errorCode,
                                          const QList<ChipStatusSummary> &chips)> cb,
                       std::function<void(bool sent)> sentDone = {});

    // 异步查询门面：本对象在 T4，此调用立即返回；
    // 查询发下达 T4 执行，ACK 与发送结果都回投主线程（UI）执行回调。
    // sentDone(false) 含"设备不在线/入队失败"两种情况，UI 直接据其提示。
    void queryChStatusAsync(DeviceId id,
                            std::function<void(bool ok, int errorCode,
                                               const QList<ChipStatusSummary> &chips)> cb,
                            std::function<void(bool sent)> sentDone = {});

    // 任务用例：创建任务并返回 taskId；0 表示失败。
    // Launch = 请求 + 目标候选集（一一对应），候选必须非空。
    qint64 submitScan(const ScanLaunch &launch);
    qint64 submitMonitor(const RxLaunch &launch);
    // 运行时升级：扫描命中 → 重点扫描（MonitorScanTask）；候选集由调用方继承原任务。
    qint64 submitMonitorScan(const RxLaunch &launch, const MonitorScanPlan &plan);
    qint64 submitGuard(const RxLaunch &launch);
    qint64 submitTx(const TxLaunch &launch);
    // 直连发射：不建任务、不排队、不占会话，直接把 TX_REQ 发到指定设备/芯片。
    // 用于"一边让某颗芯片持续发包、一边跑模板会话"的测试场景；
    // 停止用 stopTxDirect。返回值只代表帧是否发出，不代表固件 ACK。
    bool sendTxDirect(DeviceId id, const TxRequest &req,
                      std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool stopTxDirect(DeviceId id, quint8 chip);
    // 开局只传一种任务列表，类型由模板决定；升级任务由运行时按命中频点派生。
    bool startTemplate(const TaskTemplate &tpl, const QList<ScanLaunch> &launches);
    bool startTemplate(const TaskTemplate &tpl, const QList<GuardLaunch> &guardItems);
    // 参数源统一入口（唯一实现 DbParamSource：全部参数从 db 读）。
    // templateId：当前会话的模板；candidates：目标芯片（调用方给，来源只管参数）。
    // 按模板类型装载条目（Primary 混合下发：按 historyType 分流两类任务）。
    // 候选回填后统一校验"任一目标设备不在线即拒绝"（只校验 is_enable=1 的条目，
    // TemplateService 装载时已过滤），失败原因经 error 透出给 UI。
    bool startTemplate(ITaskParamSource *src, qint64 templateId,
                       const QList<ChipRef> &candidates, QString *error = nullptr);

    // 异步门面（阶段一，T4 实时业务链已搬出主线程）：
    // 调用立即返回；业务链（查库+建任务+下发）投递到 T4 执行，
    // 完成结果经 done 回调回投主线程。UI 页面只做单层回调，不感知线程。
    void startTemplateByIdAsync(qint64 templateId, SessionStartDone done = {});

    // 芯片禁止任务策略：整体设置一批，UI 传入
    // {设备id, 芯片id, 该芯片禁止做的任务类型列表}。
    // fire-and-forget 异步门面：投递 T4 执行，不等待、不取回。
    void setChipTaskPolicies(const QList<ChipTaskPolicy> &policies);
    void clearChipTaskPolicies();
    // 异步读当前策略：回投主线程回调执行（同 devicesAsync 模式）。
    void chipTaskPoliciesAsync(
        const std::function<void(const QList<ChipTaskPolicy> &policies)> &done);
    // 异步停止会话：立即返回，停止逻辑投递到 T4 执行（TaskManager::stopSession）。
    void stopSessionAsync();
    // 当前会话模板 id 快照：T4 在 sessionChanged 时刻刷新原子快照，
    // 主线程 UI 可随时原子读；无会话返回 -1。
    qint64 currentTemplateId() const { return m_currentTemplateId.load(); }
    // 当前会话的模板类型：命中落库时按类型选记录表
    TemplateType currentTemplateType() const;
    // 某颗芯片当前正在跑的任务 id（0 = 没有）
    qint64 runningTaskId(DeviceId id, quint8 chip) const;
    bool cancelTask(qint64 taskId);
    bool stopTask(qint64 taskId);
    void stopAllTasks();

    // 兼容旧入口：内部统一走 TaskManager。
    bool startScan(DeviceId id, const ScanRequest &req,
                   std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool stopTask(DeviceId id, quint8 chip);

signals:
    void deviceAdded(DeviceId id);
    void deviceRemoved(DeviceId id);
    void deviceBound(DeviceId id);
    void deviceInfoChanged(DeviceId id);
    void hitReceived(const HitSummary &hit);
    void taskFinished(const TaskSummary &task);
    void taskAborted(DeviceId id, quint8 chip, int errorCode);
    void taskQueued(qint64 taskId, int taskType);
    void taskStarted(qint64 taskId, int taskType);
    void taskDone(qint64 taskId, DeviceId id, quint8 chip, quint32 hits);
    void taskFailed(qint64 taskId, DeviceId id, quint8 chip, int errorCode);
    void sessionChanged(qint64 sessionId, bool active,
                        qint64 templateId, int templateType,
                        const QString &templateName);
    void sessionEnded(qint64 sessionId, int status);   // 会话收尾（转发 TaskManager，落库桥消费）
    void listenError(const QString &errorString);

private:
    // 启动核心（候选已备好）：参数源装载 + 建任务 + 下发 + 在线校验，同步执行。
    // 两个门面共用——同步门面在主线程读候选后直调；异步门面由主线程读候选、
    // 结果回投 T4 后直调。核心内部只碰 T4 亲和对象（m_tasks/m_devices）与
    // 线程安全的 m_paramSource，绝不触碰主线程 DataService，可在 T4 安全执行。
    qint64 startTemplateByIdCore(qint64 templateId, const QList<ChipRef> &dbCandidates,
                                 QString *error);

    DeviceManager *m_devices = nullptr;   // 使用，不拥有
    TcpManager *m_tcp = nullptr;          // 使用，不拥有
    TaskManager *m_tasks = nullptr;       // 使用，不拥有
    DataService *m_data = nullptr;        // 使用，不拥有（模板启动：候选/参数源）
    // 参数源指针：DataService::paramSource() 构造期缓存一次（组合根装配在
    // 主线程完成，门面 getter 不必每次启动都在 T4 直调主线程对象）。对象自身
    // 线程安全（无状态，仅依赖入参 + TemplateService），可放心在 T4 使用。
    ITaskParamSource *m_paramSource = nullptr;
    // 当前会话模板 id 原子快照：sessionChanged 转发时在 T4 上刷新，主线程直接读。
    std::atomic<qint64> m_currentTemplateId{-1};
};

#endif // APPSERVICE_H