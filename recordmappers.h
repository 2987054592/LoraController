#ifndef RECORDMAPPERS_H
#define RECORDMAPPERS_H

#include <QList>
#include <QByteArray>
#include <QDebug>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVariant>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

#include "loracommonstruct.h"
#include "templateservice.h"

// 数据域 5 个 Mapper：与 5 个子 Service 一一对应，SQL 全部收拢在此。
// 与 TemplateMapper 同一形态：短生命期实例（Service 租借连接后构造），无业务逻辑、不管事务。
//
//   TaskRecordMapper   —— task_record（会话记录）
//   ScanDataMapper     —— scan_data + scan_record（盲扫主表/明细）
//   MonitorDataMapper  —— primary_monitor_data + primary_monitor_record（重点监测主表/明细）
//   GuardDataMapper    —— guard_data + guard_record（控守主表/明细）
//   TxDataMapper       —— tx_record（发射记录）
//
// 命中写入 = 主表 + 明细表两层：
//   主表按 (task_id, freq_hz, bw, sf) 归并：有则 UPDATE、无则 INSERT；
//     任何 kind 都刷新 last_capture_time；只有 kind=1（RX 确认）才覆盖快照字段。
//   明细表每次上报都 INSERT 一行（kind=1 / kind=2 都落库），用 main_id 关联主表。
//   两步在同一事务内完成。不建唯一索引，故用"先查主表 id → 有则 UPDATE / 无则 INSERT"。

namespace recorddetail {

// 写库失败不能静默：约束冲突只会让 exec 返回 false，没有日志就表现为"某类命中进不了库"。
inline bool execOrWarn(QSqlQuery &q, const char *what)
{
    if (q.exec())
        return true;
    qWarning() << "[HitMapper]" << what << "失败:" << q.lastError().text();
    return false;
}

// 主表快照字段统一绑定（三张主表/三张明细表同构的字段集合）
inline void bindSnapshot(QSqlQuery &q, const HitSummary &hit)
{
    q.bindValue(QStringLiteral(":cr"),   int(hit.cr));
    q.bindValue(QStringLiteral(":ldro"), int(hit.ldro));
    q.bindValue(QStringLiteral(":crc"),  int(hit.crc));
    q.bindValue(QStringLiteral(":hd"),   int(hit.header));
    q.bindValue(QStringLiteral(":iq"),   int(hit.iq));
    q.bindValue(QStringLiteral(":size"), int(hit.dataLen));
    q.bindValue(QStringLiteral(":rssi"), int(hit.rssi));
    q.bindValue(QStringLiteral(":snr"),  int(hit.snr));
    q.bindValue(QStringLiteral(":tag"),  int(hit.tag));
    q.bindValue(QStringLiteral(":fc"),   int(hit.frameCnt));
}

// 主表关联键：(task_id, freq_hz, bw, sf) —— 同任务同频同带宽同 SF 归为一条信号
inline qint64 findMainId(const QSqlDatabase &db, const QString &mainTable,
                         qint64 taskId, const HitSummary &hit)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT id FROM %1 WHERE task_id=:task AND freq_hz=:freq "
                             "AND bw=:bw AND sf=:sf LIMIT 1").arg(mainTable));
    q.bindValue(QStringLiteral(":task"), taskId);
    q.bindValue(QStringLiteral(":freq"), qint64(hit.freqHz));
    q.bindValue(QStringLiteral(":bw"),   int(hit.bw));
    q.bindValue(QStringLiteral(":sf"),   int(hit.sf));
    if (q.exec() && q.next()) {
        return q.value(0).toLongLong();
    }
    return -1;
}

