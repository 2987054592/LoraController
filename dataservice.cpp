#include "dataservice.h"

#include "datamanager.h"
#include "dbparamsource.h"
#include "datarecords.h"
#include "itaskparamsource.h"

#include <QDateTime>
#include <QSet>
#include <QSqlDatabase>

DataService::DataService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
{
    m_templateService    = new TemplateService(dm, this);
    m_dbSource           = new DbParamSource(m_templateService);   // 参数源唯一实现：读 db
    m_taskRecordService  = new TaskRecordService(dm, this);
    m_scanDataService    = new ScanDataService(dm, this);
    m_monitorDataService = new MonitorDataService(dm, this);
    m_guardDataService   = new GuardDataService(dm, this);
    m_txDataService      = new TxDataService(dm, this);
}

// ---- 模板用例 ----

bool DataService::saveTemplate(TemplateInfo &info)
{
    return m_templateService->saveIdentity(info);
}

bool DataService::loadTemplate(qint64 id, TemplateInfo &info)
{
    return m_templateService->loadIdentity(id, info);
}

QList<TemplateInfo> DataService::templateList()
{
    return m_templateService->listAll();
}

QList<TemplateInfo> DataService::quickTemplateList()
{
    return m_templateService->listShortcut();
}

bool DataService::removeTemplate(qint64 id)
{
    return m_templateService->remove(id);
}

// ---- 条目集 ----

bool DataService::saveScanProfile(const TemplateScanProfile &profile)
{
    return m_templateService->saveScanProfile(profile);
}

bool DataService::saveMonitorProfile(const TemplateMonitorProfile &profile)
{
    return m_templateService->saveMonitorProfile(profile);
}

bool DataService::saveGuardProfile(const TemplateGuardProfile &profile)
{
    return m_templateService->saveGuardProfile(profile);
}

TemplateScanProfile DataService::loadScanProfile(qint64 templateId)
{
    return m_templateService->loadScanProfile(templateId);
}

TemplateMonitorProfile DataService::loadMonitorProfile(qint64 templateId)
{
    return m_templateService->loadMonitorProfile(templateId);
}

bool DataService::saveMonitorScanParam(const TemplateMonitorScanParam &param)
{
    return m_templateService->saveMonitorScanParam(param);
}

TemplateMonitorScanParam DataService::loadMonitorScanParam(qint64 templateId)
{
    return m_templateService->loadMonitorScanParam(templateId);
}

TemplateGuardProfile DataService::loadGuardProfile(qint64 templateId)
{
    return m_templateService->loadGuardProfile(templateId);
}

bool DataService::saveScanChannels(qint64 templateId, const QList<TemplateScanChannel> &items,
                                   bool clearWhenEmpty)
{
    return m_templateService->saveScanChannels(templateId, items, clearWhenEmpty);
}

bool DataService::saveScanChannel(qint64 templateId, const TemplateScanChannel &channel,
                                  bool coverageAssoc)
{
    return m_templateService->saveScanChannel(templateId, channel, coverageAssoc);
}

bool DataService::saveMonitorItems(qint64 templateId, const QList<TemplateMonitorItem> &items,
                                   bool clearWhenEmpty)
{
    return m_templateService->saveMonitorItems(templateId, items, clearWhenEmpty);
}

bool DataService::saveGuardItems(qint64 templateId, const QList<TemplateGuardItem> &items,
                                 bool clearWhenEmpty)
{
    return m_templateService->saveGuardItems(templateId, items, clearWhenEmpty);
}

QList<TemplateScanChannel> DataService::loadScanChannels(qint64 templateId, bool all)
{
    return m_templateService->loadScanChannels(templateId, all);
}

QList<TemplateMonitorItem> DataService::loadMonitorItems(qint64 templateId, bool all)
{
    return m_templateService->loadMonitorItems(templateId, all);
}

QList<TemplateGuardItem> DataService::loadGuardItems(qint64 templateId, bool all)
{
    return m_templateService->loadGuardItems(templateId, all);
}

// ---- 重点监测"已添加"页 ----

int DataService::monitorItemCount(qint64 templateId) const
{
    return m_templateService->monitorItemCount(templateId);
}

QList<TemplateMonitorItem> DataService::monitorItemPage(qint64 templateId,
                                                        int offset, int limit) const
{
    return m_templateService->monitorItemPage(templateId, offset, limit);
}

bool DataService::setMonitorItemEnabled(qint64 id, bool on)
{
    return m_templateService->setMonitorItemEnabled(id, on);
}

bool DataService::removeMonitorItem(qint64 id)
{
    return m_templateService->removeMonitorItem(id);
}

// ---- 候选芯片 ----

