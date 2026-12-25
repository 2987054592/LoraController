#ifndef TASKMANAGER_H
#define TASKMANAGER_H

#include <QObject>
#include <QHash>
#include <QTimer>
#include <memory>
#include <unordered_map>

#include <QList>

#include "abstracttask.h"
#include "garrisonmanager.h"
#include "itaskcontext.h"
#include "taskdispatcher.h"
#include "loracommonstruct.h"
#include "tasktemplate.h"

// 会话：当前只支持一个模板会话（A 方案）。
struct TaskSession {
    qint64 id = 0;
    qint64 templateId = -1;
    QString templateName;
    TemplateType templateType = TemplateType::Unknown;
    qint64 startedMs = 0;
    qint64 endedMs = 0;
    bool active = false;
    int taskCount = 0;
};

// 会话开局任务重建快照（§16.4 第二步落盘）：startTemplate 建任务时登记，
// 自然收尾后按快照原样重建同一任务（永动语义）。type 判别三种开局任务，
// 未用字段保持默认；升级链派生任务（SignalTaskTracker 派发）不在此表——tracker 自管。
struct OpeningSnapshot {
    TaskType type = TaskType::Tx;       // 仅作枚举标签；Tx 无开局任务，默认占位
    ScanLaunch        scan;             // Scan 会话
    MonitorScanLaunch monitor;          // Primary 会话（正式归并 plan；isCrProbe 探测不登记）
    GuardLaunch       guard;            // DMRx 会话（execTimes=0 常驻不登记）
};

// 任务管理器：任务唯一所有者，负责创建、调度、运行表、超时与收尾。
// 回调只传 taskId；任务移除后查不到，迟到回调自动失效。
class TaskManager : public QObject, public ITaskContext
{
    Q_OBJECT
public:
    explicit TaskManager(ITaskCommandPort *port, QObject *parent = nullptr);

    // Launch = 请求 + 目标候选集，一一对应；候选必须非空。
    qint64 submitScan(const ScanLaunch &launch);
    qint64 submitMonitor(const RxLaunch &launch);
    // 升级链入口：运行时按命中频点派生重点扫描（MonitorScanTask，pollParam 组合表遍历）。
    // 与 startTemplate(Primary) 的区别：开局 / 运行时升级；参数组织由 SignalTaskTracker 负责。
    qint64 submitMonitorScan(const RxLaunch &launch, const MonitorScanPlan &plan);
    qint64 submitGuard(const RxLaunch &launch);
    // 开局控守保真重建：同测点归并 plan 直接重提（不走 buildLaunchPlan 退化展开），
    // §16.4 第二步落盘 resubmitOpening 用；历史双参构造的等价公开入口。
    // 语义与单参 submitGuard(_) 相同：候选非空 → beginSessionIfNeeded + enqueue。
    qint64 submitGuard(const RxLaunch &launch, const MonitorScanPlan &plan);
    qint64 submitTx(const TxLaunch &launch);

    // 开局只按模板类型收一种任务列表：Scan 模板配 ScanLaunch；
    // Primary → MonitorScanTask，DMRx → GuardTask（同为 plan 下发单元，按 tpl.type 分发）。
    // 升级任务（扫描→检测等）不从这里传，由运行时按命中频点派生。
    bool startTemplate(const TaskTemplate &tpl, const QList<ScanLaunch> &launches);
    bool startTemplate(const TaskTemplate &tpl, const QList<GuardLaunch> &guardItems);   // DMRx → GuardTask
    // Primary 条目化下发：全部条目 → MonitorScanTask（historyType=0 扫描导入 → launch + pollParam 组合表；
    // historyType!=0 参数已知 → 参数源已按测点归并成一张 plan，一测点一任务遍历），不再分两类任务。
    bool startTemplate(const TaskTemplate &tpl,
                       const QList<MonitorScanLaunch> &scanItems);
    void stopSession();

    bool stopTask(qint64 taskId);
    bool cancelTask(qint64 taskId);
    void stopAll();

    int queuedCount() const;
    int runningCount() const;
    bool sessionActive() const { return m_session.active; }
    qint64 sessionId() const { return m_session.id; }
    qint64 currentTemplateId() const;
    // 当前会话的模板类型：命中落库时按类型选记录表
    TemplateType currentTemplateType() const;
    qint64 runningTaskId(DeviceId deviceId, quint8 chip) const;
    // CR 探测标记查询（上位机侧标记）：当前芯片运行任务是否为重点扫描 CR 探测子任务。
    // SignalTaskTracker 据排除探测命中的升级计数/参数确认；0 任务等查不到时返回 false。
    bool runningMonitorScanIsCrProbe(DeviceId deviceId, quint8 chip) const;

    // 弹性芯片查询：升级链派生重点任务时的候选来源（SignalTaskTracker 用）。
    // allOnlineChips 由调用方从 DeviceManager 组装（设备在线 × CH_STATUS 实时回填的芯片清单）。
    QList<ChipRef> elasticChips(const QList<ChipRef> &allOnlineChips) const
    {
        return m_garrison.elasticChips(allOnlineChips);
    }

    // 整体设置芯片禁止任务策略：UI 一次传入一批 ChipTaskPolicy。
    void setChipTaskPolicies(const QList<ChipTaskPolicy> &policies);
    void clearChipTaskPolicies();
    const QList<ChipTaskPolicy> &chipTaskPolicies() const { return m_chipPolicies; }

