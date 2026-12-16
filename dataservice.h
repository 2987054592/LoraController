#ifndef DATASERVICE_H
#define DATASERVICE_H

#include <QObject>
#include <QList>
#include <QByteArray>

#include "templateservice.h"
#include "loracommonstruct.h"

class DataManager;
class AppService;
struct DeviceSummary;
class DbParamSource;
class TaskRecordService;
class ScanDataService;
class MonitorDataService;
class GuardDataService;
class TxDataService;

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
    explicit DataService(DataManager *dm, AppService *apps, QObject *parent = nullptr);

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

    // 在线芯片全集：当前在线设备的全部芯片（UI 在线表展示用，与模板无关）。
    QList<ChipRef> onlineChips() const;

    // 候选芯片：由模板类型决定来源，调用方不再传入（避免"空列表"二义）。
    //   Scan            → 配置库 template_scan_channel（is_enable=1）登记的 (device_id, chip)
    //   Primary / DMRx  → 当前在线设备的全部芯片（条目表不带芯片）
    QList<ChipRef> candidateChips(qint64 templateId);

    // 装载模板 → DbParamSource 从 db 装载条目 → 统一入口 startTemplate(src, templateId, candidates)。
    // 候选芯片由本方法按模板类型从 db/在线设备取。返回模板 id（>0 成功；0 模板不存在/无可用芯片）。
    qint64 startTemplateById(qint64 templateId);

    // ---- 会话/命中落库（由组合根接线调用）----
    qint64 recordSession(qint64 templateId, const QString &name,
                         TemplateType type, qint64 startedAtMs);
    bool finishSession(qint64 recordId, qint64 finishedAtMs,
                       int status, const QString &summary);
    // 命中落库：表类型由上游明确；templateId 冗余落库，避免后续按模板查询时跨表。
    bool recordHit(RecordTableType table, qint64 taskId, qint64 templateId,
                   const HitSummary &hit, const QByteArray &payload = QByteArray());

    // 最近一次会话记录 id（TaskManager 创建会话后写入，供命中落库关联）。
    qint64 lastRecordId() const { return m_lastRecordId; }

private:
    DataManager *m_dm = nullptr;            // 使用，不拥有
    AppService *m_apps = nullptr;           // 使用，不拥有（startTemplate 任务门面 / 在线芯片）

    TemplateService *m_templateService = nullptr;
    DbParamSource *m_dbSource = nullptr;    // 参数源唯一实现（读 db），随本对象回收
    TaskRecordService *m_taskRecordService = nullptr;
    ScanDataService *m_scanDataService = nullptr;
    MonitorDataService *m_monitorDataService = nullptr;
    GuardDataService *m_guardDataService = nullptr;
    TxDataService *m_txDataService = nullptr;

    qint64 m_lastRecordId = -1;
};

#endif // DATASERVICE_H