// 事务内命中写入：主表归并 + 明细行插入。
// 调用方拥有事务（单条走 writeHit 自开自提交；批量 flush 由外层一次性开/交/回滚），
// 本函数只管执行 SQL，失败返回 false 且不回滚——回滚决定权归事务所有者。
// payload 归一：kind=2 未解出帧时 payload 是 null QByteArray，SQLite 驱动会绑成 NULL，
// 明细表 payload 列是 NOT NULL，INSERT 统一用 COALESCE(:pay, x'') 兜住。
inline bool writeHitInTxn(QSqlDatabase db, const QString &mainTable,
                          const QString &detailTable, qint64 taskId,
                          const HitSummary &hit, const QByteArray &payload,
                          qint64 capturedAtMs)
{
    QSqlQuery q(db);
    qint64 mainId = findMainId(db, mainTable, taskId, hit);
    if (mainId > 0) {
        if (hit.kind == 1) {
            // RX 确认命中：刷新快照字段 + 末次捕获时间
            q.prepare(QStringLiteral(
                "UPDATE %1 SET cr=:cr, ldro=:ldro, crc=:crc, header=:hd, iq=:iq, "
                "size=:size, rssi=:rssi, snr=:snr, tag=:tag, frame_cnt=:fc, "
                "last_capture_time=:cap WHERE id=:id").arg(mainTable));
            bindSnapshot(q, hit);
            q.bindValue(QStringLiteral(":cap"), capturedAtMs);
            q.bindValue(QStringLiteral(":id"), mainId);
        } else {
            // CAD 疑似：只刷新末次捕获时间，不覆盖 RX 确认留下的快照
            q.prepare(QStringLiteral(
                "UPDATE %1 SET last_capture_time=:cap WHERE id=:id").arg(mainTable));
            q.bindValue(QStringLiteral(":cap"), capturedAtMs);
            q.bindValue(QStringLiteral(":id"), mainId);
        }
        if (!execOrWarn(q, "主表更新")) {
            return false;
        }
    } else {
        q.prepare(QStringLiteral(
            "INSERT INTO %1 (task_id, freq_hz, bw, sf, cr, ldro, crc, header, iq, size, "
            "rssi, snr, tag, frame_cnt, first_capture_time, last_capture_time) "
            "VALUES (:task, :freq, :bw, :sf, :cr, :ldro, :crc, :hd, :iq, :size, "
            ":rssi, :snr, :tag, :fc, :cap, :cap)").arg(mainTable));
        q.bindValue(QStringLiteral(":task"), taskId);
        q.bindValue(QStringLiteral(":freq"), qint64(hit.freqHz));
        q.bindValue(QStringLiteral(":bw"),   int(hit.bw));
        q.bindValue(QStringLiteral(":sf"),   int(hit.sf));
        bindSnapshot(q, hit);
        q.bindValue(QStringLiteral(":cap"), capturedAtMs);
        if (!execOrWarn(q, "主表插入")) {
            return false;
        }
        mainId = q.lastInsertId().toLongLong();
        if (mainId <= 0) {
            qWarning() << "[HitMapper] 主表插入后未取到 id";
            return false;
        }
    }

    // 明细：每次命中上报都插一行，不合并、不过滤 kind（kind=1 / kind=2 都要落库）
    q.prepare(QStringLiteral(
        "INSERT INTO %1 (main_id, task_id, device_id, chip, freq_hz, bw, sf, kind, "
        "cr, ldro, crc, header, iq, size, rssi, snr, tag, frame_cnt, payload, captured_at) "
        "VALUES (:main, :task, :dev, :chip, :freq, :bw, :sf, :kind, "
        ":cr, :ldro, :crc, :hd, :iq, :size, :rssi, :snr, :tag, :fc, "
        "COALESCE(:pay, x''), :cap)").arg(detailTable));
    q.bindValue(QStringLiteral(":main"), mainId);
    q.bindValue(QStringLiteral(":task"), taskId);
    q.bindValue(QStringLiteral(":dev"),  int(hit.id));
    q.bindValue(QStringLiteral(":chip"), int(hit.chip));
    q.bindValue(QStringLiteral(":freq"), qint64(hit.freqHz));
    q.bindValue(QStringLiteral(":bw"),   int(hit.bw));
    q.bindValue(QStringLiteral(":sf"),   int(hit.sf));
    q.bindValue(QStringLiteral(":kind"), int(hit.kind));
    bindSnapshot(q, hit);
    q.bindValue(QStringLiteral(":pay"),  payload);
    q.bindValue(QStringLiteral(":cap"),  capturedAtMs);
    if (!execOrWarn(q, "明细插入")) {
        return false;
    }
    return true;
}

    // 单条命中的独立事务写入（原有行为保底）：开事务 → 调事务内写入 → 提交。
    inline bool writeHit(QSqlDatabase db, const QString &mainTable,
                         const QString &detailTable, qint64 taskId,
                         const HitSummary &hit, const QByteArray &payload,
                         qint64 capturedAtMs)
    {
        if (!db.transaction()) {
            qWarning() << "[HitMapper] 开启事务失败:" << db.lastError().text();
            return false;
        }
        if (!writeHitInTxn(db, mainTable, detailTable, taskId, hit, payload, capturedAtMs)) {
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            qWarning() << "[HitMapper] 提交事务失败:" << db.lastError().text();
            db.rollback();
            return false;
        }
        return true;
    }

