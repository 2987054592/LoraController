#include "datarecords.h"

#include "datamanager.h"
#include "recordmappers.h"

/* 数据域子 Service：业务编排归 Service（租借/归还连接），SQL 全部在 recordmappers.h。
 * 各方法模式统一：租借连接 → 构造 Mapper → 调用 → 归还连接。
 * 每个 Service 只碰自己那对表（主表 + 明细表）；命中表 task 键控（不冗余 template_id），
 * 模板/时间归属统一由 task_record 解析，历史统一查询走 HistoryMapper。 */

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

QList<TaskRecordInfo> TaskRecordService::listByIds(const QList<qint64> &ids) const
{
    QList<TaskRecordInfo> out;
    if (ids.isEmpty()) {
        return out;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    TaskRecordMapper mapper(db);
    out = mapper.selectByIds(ids);
    m_dm->release(db);
    return out;
}

/* ================= ScanDataService ================= */

ScanDataService::ScanDataService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
{
}

bool ScanDataService::addHit(qint64 taskId, const HitSummary &hit,
                             qint64 capturedAtMs)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    ScanDataMapper mapper(db);
    const bool ok = mapper.upsertHit(taskId, hit, hit.payload, capturedAtMs);
    m_dm->release(db);
    return ok;
}

bool ScanDataService::addHitInTxn(const QSqlDatabase &db, qint64 taskId,
                                  const HitSummary &hit, const QByteArray &payload,
                                  qint64 capturedAtMs)
{
    // 调用方（§24 T2 批量 flush）持有该连接与事务，本方法不 acquire/release、不碰事务。
    ScanDataMapper mapper(db);
    return mapper.upsertHitInTxn(taskId, hit, payload, capturedAtMs);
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

bool MonitorDataService::addHit(qint64 taskId, const HitSummary &hit,
                                qint64 capturedAtMs)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    MonitorDataMapper mapper(db);
    const bool ok = mapper.upsertHit(taskId, hit, hit.payload, capturedAtMs);
    m_dm->release(db);
    return ok;
}

bool MonitorDataService::addHitInTxn(const QSqlDatabase &db, qint64 taskId,
                                     const HitSummary &hit, const QByteArray &payload,
                                     qint64 capturedAtMs)
{
    // 调用方（§24 T2 批量 flush）持有该连接与事务，本方法不 acquire/release、不碰事务。
    MonitorDataMapper mapper(db);
    return mapper.upsertHitInTxn(taskId, hit, payload, capturedAtMs);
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

int MonitorDataService::historyCount(const QList<qint64> &taskIds,
                                     const MonitorHistoryFilter &filter) const
{
    if (taskIds.isEmpty()) {
        return 0;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return 0;
    }
    HistoryMapper mapper(db);
    const int count = mapper.count(taskIds, filter);
    m_dm->release(db);
    return count;
}

QList<MonitorHistoryRow> MonitorDataService::historyPage(const QList<qint64> &taskIds,
                                                          const MonitorHistoryFilter &filter,
                                                          int offset, int limit) const
{
    QList<MonitorHistoryRow> out;
    if (taskIds.isEmpty()) {
        return out;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    HistoryMapper mapper(db);
    out = mapper.selectPage(taskIds, filter, offset, limit);
    m_dm->release(db);
    return out;
}

QList<HitDetailRow> MonitorDataService::historyDetails(qint64 mainId, int dataType) const
{
    QList<HitDetailRow> out;
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    HistoryMapper mapper(db);
    out = mapper.selectDetails(mainId, dataType);
    m_dm->release(db);
    return out;
}

// 删一条信号：按 dataType 分表（0=扫描 1=重点监测 2=控守），主表行 + 其全部明细一起删
bool MonitorDataService::removeHistoryGroup(qint64 mainId, int dataType)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    bool ok = false;
    switch (dataType) {
    case 0:  { ScanDataMapper mapper(db);    ok = mapper.removeById(mainId); break; }
    case 2:  { GuardDataMapper mapper(db);   ok = mapper.removeById(mainId); break; }
    default: { MonitorDataMapper mapper(db); ok = mapper.removeById(mainId); break; }
    }
    m_dm->release(db);
    return ok;
}

/* ================= GuardDataService ================= */

GuardDataService::GuardDataService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
{
}

bool GuardDataService::addCapture(qint64 taskId, const HitSummary &hit,
                                  const QByteArray &payload, qint64 capturedAtMs)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    GuardDataMapper mapper(db);
    const bool ok = mapper.upsertHit(taskId, hit, payload, capturedAtMs);
    m_dm->release(db);
    return ok;
}

bool GuardDataService::addCaptureInTxn(const QSqlDatabase &db, qint64 taskId,
                                       const HitSummary &hit, const QByteArray &payload,
                                       qint64 capturedAtMs)
{
    // 调用方（§24 T2 批量 flush）持有该连接与事务，本方法不 acquire/release、不碰事务。
    GuardDataMapper mapper(db);
    return mapper.upsertHitInTxn(taskId, hit, payload, capturedAtMs);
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