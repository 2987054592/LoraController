#include "dataservice.h"

#include "datamanager.h"
#include "dbparamsource.h"
#include "datarecords.h"
#include "appservice.h"

#include <QDateTime>
#include <QSet>
#include <QSqlDatabase>

DataService::DataService(DataManager *dm, AppService *apps, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
    , m_apps(apps)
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

// ---- 候选芯片 ----

QList<ChipRef> DataService::onlineChips() const
{
    return m_apps ? m_apps->allOnlineChips() : QList<ChipRef>();
}

QList<ChipRef> DataService::candidateChips(qint64 templateId)
{
    QList<ChipRef> out;
    TemplateInfo info;
    if (!m_templateService->loadIdentity(templateId, info)) {
        return out;   // 模板不存在
    }
    if (info.type != TemplateType::Scan) {
        // 重点/控守条目表不带芯片，候选取"当前在线设备的全部芯片"。
        return onlineChips();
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

// ---- 模板启动 ----

qint64 DataService::startTemplateById(qint64 templateId)
{
    if (!m_apps) {
        return 0;
    }
    const QList<ChipRef> chips = candidateChips(templateId);
    if (chips.isEmpty()) {
        return 0;   // 无可用候选（扫描模板未登记芯片 / 设备全离线）
    }
    const bool ok = m_apps->startTemplate(m_dbSource, templateId, chips);
    return ok ? templateId : 0;
}

// ---- 会话/命中落库 ----

qint64 DataService::recordSession(qint64 templateId, const QString &name,
                                  TemplateType type, qint64 startedAtMs)
{
    m_lastRecordId = m_taskRecordService->create(templateId, name, type, startedAtMs);
    return m_lastRecordId;
}

bool DataService::finishSession(qint64 recordId, qint64 finishedAtMs,
                                int status, const QString &summary)
{
    return m_taskRecordService->finish(recordId, finishedAtMs, status, summary);
}

bool DataService::recordHit(RecordTableType table, qint64 taskId, qint64 templateId,
                            const HitSummary &hit, const QByteArray &payload)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    switch (table) {
    case RecordTableType::ScanData:
        return m_scanDataService->addHit(taskId, templateId, hit, now);
    case RecordTableType::MonitorData:
        return m_monitorDataService->addHit(taskId, templateId, hit, now);
    case RecordTableType::GuardData:
        return m_guardDataService->addCapture(taskId, templateId, hit, payload, now);
    }
    return false;
}