// 删除一条信号：明细表按 main_id 清子行，再删主表行（同一事务）
inline bool removeMainWithDetails(QSqlDatabase db, const QString &mainTable,
                                  const QString &detailTable, qint64 mainId)
{
    if (!db.transaction()) {
        qWarning() << "[HitMapper] 删除开启事务失败:" << db.lastError().text();
        return false;
    }
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM %1 WHERE main_id=:id").arg(detailTable));
    q.bindValue(QStringLiteral(":id"), mainId);
    if (!execOrWarn(q, "明细删除")) {
        db.rollback();
        return false;
    }
    q.prepare(QStringLiteral("DELETE FROM %1 WHERE id=:id").arg(mainTable));
    q.bindValue(QStringLiteral(":id"), mainId);
    if (!execOrWarn(q, "主表删除")) {
        db.rollback();
        return false;
    }
    if (!db.commit()) {
        qWarning() << "[HitMapper] 删除提交事务失败:" << db.lastError().text();
        db.rollback();
        return false;
    }
    return true;
}

// 主表行回读 → HitSummary（只带主表快照字段；device_id/chip 只在明细里，这里置 0）
inline QList<HitSummary> readHits(QSqlQuery &q)
{
    QList<HitSummary> out;
    while (q.next()) {
        HitSummary h;
        h.freqHz  = q.value(QStringLiteral("freq_hz")).toUInt();
        h.bw      = quint8(q.value(QStringLiteral("bw")).toUInt());
        h.sf      = quint8(q.value(QStringLiteral("sf")).toUInt());
        h.cr      = quint8(q.value(QStringLiteral("cr")).toUInt());
        h.ldro    = quint8(q.value(QStringLiteral("ldro")).toUInt());
        h.crc     = quint8(q.value(QStringLiteral("crc")).toUInt());
        h.header  = quint8(q.value(QStringLiteral("header")).toUInt());
        h.iq      = quint8(q.value(QStringLiteral("iq")).toUInt());
        h.rssi    = qint16(q.value(QStringLiteral("rssi")).toInt());
        h.snr     = qint8(q.value(QStringLiteral("snr")).toInt());
        h.level   = h.rssi;
        h.tag     = quint16(q.value(QStringLiteral("tag")).toUInt());
        h.frameCnt = quint8(q.value(QStringLiteral("frame_cnt")).toUInt());
        h.lastSeenMs = quint32(q.value(QStringLiteral("last_capture_time")).toULongLong());
        out.append(h);
    }
    return out;
}

// 主表历史行回读（结构见 loracommonstruct.h 的 MonitorHistoryRow）。
// captureCount / rxConfirmed 由 HistoryMapper 查明细表后回填。
inline QList<MonitorHistoryRow> readMonitorHistoryRows(QSqlQuery &q)
{
    QList<MonitorHistoryRow> out;
    while (q.next()) {
        MonitorHistoryRow r;
        r.id             = q.value(QStringLiteral("id")).toLongLong();
        r.taskId         = q.value(QStringLiteral("task_id")).toLongLong();
        r.freqHz         = q.value(QStringLiteral("freq_hz")).toUInt();
        r.bw             = quint8(q.value(QStringLiteral("bw")).toUInt());
        r.sf             = quint8(q.value(QStringLiteral("sf")).toUInt());
        r.cr             = quint8(q.value(QStringLiteral("cr")).toUInt());
        r.ldro           = quint8(q.value(QStringLiteral("ldro")).toUInt());
        r.crc            = quint8(q.value(QStringLiteral("crc")).toUInt());
        r.header         = quint8(q.value(QStringLiteral("header")).toUInt());
        r.iq             = quint8(q.value(QStringLiteral("iq")).toUInt());
        r.rssi           = qint16(q.value(QStringLiteral("rssi")).toInt());
        r.snr            = qint8(q.value(QStringLiteral("snr")).toInt());
        r.tag            = quint16(q.value(QStringLiteral("tag")).toUInt());
        r.frameCnt       = quint32(q.value(QStringLiteral("frame_cnt")).toUInt());
        r.size           = quint16(q.value(QStringLiteral("size")).toUInt());
        r.firstCaptureMs = q.value(QStringLiteral("first_capture_time")).toLongLong();
        r.lastCaptureMs  = q.value(QStringLiteral("last_capture_time")).toLongLong();
        r.dataType       = q.value(QStringLiteral("dataType")).toInt();   // 统一视图：0=扫描 1=重点监测 2=控守
        out.append(r);
    }
    return out;
}