QList<ChipRef> DataService::onlineChips() const
{
    // 来源由组合根注入（AppService::allOnlineChips）；未注入时视为空。
    return m_onlineChips ? m_onlineChips() : QList<ChipRef>();
}

QList<ChipRef> DataService::candidateChips(qint64 templateId) const
{
    QList<ChipRef> out;
    TemplateInfo info;
    if (!m_templateService->loadIdentity(templateId, info)) {
        return out;   // 模板不存在
    }
    if (info.type != TemplateType::Scan) {
        // 重点/控守条目表不带芯片：返回空，由调用方（AppService）用在线全集补齐。
        return out;
    }
    // 扫描模板：芯片登记在 template_scan_channel（一行 = 一颗芯片），只取 is_enable=1。
    QSet<quint64> seen;
    const QList<TemplateScanChannel> rows = m_templateService->loadScanChannels(templateId, false);
    for (const TemplateScanChannel &it : rows) {
        const ChipRef ref{it.deviceId, it.chip};
        const quint64 key = chipKey(ref);
        if (seen.contains(key)) {
            continue;   // 同芯片多行去重，一颗芯片只算一个候选
        }
        seen.insert(key);
        out.append(ref);
    }
    return out;
}

ITaskParamSource *DataService::paramSource() const
{
    return m_dbSource;
}

bool DataService::isDbAvailable() const
{
    return m_dm && m_dm->isReady();
}

// ---- 控守"已添加"页（分页 + 单行启停/删除）----

int DataService::guardItemCount(qint64 templateId) const
{
    return m_templateService->guardItemCount(templateId);
}

QList<TemplateGuardItem> DataService::guardItemPage(qint64 templateId,
                                                    int offset, int limit) const
{
    return m_templateService->guardItemPage(templateId, offset, limit);
}

bool DataService::setGuardItemEnabled(qint64 id, bool on)
{
    return m_templateService->setGuardItemEnabled(id, on);
}

bool DataService::removeGuardItem(qint64 id)
{
    return m_templateService->removeGuardItem(id);
}

// ---- 会话/命中落库 ----

qint64 DataService::recordSession(qint64 templateId, const QString &name,
                                  TemplateType type, qint64 startedAtMs)
{
    // 会话记录 id 由调用方（SessionRecordBridge）持有并随会话收尾失效；
    // 本类不再保存"最近一次 id"（旧实现从不复位，会污染下一会话的命中归属）。
    return m_taskRecordService->create(templateId, name, type, startedAtMs);
}

bool DataService::finishSession(qint64 recordId, qint64 finishedAtMs,
                                int status, const QString &summary)
{
    return m_taskRecordService->finish(recordId, finishedAtMs, status, summary);
}

bool DataService::recordHit(RecordTableType table, qint64 recordId,
                            const HitSummary &hit, const QByteArray &payload)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    switch (table) {
    case RecordTableType::ScanData:
        return m_scanDataService->addHit(recordId, hit, now);
    case RecordTableType::MonitorData:
        return m_monitorDataService->addHit(recordId, hit, now);
    case RecordTableType::GuardData:
        return m_guardDataService->addCapture(recordId, hit, payload, now);
    }
    return false;
}

// ---- 任务记录查询（按启动时间筛选，任务搜索页用）----

QList<TaskRecordInfo> DataService::taskRecords(qint64 fromMs, qint64 toMs, qint64 templateId) const
{
    return m_taskRecordService->list(fromMs, toMs, templateId);
}

QList<TaskRecordInfo> DataService::taskRecordsByIds(const QList<qint64> &ids) const
{
    return m_taskRecordService->listByIds(ids);
}

// ---- 命中历史查询（三张主表 UNION ALL；按选中的任务 id 集合查询）----

int DataService::monitorHistoryCount(const QList<qint64> &taskIds,
                                     const MonitorHistoryFilter &filter) const
{
    if (taskIds.isEmpty()) {
        return 0;
    }
    return m_monitorDataService->historyCount(taskIds, filter);
}

QList<MonitorHistoryRow> DataService::monitorHistoryPage(const QList<qint64> &taskIds,
                                                          const MonitorHistoryFilter &filter,
                                                          int offset, int limit) const
{
    if (taskIds.isEmpty()) {
        return {};
    }
    return m_monitorDataService->historyPage(taskIds, filter, offset, limit);
}

QList<HitDetailRow> DataService::monitorHistoryDetails(qint64 mainId, int dataType) const
{
    if (mainId <= 0) {
        return {};
    }
    return m_monitorDataService->historyDetails(mainId, dataType);
}

bool DataService::removeMonitorHistoryGroup(qint64 mainId, int dataType)
{
    if (mainId <= 0) {
        return false;
    }
    return m_monitorDataService->removeHistoryGroup(mainId, dataType);
}