    // ITaskContext：任务查询 + 调度策略查询
    AbstractTask *taskById(qint64 taskId) const override;
    bool isChipTaskAllowed(quint8 deviceId, quint8 chip, int taskType) const override;

    // 由 AppService 从 DeviceManager 信号转发进来
    void onChipTaskFinished(DeviceId deviceId, quint8 chip, const lora_ap_stat_t &stat);
    void onChipTaskAborted(DeviceId deviceId, quint8 chip, int errorCode);
    void onDeviceRemoved(DeviceId deviceId);
    // 会话中设备上线：登记范围内的新芯片自动进入 replan 候选，动态扩核/换核。
    // 与 onDeviceRemoved 共用同一 replanScanChannels 入口（上线并入 / 离线剔出一体化）。
    void onDeviceAdded(DeviceId deviceId);
    void stopRunningTasksByType(DeviceId deviceId, int taskType);

signals:
    void taskQueued(qint64 taskId, int taskType);
    void taskStarted(qint64 taskId, int taskType);
    void taskDone(qint64 taskId, DeviceId deviceId, quint8 chip, quint32 hits);
    void taskFailed(qint64 taskId, DeviceId deviceId, quint8 chip, int errorCode);
    // 会话状态；active=true 时附带模板完整信息（§24 拆 T2 反向读）：
    // 升级后的 SessionRecordBridge/T2 由信号直接拿模板，不再回头跨对象问 currentTemplateId。
    void sessionChanged(qint64 sessionId, bool active,
                        qint64 templateId, int templateType,
                        const QString &templateName);
    void sessionEnded(qint64 sessionId, int status);   // 会话收尾（status 沿用 TaskState int 值）
    // 温和停止（§16.4 拍板 B）：UI 停止按钮 → 断链信号。SignalTaskTracker 收到后
    // 把全登记条目打 CreateDown，等在跑任务自然收尾转 Shutdown 不再续派。
    void sessionGracefulStop();

private:
    qint64 addTask(std::unique_ptr<AbstractTask> task);
    void beginSessionIfNeeded();
    void beginSession(const TaskTemplate &tpl);
    void endSessionIfIdle();
    // 会话收尾的唯一路径：驻守清账（garrison.leave）只写在这里——自然结束与手动
    // 停止都必须走本函数，避免"自然结束不 leave、stopSession 又被 active 早退
    // 挡住"的永久驻守泄漏（驻守芯片此后被禁重点任务，只能重启进程恢复）。
    void endSession(int status);
    void finishTask(qint64 taskId, TaskState state, int errorCode, quint32 hits);
    // 开局任务自然收尾 → 按快照重建同一任务；失败（快照缺失/温和停止）返回 0。
    // 只有开机三项（Scan/Primary/DMRx）开局任务会命中快照表，升级链任务不在此列。
    qint64 resubmitOpening(const OpeningSnapshot &snap);
    qint64 takeRunning(DeviceId deviceId, quint8 chip);
    // 通道资源动态 replan（上线/离线统一入口，对齐 New replanScanChannels）：
    // 候选 = 模板登记可扫芯片 ∩ 在线全集，previewCore → 让位（停卸任核心上的任务）
    // → commitCore 三段式提交。稳定化在 previewCore 内保证核心方案不抖。
    void replanScanChannels();
    void checkTimeouts();
    static qint64 nowMs();

    ITaskCommandPort *m_port = nullptr;
    TaskDispatcher *m_dispatcher = nullptr;
    TaskSession m_session;
    std::unordered_map<qint64, std::unique_ptr<AbstractTask>> m_tasks;
    QHash<quint64, qint64> m_running;   // chipKey -> taskId
    QList<ChipTaskPolicy> m_chipPolicies;   // 芯片禁止任务策略（整体）
    GarrisonManager m_garrison;             // 驻守芯片（扫描会话占用，禁重点任务）
    // 会话级模板登记范围（常驻）：startTemplate(Scan) 聚合时保存原始登记芯片，
    // 动态 replan 用它 ∩ 在线全集重建候选（上线设备天然进候选、离线设备自动剔除）；
    // 与 m_sessionScanPool 的区别：m_sessionScanPool 是某次 replan 后的 **结果快照**，
    // 登记范围是 **输入基准**，两者都随会话结束清账。
    QList<ChipRef> m_templateScanChips;
    // 会话级扫描候选池快照：startTemplate(Scan) 聚合时保存，供设备离线动态 replan
    // 复用（onDeviceRemoved 剔设备后 selectCore 重排）；会话结束随 leave 一起清账。
    QList<ChipRef> m_sessionScanPool;
    quint8 m_sessionMinCad = 1;
    QTimer *m_timeoutTimer = nullptr;
    qint64 m_nextTaskId = 1;
    qint64 m_nextSessionId = 0;
    // 会话温和停止标记（§16.4 拍板 B）：stopSession 置位后，开局任务
    // 收尾一律不再重建、常驻任务物理停止，有限任务自然跑完即断链。
    bool m_gracefulStop = false;
    // 会话开局任务重建快照：taskId → 快照。startTemplate 登记；finishTask 自然收尾
    // 命中即重建并迁移条目到新任务 id；endSession 清账。升级链任务不在此表。
    QHash<qint64, OpeningSnapshot> m_openingSnapshots;
};

#endif // TASKMANAGER_H