// 明细行回读（结构见 loracommonstruct.h 的 HitDetailRow）
inline QList<HitDetailRow> readDetailRows(QSqlQuery &q)
{
    QList<HitDetailRow> out;
    while (q.next()) {
        HitDetailRow r;
        r.id           = q.value(QStringLiteral("id")).toLongLong();
        r.mainId       = q.value(QStringLiteral("main_id")).toLongLong();
        r.taskId       = q.value(QStringLiteral("task_id")).toLongLong();
        r.deviceId     = DeviceId(q.value(QStringLiteral("device_id")).toUInt());
        r.chip         = quint8(q.value(QStringLiteral("chip")).toUInt());
        r.freqHz       = q.value(QStringLiteral("freq_hz")).toUInt();
        r.bw           = quint8(q.value(QStringLiteral("bw")).toUInt());
        r.sf           = quint8(q.value(QStringLiteral("sf")).toUInt());
        r.kind         = quint8(q.value(QStringLiteral("kind")).toUInt());
        r.cr           = quint8(q.value(QStringLiteral("cr")).toUInt());
        r.ldro         = quint8(q.value(QStringLiteral("ldro")).toUInt());
        r.crc          = quint8(q.value(QStringLiteral("crc")).toUInt());
        r.header       = quint8(q.value(QStringLiteral("header")).toUInt());
        r.iq           = quint8(q.value(QStringLiteral("iq")).toUInt());
        r.size         = quint16(q.value(QStringLiteral("size")).toUInt());
        r.rssi         = qint16(q.value(QStringLiteral("rssi")).toInt());
        r.snr          = qint8(q.value(QStringLiteral("snr")).toInt());
        r.tag          = quint16(q.value(QStringLiteral("tag")).toUInt());
        r.frameCnt     = quint32(q.value(QStringLiteral("frame_cnt")).toUInt());
        r.payload      = q.value(QStringLiteral("payload")).toByteArray();
        r.capturedAtMs = q.value(QStringLiteral("captured_at")).toLongLong();
        out.append(r);
    }
    return out;
}

} // namespace recorddetail

// ================= task_record =================
class TaskRecordMapper
{
public:
    explicit TaskRecordMapper(const QSqlDatabase &db) : m_db(db) {}

    bool insert(qint64 templateId, const QString &templateName,
                TemplateType type, qint64 startedAtMs, qint64 &outId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO task_record (template_id, template_name, template_type, started_at) "
            "VALUES (:tid, :tname, :ttype, :started)"));
        q.bindValue(QStringLiteral(":tid"), templateId);
        q.bindValue(QStringLiteral(":tname"), templateName);
        q.bindValue(QStringLiteral(":ttype"), int(type));
        q.bindValue(QStringLiteral(":started"), startedAtMs);
        if (!q.exec())
            return false;
        outId = q.lastInsertId().toLongLong();
        return true;
    }

    bool updateFinish(qint64 taskId, qint64 finishedAtMs, int status, const QString &summary)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "UPDATE task_record SET finished_at=:fin, status=:st, summary=:sum WHERE id=:id"));
        q.bindValue(QStringLiteral(":fin"), finishedAtMs);
        q.bindValue(QStringLiteral(":st"), status);
        q.bindValue(QStringLiteral(":sum"), summary);
        q.bindValue(QStringLiteral(":id"), taskId);
        return q.exec();
    }

    // 按启动时间区间取任务记录（任务搜索页用；templateId<=0 表示不限模板）。
    // 倒序：最近启动的排在最前，符合"先看最新任务"的直觉
    QList<TaskRecordInfo> selectRange(qint64 fromMs, qint64 toMs, qint64 templateId)
    {
        QString sql = QStringLiteral(
            "SELECT id, template_id, template_name, template_type, started_at, "
            "finished_at, status, summary FROM task_record "
            "WHERE started_at>=:from AND started_at<=:to");
        if (templateId > 0) {
            sql += QStringLiteral(" AND template_id=:tpl");
        }
        sql += QStringLiteral(" ORDER BY started_at DESC, id DESC");

        QSqlQuery q(m_db);
        q.prepare(sql);
        q.bindValue(QStringLiteral(":from"), fromMs);
        q.bindValue(QStringLiteral(":to"), toMs);
        if (templateId > 0) {
            q.bindValue(QStringLiteral(":tpl"), templateId);
        }
        if (!q.exec()) {
            return {};
        }

        QList<TaskRecordInfo> out;
        while (q.next()) {
            TaskRecordInfo info;
            info.id           = q.value(0).toLongLong();
            info.templateId   = q.value(1).toLongLong();
            info.templateName = q.value(2).toString();
            info.templateType = q.value(3).toInt();
            info.startedAtMs  = q.value(4).toLongLong();
            info.finishedAtMs = q.value(5).toLongLong();
            info.status       = q.value(6).toInt();
            info.summary      = q.value(7).toString();
            out.append(info);
        }
        return out;
    }

    // 按任务 id 集合精确取回（报告页：拿选中的任务补全模板名/启动时间等头部信息）。
    // 顺序与传入的 ids 保持一致（报告按用户勾选顺序排列任务行）
    QList<TaskRecordInfo> selectByIds(const QList<qint64> &ids)
    {
        QList<TaskRecordInfo> out;
        if (ids.isEmpty()) {
            return out;
        }
        QStringList placeholders;
        placeholders.reserve(ids.size());
        for (qint64 id : ids) {
            placeholders.append(QString::number(id));
        }
        const QString sql = QStringLiteral(
            "SELECT id, template_id, template_name, template_type, started_at, "
            "finished_at, status, summary FROM task_record "
            "WHERE id IN (%1)").arg(placeholders.join(QLatin1Char(',')));

        QSqlQuery q(m_db);
        if (!q.exec(sql)) {
            return {};
        }
        QMap<qint64, TaskRecordInfo> byId;
        while (q.next()) {
            TaskRecordInfo info;
            info.id           = q.value(0).toLongLong();
            info.templateId   = q.value(1).toLongLong();
            info.templateName = q.value(2).toString();
            info.templateType = q.value(3).toInt();
            info.startedAtMs  = q.value(4).toLongLong();
            info.finishedAtMs = q.value(5).toLongLong();
            info.status       = q.value(6).toInt();
            info.summary      = q.value(7).toString();
            byId.insert(info.id, info);
        }
        for (qint64 id : ids) {
            if (byId.contains(id)) {
                out.append(byId.value(id));
            }
        }
        return out;
    }

