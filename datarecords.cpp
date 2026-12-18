#include "datarecords.h"

#include "datamanager.h"
#include "recordmappers.h"

/* 数据域子 Service：业务编排归 Service（租借/归还连接），SQL 全部在 recordmappers.h。
 * 各方法模式统一：租借连接 → 构造 Mapper → 调用 → 归还连接。
 * 每个 Service 只碰自己那张表；命中表 task 键控（不冗余 template_id），
 * 模板/时间归属统一由 task_record 解析（DataService 层做），历史统一查询走 HistoryMapper。 */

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

// 模板 → 会话 id 集合（历史统一查询的归属解析：命中表只认 task_id，
// "这个模板有哪些会话"只有 task_record 知道）
QList<qint64> TaskRecordService::taskIdsForTemplate(qint64 templateId) const
{
    QList<qint64> out;
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    TaskRecordMapper mapper(db);
    out = mapper.selectIdsByTemplate(templateId);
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
    const bool ok = mapper.upsertHit(taskId, hit, capturedAtMs);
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

bool MonitorDataService::addHit(qint64 taskId, const HitSummary &hit,
                                qint64 capturedAtMs)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    MonitorDataMapper mapper(db);
    const bool ok = mapper.upsertHit(taskId, hit, capturedAtMs);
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

int MonitorDataService::historyCount(const QList<qint64> &taskIds) const
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return 0;
    }
    HistoryMapper mapper(db);
    const int count = mapper.count(taskIds);
    m_dm->release(db);
    return count;
}

QList<MonitorHistoryRow> MonitorDataService::historyPage(int offset, int limit,
                                                         const QList<qint64> &taskIds) const
{
    QList<MonitorHistoryRow> out;
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    HistoryMapper mapper(db);
    out = mapper.selectPage(offset, limit, taskIds);
    m_dm->release(db);
    return out;
}

// 删一组历史记录：按 dataType 分表（0=扫描 1=重点监测 2=控守），键为同频同 BW 同 SF。
// 归属过滤只按 taskIds（模板/时间 → 会话集合的解析在 DataService/task_record 完成）。
bool MonitorDataService::removeHistoryGroup(quint32 freqHz, quint8 bw, quint16 sfBit,
                                            const QList<qint64> &taskIds, int dataType)
{
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    bool ok = false;
    switch (dataType) {
    case 0:  { ScanDataMapper mapper(db);    ok = mapper.removeGroupByTasks(freqHz, bw, sfBit, taskIds); break; }
    case 2:  { GuardDataMapper mapper(db);   ok = mapper.removeGroupByTasks(freqHz, bw, sfBit, taskIds); break; }
    default: { MonitorDataMapper mapper(db); ok = mapper.removeGroupByTasks(freqHz, bw, sfBit, taskIds); break; }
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