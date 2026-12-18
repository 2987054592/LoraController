#include "datarecords.h"

#include "datamanager.h"
#include "recordmappers.h"

/* 数据域子 Service：业务编排归 Service（租借/归还连接），SQL 全部在 recordmappers.h。
 * 各方法模式统一：租借连接 → 构造 Mapper → 调用 → 归还连接。
 * 每个 Service 只碰自己那张表，不做跨表查询；template_id 由调用方传入并冗余落库。 */

/* ================= TaskRecordService ================= */

TaskRecordService::TaskRecordService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
{
}

qint64 TaskRecordService::create(qint64 templateId, const QString &templateName,
                                 TemplateType type, qint64 startedAtMs)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return -1;
    }
    TaskRecordMapper mapper(db);
    qint64 id = -1;
    mapper.insert(templateId, templateName, type, startedAtMs, id);
    m_dm->release(db);
    return id;
}

bool TaskRecordService::finish(qint64 taskId, qint64 finishedAtMs, int status,
                               const QString &summary)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TaskRecordMapper mapper(db);
    const bool ok = mapper.updateFinish(taskId, finishedAtMs, status, summary);
    m_dm->release(db);
    return ok;
}

QList<TaskRecordInfo> TaskRecordService::list(qint64 fromMs, qint64 toMs, qint64 templateId) const
{
    QList<TaskRecordInfo> out;
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    TaskRecordMapper mapper(db);
    out = mapper.selectRange(fromMs, toMs, templateId);
    m_dm->release(db);
    return out;
}

/* ================= ScanDataService ================= */

ScanDataService::ScanDataService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
{
}

bool ScanDataService::addHit(qint64 taskId, qint64 templateId, const HitSummary &hit,
                             qint64 capturedAtMs)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    ScanDataMapper mapper(db);
    const bool ok = mapper.upsertHit(taskId, templateId, hit, capturedAtMs);
    m_dm->release(db);
    return ok;
}

QList<HitSummary> ScanDataService::hitsForTask(qint64 taskId) const
{
    QList<HitSummary> out;
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    ScanDataMapper mapper(db);
    out = mapper.selectByTask(taskId);
    m_dm->release(db);
    return out;
}

/* ================= MonitorDataService ================= */

MonitorDataService::MonitorDataService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
{
}

bool MonitorDataService::addHit(qint64 taskId, qint64 templateId, const HitSummary &hit,
                                qint64 capturedAtMs)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    MonitorDataMapper mapper(db);
    const bool ok = mapper.upsertHit(taskId, templateId, hit, capturedAtMs);
    m_dm->release(db);
    return ok;
}

QList<HitSummary> MonitorDataService::hitsForTask(qint64 taskId) const
{
    QList<HitSummary> out;
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    MonitorDataMapper mapper(db);
    out = mapper.selectByTask(taskId);
    m_dm->release(db);
    return out;
}

int MonitorDataService::historyCountByTemplate(qint64 templateId, const QList<qint64> &taskIds) const
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return 0;
    }
    MonitorDataMapper mapper(db);
    const int count = mapper.countByTemplate(templateId, taskIds);
    m_dm->release(db);
    return count;
}

QList<MonitorHistoryRow> MonitorDataService::historyPageByTemplate(qint64 templateId, int offset,
                                                                   int limit,
                                                                   const QList<qint64> &taskIds) const
{
    QList<MonitorHistoryRow> out;
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    MonitorDataMapper mapper(db);
    out = mapper.selectPageByTemplate(templateId, offset, limit, taskIds);
    m_dm->release(db);
    return out;
}

bool MonitorDataService::removeHistoryGroup(qint64 templateId, quint32 freqHz,
                                            quint8 bw, quint16 sfBit,
                                            const QList<qint64> &taskIds)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    MonitorDataMapper mapper(db);
    const bool ok = mapper.removeGroupByTemplate(templateId, freqHz, bw, sfBit, taskIds);
    m_dm->release(db);
    return ok;
}

/* ================= GuardDataService ================= */

GuardDataService::GuardDataService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
{
}

bool GuardDataService::addCapture(qint64 taskId, qint64 templateId, const HitSummary &hit,
                                  const QByteArray &payload, qint64 capturedAtMs)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    GuardDataMapper mapper(db);
    const bool ok = mapper.upsertHit(taskId, templateId, hit, payload, capturedAtMs);
    m_dm->release(db);
    return ok;
}

QList<HitSummary> GuardDataService::capturesForTask(qint64 taskId) const
{
    QList<HitSummary> out;
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    GuardDataMapper mapper(db);
    out = mapper.selectByTask(taskId);
    m_dm->release(db);
    return out;
}

/* ================= TxDataService ================= */

TxDataService::TxDataService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
{
}

bool TxDataService::addTx(qint64 taskId, qint64 templateId, quint8 deviceId, quint8 chip,
                          const TxRequest &req, qint64 sentAtMs)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TxDataMapper mapper(db);
    const bool ok = mapper.insert(taskId, templateId, deviceId, chip, req, sentAtMs);
    m_dm->release(db);
    return ok;
}