private:
    QSqlDatabase m_db;
};

// ================= scan_data + scan_record =================
class ScanDataMapper
{
public:
    explicit ScanDataMapper(const QSqlDatabase &db) : m_db(db) {}

    bool upsertHit(qint64 taskId, const HitSummary &hit, const QByteArray &payload,
                   qint64 capturedAtMs)
    {
        return recorddetail::writeHit(m_db, QStringLiteral("scan_data"),
                                      QStringLiteral("scan_record"),
                                      taskId, hit, payload, capturedAtMs);
    }

    // 批量 flush 用：调用方已持有连接与事务，本方法不参与开启/提交/回滚。
    bool upsertHitInTxn(qint64 taskId, const HitSummary &hit, const QByteArray &payload,
                        qint64 capturedAtMs)
    {
        return recorddetail::writeHitInTxn(m_db, QStringLiteral("scan_data"),
                                           QStringLiteral("scan_record"),
                                           taskId, hit, payload, capturedAtMs);
    }

    QList<HitSummary> selectByTask(qint64 taskId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT freq_hz, bw, sf, cr, ldro, crc, header, iq, "
            "size, rssi, snr, tag, frame_cnt, last_capture_time "
            "FROM scan_data WHERE task_id=:task"));
        q.bindValue(QStringLiteral(":task"), taskId);
        if (!q.exec())
            return {};
        return recorddetail::readHits(q);
    }

    bool removeById(qint64 mainId)
    {
        return recorddetail::removeMainWithDetails(m_db, QStringLiteral("scan_data"),
                                                   QStringLiteral("scan_record"), mainId);
    }

private:
    QSqlDatabase m_db;
};

// ================= primary_monitor_data + primary_monitor_record =================
class MonitorDataMapper
{
public:
    explicit MonitorDataMapper(const QSqlDatabase &db) : m_db(db) {}

    bool upsertHit(qint64 taskId, const HitSummary &hit, const QByteArray &payload,
                   qint64 capturedAtMs)
    {
        return recorddetail::writeHit(m_db, QStringLiteral("primary_monitor_data"),
                                      QStringLiteral("primary_monitor_record"),
                                      taskId, hit, payload, capturedAtMs);
    }

    // 批量 flush 用：调用方已持有连接与事务，本方法不参与开启/提交/回滚。
    bool upsertHitInTxn(qint64 taskId, const HitSummary &hit, const QByteArray &payload,
                        qint64 capturedAtMs)
    {
        return recorddetail::writeHitInTxn(m_db, QStringLiteral("primary_monitor_data"),
                                           QStringLiteral("primary_monitor_record"),
                                           taskId, hit, payload, capturedAtMs);
    }

