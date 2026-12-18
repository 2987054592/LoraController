#ifndef DATASERVICE_H
#define DATASERVICE_H

#include <QObject>
#include <QList>
#include <QByteArray>
#include <functional>

#include "templateservice.h"
#include "loracommonstruct.h"

class DataManager;
class DbParamSource;
class TaskRecordService;
class ScanDataService;
class MonitorDataService;
class GuardDataService;
class TxDataService;
class ITaskParamSource;
class ITaskParamSource;

// 命中落库的目标表，由上游（任务本身）明确指定，门面不猜。
enum class RecordTableType {
    ScanData,       // scan_data
    MonitorData,    // primary_monitor_data
    GuardData,      // guard_data
};

// 数据层业务门面（根层次）：外界只面对这一个数据 service。
// 内部持有并编排 TemplateService / 各记录 Service，UI 不碰子 service。
// 不跨表查询：模板域与数据域各自查询；表间关联由本门面在内存里按 id 串起来（先查 A 拿 id，再让 B 用它）。
class DataService : public QObject
{
    Q_OBJECT
public:
    explicit DataService(DataManager *dm, QObject *parent = nullptr);

    // ---- 模板用例 ----
    bool saveTemplate(TemplateInfo &info);                  // 新建/编辑身份
    bool loadTemplate(qint64 id, TemplateInfo &info);
    QList<TemplateInfo> templateList();                     // 全部模板（编辑/管理列表）
    QList<TemplateInfo> quickTemplateList();                // 快速启动列表（is_shortcut=1）
    bool removeTemplate(qint64 id);                         // 连带清理该模板的三类条目

    // ---- 策略（1:1，宏观层；与具体条目分开存）----
    bool saveScanProfile(const TemplateScanProfile &profile);
    bool saveMonitorProfile(const TemplateMonitorProfile &profile);
    bool saveGuardProfile(const TemplateGuardProfile &profile);
    TemplateScanProfile loadScanProfile(qint64 templateId);
    TemplateMonitorProfile loadMonitorProfile(qint64 templateId);
    TemplateGuardProfile loadGuardProfile(qint64 templateId);

    // ---- 条目集（全量替换；UI 编辑模板的参数录入端）----
    bool saveScanChannels(qint64 templateId, const QList<TemplateScanChannel> &items,
                          bool clearWhenEmpty = true);
    // 单颗芯片通道 + 关联 SF 开关，同一事务内一起落库（任一步失败整体回滚）
    bool saveScanChannel(qint64 templateId, const TemplateScanChannel &channel,
                         bool coverageAssoc);
    bool saveMonitorItems(qint64 templateId, const QList<TemplateMonitorItem> &items,
                          bool clearWhenEmpty = true);
    bool saveGuardItems(qint64 templateId, const QList<TemplateGuardItem> &items,
                        bool clearWhenEmpty = true);
    QList<TemplateScanChannel> loadScanChannels(qint64 templateId, bool all);
    QList<TemplateMonitorItem> loadMonitorItems(qint64 templateId, bool all);
    QList<TemplateGuardItem> loadGuardItems(qint64 templateId, bool all);

    // ---- 重点监测"已添加"页（分页在 SQL 里做，UI 只拿当前页）----
    int monitorItemCount(qint64 templateId) const;
    QList<TemplateMonitorItem> monitorItemPage(qint64 templateId,
                                               int offset, int limit) const;
    bool setMonitorItemEnabled(qint64 id, bool on);
    bool removeMonitorItem(qint64 id);

    // 在线芯片全集：当前在线设备的全部芯片（UI 在线表展示用，与模板无关）。
    // 数据层不依赖设备层：来源由组合根注入（AppService::allOnlineChips）。
    QList<ChipRef> onlineChips() const;

    // 候选芯片（纯 DB 读，不碰设备层）：扫描模板返回 template_scan_channel
    // （is_enable=1）登记的 (device_id, chip)（同芯片多行去重）；
    // 重点/控守条目不带芯片，返回空，由调用方（AppService）用在线全集补齐。
    QList<ChipRef> candidateChips(qint64 templateId) const;

    // 参数源访问器（唯一实现 DbParamSource，读 db）。模板启动流程由 AppService
    // 编排：候选/在线校验归 AppService，本类只供数据——依赖方向 app→data 单向。
    ITaskParamSource *paramSource() const;

    // ---- 会话/命中落库（由 SessionRecordBridge 桥接调用）----
    qint64 recordSession(qint64 templateId, const QString &name,
                         TemplateType type, qint64 startedAtMs);
    bool finishSession(qint64 recordId, qint64 finishedAtMs,
                       int status, const QString &summary);
    // 命中落库：表类型由上游按命中帧 phase 决定（1=SCAN 2=MONITOR 3=GUARD，
    // 见 SessionRecordBridge）；recordId 是 task_record.id（会话记录 id）——
    // DB 的 task_id 列存的即它，形参由 taskId 更名以消歧（旧名让人误以为是
    // TaskManager 的内存 taskId）。命中表 task 键控，不冗余 template_id。
    bool recordHit(RecordTableType table, qint64 recordId,
                   const HitSummary &hit, const QByteArray &payload = QByteArray());

    // ---- 任务记录查询（task_record，任务搜索页按启动时间筛选）----
    // templateId<=0 表示不限模板；返回"最近启动在前"的倒序列表
    QList<TaskRecordInfo> taskRecords(qint64 fromMs, qint64 toMs, qint64 templateId = -1) const;

    // ---- 命中历史查询（三表统一视图：scan/monitor/guard，dataType 区分，SQL 在 HistoryMapper）----
    // 归属解析在本类完成：taskIds 为空时按 templateId 从 task_record 取该模板全部会话
    // （含进行中）；非空时用调用方勾选的会话集合。列表按"同频同 BW 同 SF"去重。
    int monitorHistoryCount(qint64 templateId,
                            const QList<qint64> &taskIds = QList<qint64>()) const;
    QList<MonitorHistoryRow> monitorHistoryPage(qint64 templateId, int offset, int limit,
                                                const QList<qint64> &taskIds = QList<qint64>()) const;
    bool removeMonitorHistoryGroup(quint32 freqHz, quint8 bw, quint16 sfBit,
                                   const QList<qint64> &taskIds, int dataType);

    // 数据库是否可用（初始化失败时落库静默失败，UI 需要显式提示）
    bool isDbAvailable() const;

    // 注入在线芯片来源（组合根装配时调用，替代原先对 AppService 的直接依赖）
    void setOnlineChipSource(std::function<QList<ChipRef>()> source)
    {
        m_onlineChips = std::move(source);
    }

private:
    DataManager *m_dm = nullptr;            // 使用，不拥有
    std::function<QList<ChipRef>()> m_onlineChips;   // 在线芯片来源（组合根注入，不拥有）

    TemplateService *m_templateService = nullptr;
    DbParamSource *m_dbSource = nullptr;    // 参数源唯一实现（读 db），随本对象回收
    TaskRecordService *m_taskRecordService = nullptr;
    ScanDataService *m_scanDataService = nullptr;
    MonitorDataService *m_monitorDataService = nullptr;
    GuardDataService *m_guardDataService = nullptr;
    TxDataService *m_txDataService = nullptr;
};

#endif // DATASERVICE_H