    QList<HitSummary> selectByTask(qint64 taskId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT freq_hz, bw, sf, cr, ldro, crc, header, iq, "
            "size, rssi, snr, tag, frame_cnt, last_capture_time "
            "FROM primary_monitor_data WHERE task_id=:task"));
        q.bindValue(QStringLiteral(":task"), taskId);
        if (!q.exec())
            return {};
        return recorddetail::readHits(q);
    }

    bool removeById(qint64 mainId)
    {
        return recorddetail::removeMainWithDetails(m_db,
                                                   QStringLiteral("primary_monitor_data"),
                                                   QStringLiteral("primary_monitor_record"),
                                                   mainId);
    }

private:
    QSqlDatabase m_db;
};

// ================= guard_data + guard_record =================
class GuardDataMapper
{
public:
    explicit GuardDataMapper(const QSqlDatabase &db) : m_db(db) {}

    bool upsertHit(qint64 taskId, const HitSummary &hit, const QByteArray &payload,
                   qint64 capturedAtMs)
    {
        return recorddetail::writeHit(m_db, QStringLiteral("guard_data"),
                                      QStringLiteral("guard_record"),
                                      taskId, hit, payload, capturedAtMs);
    }

    // 批量 flush 用：调用方已持有连接与事务，本方法不参与开启/提交/回滚。
    bool upsertHitInTxn(qint64 taskId, const HitSummary &hit, const QByteArray &payload,
                        qint64 capturedAtMs)
    {
        return recorddetail::writeHitInTxn(m_db, QStringLiteral("guard_data"),
                                           QStringLiteral("guard_record"),
                                           taskId, hit, payload, capturedAtMs);
    }

    QList<HitSummary> selectByTask(qint64 taskId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT freq_hz, bw, sf, cr, ldro, crc, header, iq, "
            "size, rssi, snr, tag, frame_cnt, last_capture_time "
            "FROM guard_data WHERE task_id=:task"));
        q.bindValue(QStringLiteral(":task"), taskId);
        if (!q.exec())
            return {};
        return recorddetail::readHits(q);
    }

    bool removeById(qint64 mainId)
    {
        return recorddetail::removeMainWithDetails(m_db, QStringLiteral("guard_data"),
                                                   QStringLiteral("guard_record"), mainId);
    }

private:
    QSqlDatabase m_db;
};

// ================= tx_record =================
class TxDataMapper
{
public:
    explicit TxDataMapper(const QSqlDatabase &db) : m_db(db) {}

    bool insert(qint64 taskId, qint64 templateId, quint8 deviceId, quint8 chip,
                const TxRequest &req, qint64 sentAtMs)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO tx_record (task_id, template_id, device_id, chip, freq_hz, sf, bw, "
            "tx_dbm, interval_ms, payload, sent_at) "
            "VALUES (:task, :tpl, :dev, :chip, :freq, :sf, :bw, :dbm, :iv, :pay, :sent)"));
        q.bindValue(QStringLiteral(":task"), taskId);
        q.bindValue(QStringLiteral(":tpl"),  templateId);
        q.bindValue(QStringLiteral(":dev"),  int(deviceId));
        q.bindValue(QStringLiteral(":chip"), int(chip));
        q.bindValue(QStringLiteral(":freq"), qint64(req.freqHz));
        q.bindValue(QStringLiteral(":sf"),   int(req.sf));
        q.bindValue(QStringLiteral(":bw"),   int(req.bw));
        q.bindValue(QStringLiteral(":dbm"),  int(req.txDbm));
        q.bindValue(QStringLiteral(":iv"),   int(req.intervalMs));
        q.bindValue(QStringLiteral(":pay"),  QString::fromLatin1(req.payload.toHex()));
        q.bindValue(QStringLiteral(":sent"), sentAtMs);
        return q.exec();
    }

private:
    QSqlDatabase m_db;
};

// ================= HistoryMapper：历史查询（三张主表 UNION ALL + 明细统计） =================
// 主表统一视图：三张主表按 task_id 直接 UNION ALL，dataType 区分来源——
//   scan_data → 0（扫描）  primary_monitor_data → 1（重点监测）  guard_data → 2（控守）
// 不再跨会话 GROUP BY：主表一行本就是同任务内 (freq_hz, bw, sf) 的归并结果。
// 归属过滤按选中的任务 id 集合（任务搜索页可多选，空集合由 Service 层直接返回空）。
// 派生字段（不跨表 JOIN）：分页查出主表行后，再各查一次对应明细表，
// 回填 captureCount（kind=2 行数 = 捕获次数）与 rxConfirmed（是否存在 kind=1）。
// 详情：按 main_id 查对应明细表，captured_at 升序逐次展开。
class HistoryMapper
{
public:
    explicit HistoryMapper(const QSqlDatabase &db) : m_db(db) {}

    int count(const QList<qint64> &taskIds, const MonitorHistoryFilter &filter = {}) const
    {
        if (taskIds.isEmpty()) {
            return 0;
        }
        QList<qint64> bindValues;
        QString sql = QStringLiteral("SELECT COUNT(*) FROM (%1) WHERE 1=1")
                          .arg(unionSql(taskIds, filter, &bindValues));
        appendFilterSql(filter, &sql, &bindValues);
        QSqlQuery q(m_db);
        if (!q.prepare(sql)) {
            qWarning() << "[HistoryMapper] count prepare 失败:" << q.lastError().text();
            return 0;
        }
        bindAll(q, bindValues);
        if (!q.exec()) {
            qWarning() << "[HistoryMapper] count 失败:" << q.lastError().text()
                       << "| 绑定值个数:" << q.boundValues().count();
            return 0;
        }
        if (!q.next()) {
            return 0;
        }
        return q.value(0).toInt();
    }

    // 主表分页：排序固定"最后捕获倒序"（dataType/id 兜底稳定翻页）
    QList<MonitorHistoryRow> selectPage(const QList<qint64> &taskIds,
                                        const MonitorHistoryFilter &filter,
                                        int offset, int limit) const
    {
        if (taskIds.isEmpty()) {
            return {};
        }
        QList<qint64> bindValues;
        QString sql = QStringLiteral("SELECT * FROM (%1) WHERE 1=1")
                          .arg(unionSql(taskIds, filter, &bindValues));
        appendFilterSql(filter, &sql, &bindValues);
        sql += QStringLiteral(" ORDER BY last_capture_time DESC, dataType DESC, id DESC "
                              "LIMIT %1 OFFSET %2")
                   .arg(qMax(0, limit)).arg(qMax(0, offset));
        QSqlQuery q(m_db);
        if (!q.prepare(sql)) {
            qWarning() << "[HistoryMapper] selectPage prepare 失败:" << q.lastError().text();
            return {};
        }
        bindAll(q, bindValues);
        if (!q.exec()) {
            qWarning() << "[HistoryMapper] selectPage 失败:" << q.lastError().text()
                       << "| 绑定值个数:" << q.boundValues().count();
            return {};
        }
        QList<MonitorHistoryRow> rows = recorddetail::readMonitorHistoryRows(q);
        fillDerived(rows);
        return rows;
    }

    // 详情：某条主表行对应的全部明细（按 captured_at 升序 = 逐次命中顺序）
    QList<HitDetailRow> selectDetails(qint64 mainId, int dataType) const
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT id, main_id, task_id, device_id, chip, freq_hz, bw, sf, kind, "
            "cr, ldro, crc, header, iq, size, rssi, snr, tag, frame_cnt, payload, captured_at "
            "FROM %1 WHERE main_id=:main ORDER BY captured_at ASC, id ASC")
            .arg(detailTableFor(dataType)));
        q.bindValue(QStringLiteral(":main"), mainId);
        if (!q.exec()) {
            qWarning() << "[HistoryMapper] selectDetails 失败:" << q.lastError().text();
            return {};
        }
        return recorddetail::readDetailRows(q);
    }

private:
    // 全部用位置占位符（?），SQL 字符串与绑定值严格按出现顺序同步生成
    // （命名占位符在 Qt SQLite 下会因参数计数不一致触发 Parameter count mismatch）
    static QString detailTableFor(int dataType)
    {
        switch (dataType) {
        case 0:  return QStringLiteral("scan_record");
        case 2:  return QStringLiteral("guard_record");
        default: return QStringLiteral("primary_monitor_record");
        }
    }

    // 单段：WHERE task_id IN (?,?,...)（? 按出现顺序追加绑定值，与 UNION 拼接顺序一致）
    static QString segmentSql(const QString &table, int dataType,
                              const QList<qint64> &taskIds, QList<qint64> *values)
    {
        QStringList marks;
        marks.reserve(taskIds.size());
        for (int i = 0; i < taskIds.size(); ++i) {
            marks << QStringLiteral("?");
            values->append(taskIds.at(i));
        }
        return QStringLiteral(
            "SELECT id, task_id, freq_hz, bw, sf, cr, ldro, crc, header, iq, size, "
            "rssi, snr, tag, frame_cnt, first_capture_time, last_capture_time, "
            "%1 AS dataType FROM %2 WHERE task_id IN (%3)")
            .arg(dataType)
            .arg(table, marks.join(QLatin1Char(',')));
    }

    // 历史来源：重点监测 + 控守；重点监测模板可额外纳入扫描（scan_data / dataType=0），
    // 控守模板只保留重点监测 + 控守，不纳入扫描
    QString unionSql(const QList<qint64> &taskIds, const MonitorHistoryFilter &filter,
                     QList<qint64> *values) const
    {
        QString sql;
        if (filter.includeScan) {
            sql += segmentSql(QStringLiteral("scan_data"), 0, taskIds, values)
                 + QStringLiteral("\nUNION ALL\n");
        }
        sql += segmentSql(QStringLiteral("primary_monitor_data"), 1, taskIds, values)
             + QStringLiteral("\nUNION ALL\n")
             + segmentSql(QStringLiteral("guard_data"), 2, taskIds, values);
        return sql;
    }

    // 筛选条件拼到外层 WHERE（? 占位符按追加顺序绑定到 values 末尾）
    static void appendFilterSql(const MonitorHistoryFilter &filter, QString *sql,
                                QList<qint64> *values)
    {
        if (filter.dataType >= 0 && filter.dataType <= 2) {
            *sql += QStringLiteral(" AND dataType=?");
            values->append(filter.dataType);
        }
        if (filter.freqBand == 1) {
            *sql += QStringLiteral(" AND freq_hz<?");
            values->append(600000000LL);        // 433MHz 频段
        } else if (filter.freqBand == 2) {
            *sql += QStringLiteral(" AND freq_hz>=?");
            values->append(600000000LL);        // 868MHz 频段
        }
        if (filter.bw > 0) {
            *sql += QStringLiteral(" AND bw=?");
            values->append(filter.bw);
        }
        if (filter.sf > 0) {
            *sql += QStringLiteral(" AND sf=?");
            values->append(filter.sf);
        }
    }

    // 按明细表统计捕获次数（明细总行数，CAD + RX）与 RX 确认次数（kind=1 行数）
    void fillDerived(QList<MonitorHistoryRow> &rows) const
    {
        if (rows.isEmpty()) {
            return;
        }
        QHash<int, QList<qint64>> idsByType;
        for (const MonitorHistoryRow &r : rows) {
            idsByType[r.dataType].append(r.id);
        }

        for (auto it = idsByType.constBegin(); it != idsByType.constEnd(); ++it) {
            const int dataType = it.key();
            const QList<qint64> &ids = it.value();
            if (ids.isEmpty()) {
                continue;
            }
            QStringList marks;
            marks.reserve(ids.size());
            for (int i = 0; i < ids.size(); ++i) {
                marks << QStringLiteral("?");
            }
            const QString sql = QStringLiteral(
                "SELECT main_id, "
                "COUNT(*) AS capture_cnt, "
                "SUM(CASE WHEN kind=1 THEN 1 ELSE 0 END) AS confirmed_cnt "
                "FROM %1 WHERE main_id IN (%2) GROUP BY main_id")
                .arg(detailTableFor(dataType), marks.join(QLatin1Char(',')));

            QSqlQuery q(m_db);
            if (!q.prepare(sql)) {
                qWarning() << "[HistoryMapper] fillDerived prepare 失败:" << q.lastError().text();
                continue;
            }
            for (int i = 0; i < ids.size(); ++i) {
                q.bindValue(i, ids.at(i));
            }
            if (!q.exec()) {
                qWarning() << "[HistoryMapper] fillDerived 失败:" << q.lastError().text();
                continue;
            }
            QHash<qint64, int> captureMap;
            QHash<qint64, int> confirmedMap;
            while (q.next()) {
                const qint64 mainId = q.value(0).toLongLong();
                captureMap.insert(mainId, q.value(1).toInt());
                confirmedMap.insert(mainId, q.value(2).toInt());
            }
            for (MonitorHistoryRow &r : rows) {
                if (r.dataType != dataType) {
                    continue;
                }
                r.captureCount = quint32(captureMap.value(r.id, 0));
                const int confirmed = confirmedMap.value(r.id, 0);
                r.confirmedCount = quint32(confirmed);
                if (confirmed > 0) {
                    r.rxConfirmed = true;
                }
            }
        }
    }

    // 位置绑定：按下标绑，参数个数与 values 个数由构造保证相等
    static void bindAll(QSqlQuery &q, const QList<qint64> &values)
    {
        for (int i = 0; i < values.size(); ++i) {
            q.bindValue(i, values.at(i));
        }
    }

    QSqlDatabase m_db;
};

#endif // RECORDMAPPERS_H