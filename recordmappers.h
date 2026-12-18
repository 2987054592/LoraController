#ifndef RECORDMAPPERS_H
#define RECORDMAPPERS_H

#include <QList>
#include <QByteArray>
#include <QStringList>
#include <QVariant>
#include <QSqlDatabase>
#include <QSqlQuery>

#include "loracommonstruct.h"
#include "templateservice.h"

// 数据域 5 个 Mapper：与 5 个子 Service 一一对应，SQL 全部收拢在此。
// 与 TemplateMapper 同一形态：短生命期实例（Service 租借连接后构造），无业务逻辑、不管事务。
//
//   TaskRecordMapper   —— task_record（会话记录）
//   ScanDataMapper     —— scan_data（盲扫命中）
//   MonitorDataMapper  —— primary_monitor_data（重点扫描/监测命中）
//   GuardDataMapper    —— guard_data（控守捕获，含 payload）
//   TxDataMapper       —— tx_record（发射记录）
//
// 关联写入：同一任务内同设备同芯片同频点同 BW 的多次命中合并成一行
// （sf 位图 OR、hit_count 累加、first/last_capture_time 首末时间、其余取最新）。
// 未建唯一索引，故用"先查本表 id → 有则 UPDATE / 无则 INSERT"，不跨表、不用 UPSERT。

namespace recorddetail {

// 任务 id 列表 → SQL 的 IN 子句（空列表返回空串，调用方据此不加该条件）。
// 占位符按前缀编号（:tid0/:tid1…），同一个查询里可重复出现同一批占位符，
// 绑定一次即可（Qt 的具名占位符支持一处绑定多处使用）。
inline QString inClause(const QList<qint64> &ids, const QString &prefix)
{
    QStringList parts;
    parts.reserve(ids.size());
    for (int i = 0; i < ids.size(); ++i) {
        parts << QStringLiteral(":%1%2").arg(prefix).arg(i);
    }
    return QStringLiteral("IN (%1)").arg(parts.join(QStringLiteral(", ")));
}

inline void bindInValues(QSqlQuery &q, const QList<qint64> &ids, const QString &prefix)
{
    for (int i = 0; i < ids.size(); ++i) {
        q.bindValue(QStringLiteral(":%1%2").arg(prefix).arg(i), ids.at(i));
    }
}

// 命中帧字段统一绑定（三张命中表同构）。
// sf 列存"SF 覆盖位图"（bit n = SF(n+5)，覆盖固件 SF5~SF12），
// 这样同频同 BW 的多次命中可以用 sf = sf | :sf 合并成一条（关联写入）。
inline void bindHit(QSqlQuery &q, const HitSummary &hit)
{
    q.bindValue(QStringLiteral(":dev"),  int(hit.id));
    q.bindValue(QStringLiteral(":chip"), int(hit.chip));
    q.bindValue(QStringLiteral(":freq"), qint64(hit.freqHz));
    q.bindValue(QStringLiteral(":bw"),   int(hit.bw));
    // 单值 SF → 位图；sf 无效（<5）时写 0，避免负移位
    q.bindValue(QStringLiteral(":sf"),   hit.sf >= 5 ? (1u << (hit.sf - 5)) : 0u);
    q.bindValue(QStringLiteral(":cr"),   int(hit.cr));
    q.bindValue(QStringLiteral(":ldro"), int(hit.ldro));
    q.bindValue(QStringLiteral(":crc"),  int(hit.crc));
    q.bindValue(QStringLiteral(":hd"),   int(hit.header));
    q.bindValue(QStringLiteral(":iq"),   int(hit.iq));
    q.bindValue(QStringLiteral(":rssi"), int(hit.rssi));
    q.bindValue(QStringLiteral(":snr"),  int(hit.snr));
    q.bindValue(QStringLiteral(":level"), int(hit.level));
    q.bindValue(QStringLiteral(":tag"),  int(hit.tag));
    q.bindValue(QStringLiteral(":fc"),   int(hit.frameCnt));
}

// 同任务同设备同芯片同频点同 BW 的合并键（只查本表）
inline qint64 findMergeRowId(const QSqlDatabase &db, const QString &table,
                             qint64 taskId, const HitSummary &hit)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT id FROM %1 WHERE task_id=:task AND device_id=:dev "
                             "AND chip=:chip AND freq_hz=:freq AND bw=:bw LIMIT 1").arg(table));
    q.bindValue(QStringLiteral(":task"), taskId);
    q.bindValue(QStringLiteral(":dev"),  int(hit.id));
    q.bindValue(QStringLiteral(":chip"), int(hit.chip));
    q.bindValue(QStringLiteral(":freq"), qint64(hit.freqHz));
    q.bindValue(QStringLiteral(":bw"),   int(hit.bw));
    if (q.exec() && q.next())
        return q.value(0).toLongLong();
    return -1;
}

// 命中行回读（只映射 HitSummary 里有的字段）。
// sf 列是位图：sfBit 原样带回，sf 取其中最低的那个 SF（兼容单值语义的调用方）。
inline QList<HitSummary> readHits(QSqlQuery &q)
{
    QList<HitSummary> out;
    while (q.next()) {
        HitSummary h;
        h.id      = quint8(q.value(QStringLiteral("device_id")).toUInt());
        h.chip    = quint8(q.value(QStringLiteral("chip")).toUInt());
        h.freqHz  = q.value(QStringLiteral("freq_hz")).toUInt();
        h.bw      = quint8(q.value(QStringLiteral("bw")).toUInt());
        h.sfBit   = quint16(q.value(QStringLiteral("sf")).toUInt());
        for (int n = 0; n < 8; ++n) {
            if (h.sfBit & (1u << n)) {
                h.sf = quint8(n + 5);   // bit0=SF5 … bit7=SF12
                break;
            }
        }
        h.cr      = quint8(q.value(QStringLiteral("cr")).toUInt());
        h.ldro    = quint8(q.value(QStringLiteral("ldro")).toUInt());
        h.crc     = quint8(q.value(QStringLiteral("crc")).toUInt());
        h.header  = quint8(q.value(QStringLiteral("header")).toUInt());
        h.iq      = quint8(q.value(QStringLiteral("iq")).toUInt());
        h.rssi    = qint16(q.value(QStringLiteral("rssi")).toInt());
        h.snr     = qint8(q.value(QStringLiteral("snr")).toInt());
        h.level   = qint16(q.value(QStringLiteral("level")).toInt());
        h.tag     = quint16(q.value(QStringLiteral("tag")).toUInt());
        h.frameCnt = quint8(q.value(QStringLiteral("frame_cnt")).toUInt());
        h.lastSeenMs = quint32(q.value(QStringLiteral("last_capture_time")).toULongLong());
        out.append(h);
    }
    return out;
}

// 命中历史行回读（结构见 loracommonstruct.h 的 MonitorHistoryRow）。
inline QList<MonitorHistoryRow> readMonitorHistoryRows(QSqlQuery &q)
{
    QList<MonitorHistoryRow> out;
    while (q.next()) {
        MonitorHistoryRow r;
        r.id             = q.value(QStringLiteral("id")).toLongLong();
        r.deviceId       = quint8(q.value(QStringLiteral("device_id")).toUInt());
        r.chip           = quint8(q.value(QStringLiteral("chip")).toUInt());
        r.freqHz         = q.value(QStringLiteral("freq_hz")).toUInt();
        r.bw             = quint8(q.value(QStringLiteral("bw")).toUInt());
        r.sfBit          = quint16(q.value(QStringLiteral("sf")).toUInt());
        r.cr             = quint8(q.value(QStringLiteral("cr")).toUInt());
        r.ldro           = quint8(q.value(QStringLiteral("ldro")).toUInt());
        r.crc            = quint8(q.value(QStringLiteral("crc")).toUInt());
        r.header         = quint8(q.value(QStringLiteral("header")).toUInt());
        r.iq             = quint8(q.value(QStringLiteral("iq")).toUInt());
        r.rssi           = qint16(q.value(QStringLiteral("rssi")).toInt());
        r.snr            = qint8(q.value(QStringLiteral("snr")).toInt());
        r.level          = qint16(q.value(QStringLiteral("level")).toInt());
        r.tag            = quint16(q.value(QStringLiteral("tag")).toUInt());
        r.frameCnt       = quint32(q.value(QStringLiteral("frame_cnt")).toUInt());
        r.firstCaptureMs = q.value(QStringLiteral("first_capture_time")).toLongLong();
        r.lastCaptureMs  = q.value(QStringLiteral("last_capture_time")).toLongLong();
        r.hitCount       = quint32(q.value(QStringLiteral("hit_count")).toUInt());
        r.payload        = q.value(QStringLiteral("payload")).toByteArray();   // 采集数据（可能为空）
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

private:
    QSqlDatabase m_db;
};

// ================= scan_data =================
class ScanDataMapper
{
public:
    explicit ScanDataMapper(const QSqlDatabase &db) : m_db(db) {}

    bool upsertHit(qint64 taskId, qint64 templateId, const HitSummary &hit, qint64 capturedAtMs)
    {
        const qint64 rowId = recorddetail::findMergeRowId(m_db, QStringLiteral("scan_data"),
                                                          taskId, hit);
        QSqlQuery q(m_db);
        if (rowId > 0) {
            // 关联写入：同频同 BW 的重复命中 → 合并 SF 位图 + 累加次数 + 刷新末次时间
            q.prepare(QStringLiteral(
                "UPDATE scan_data SET sf=sf|:sf, cr=:cr, ldro=:ldro, crc=:crc, header=:hd, iq=:iq, "
                "rssi=:rssi, snr=:snr, level=:level, tag=:tag, frame_cnt=:fc, "
                "last_capture_time=:cap, hit_count=hit_count+1 WHERE id=:id"));
            recorddetail::bindHit(q, hit);
            q.bindValue(QStringLiteral(":cap"), capturedAtMs);
            q.bindValue(QStringLiteral(":id"), rowId);
            return q.exec();
        }
        q.prepare(QStringLiteral(
            "INSERT INTO scan_data (task_id, template_id, device_id, chip, freq_hz, bw, sf, "
            "cr, ldro, crc, header, iq, rssi, snr, level, tag, frame_cnt, "
            "first_capture_time, last_capture_time, hit_count) "
            "VALUES (:task, :tpl, :dev, :chip, :freq, :bw, :sf, "
            ":cr, :ldro, :crc, :hd, :iq, :rssi, :snr, :level, :tag, :fc, :cap, :cap, 1)"));
        q.bindValue(QStringLiteral(":task"), taskId);
        q.bindValue(QStringLiteral(":tpl"),  templateId);
        recorddetail::bindHit(q, hit);
        q.bindValue(QStringLiteral(":cap"),  capturedAtMs);
        return q.exec();
    }

    QList<HitSummary> selectByTask(qint64 taskId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT device_id, chip, freq_hz, bw, sf, cr, ldro, crc, header, iq, "
            "rssi, snr, level, tag, frame_cnt, last_capture_time FROM scan_data WHERE task_id=:task"));
        q.bindValue(QStringLiteral(":task"), taskId);
        if (!q.exec())
            return {};
        return recorddetail::readHits(q);
    }

private:
    QSqlDatabase m_db;
};

// ================= primary_monitor_data =================
class MonitorDataMapper
{
public:
    explicit MonitorDataMapper(const QSqlDatabase &db) : m_db(db) {}

    bool upsertHit(qint64 taskId, qint64 templateId, const HitSummary &hit, qint64 capturedAtMs)
    {
        const qint64 rowId = recorddetail::findMergeRowId(m_db,
                                                          QStringLiteral("primary_monitor_data"),
                                                          taskId, hit);
        QSqlQuery q(m_db);
        if (rowId > 0) {
            // rssi/level/snr 取"最近一次非 0"的上报值：命中帧的 rssi 只在 CAD 检出时填，
            // RX 确认命中带 0，直接覆盖会把 CAD 的电平冲成 0（历史页电平永远 0 的根因）。
            // payload 同理，空载荷不覆盖已有载荷。
            q.prepare(QStringLiteral(
                "UPDATE primary_monitor_data SET sf=sf|:sf, cr=:cr, ldro=:ldro, crc=:crc, "
                "header=:hd, iq=:iq, "
                "rssi=CASE WHEN :rssi<>0 THEN :rssi ELSE rssi END, "
                "snr=CASE WHEN :snr<>0 THEN :snr ELSE snr END, "
                "level=CASE WHEN :level<>0 THEN :level ELSE level END, "
                "tag=:tag, frame_cnt=:fc, "
                "payload=CASE WHEN length(:pay)>0 THEN :pay ELSE payload END, "
                "last_capture_time=:cap, hit_count=hit_count+1 WHERE id=:id"));
            recorddetail::bindHit(q, hit);
            q.bindValue(QStringLiteral(":pay"), hit.payload);
            q.bindValue(QStringLiteral(":cap"), capturedAtMs);
            q.bindValue(QStringLiteral(":id"), rowId);
            return q.exec();
        }
        q.prepare(QStringLiteral(
            "INSERT INTO primary_monitor_data (task_id, template_id, device_id, chip, freq_hz, bw, sf, "
            "cr, ldro, crc, header, iq, rssi, snr, level, tag, frame_cnt, payload, "
            "first_capture_time, last_capture_time, hit_count) "
            "VALUES (:task, :tpl, :dev, :chip, :freq, :bw, :sf, "
            ":cr, :ldro, :crc, :hd, :iq, :rssi, :snr, :level, :tag, :fc, :pay, :cap, :cap, 1)"));
        q.bindValue(QStringLiteral(":task"), taskId);
        q.bindValue(QStringLiteral(":tpl"),  templateId);
        recorddetail::bindHit(q, hit);
        q.bindValue(QStringLiteral(":pay"),  hit.payload);
        q.bindValue(QStringLiteral(":cap"),  capturedAtMs);
        return q.exec();
    }

    QList<HitSummary> selectByTask(qint64 taskId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT device_id, chip, freq_hz, bw, sf, cr, ldro, crc, header, iq, "
            "rssi, snr, level, tag, frame_cnt, last_capture_time "
            "FROM primary_monitor_data WHERE task_id=:task"));
        q.bindValue(QStringLiteral(":task"), taskId);
        if (!q.exec())
            return {};
        return recorddetail::readHits(q);
    }

    // 按模板的历史记录总数（分页条算页数用，不拉数据）。
    // 与列表查询同一去重口径：同频同 BW 同 SF 的多条命中算一条。
    // taskIds 非空时只算这些任务写的行（任务搜索页勾选后的过滤）
    int countByTemplate(qint64 templateId, const QList<qint64> &taskIds)
    {
        QString where = QStringLiteral("WHERE template_id=:tpl");
        if (!taskIds.isEmpty()) {
            where += QStringLiteral(" AND task_id ") + recorddetail::inClause(taskIds, QStringLiteral("tid"));
        }

        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM (SELECT 1 FROM primary_monitor_data %1 "
            "GROUP BY freq_hz, bw, sf)").arg(where));
        q.bindValue(QStringLiteral(":tpl"), templateId);
        recorddetail::bindInValues(q, taskIds, QStringLiteral("tid"));
        if (!q.exec() || !q.next())
            return 0;
        return q.value(0).toInt();
    }

    // 按模板取一页历史记录：分页由 SQL 完成，UI 不再缓存全量结果。
    // 去重：同频同 BW 同 SF 的多次命中（不同会话各写一行）合成一行——
    // 次数取和、首末捕获取最早/最新、电平与解调参数取最新值（MAX 近似"最近"）。
    // 采集数据取该组里"最近一次非空载荷"（相关子查询，按最后捕获时间倒序取第一条）。
    // 排序固定为"最后捕获时间倒序"，保证翻页结果稳定（id 兜底同时间戳）。
    // taskIds 非空时只统计这些任务的行（去重范围跟着缩小）
    QList<MonitorHistoryRow> selectPageByTemplate(qint64 templateId, int offset, int limit,
                                                  const QList<qint64> &taskIds)
    {
        QString where = QStringLiteral("WHERE template_id=:tpl");
        QString taskCond;               // 主查询用 :tidN
        QString payloadCond;            // 子查询用 :pidN（同名占位符重复出现有驱动差异，分开更稳）
        if (!taskIds.isEmpty()) {
            taskCond = QStringLiteral(" AND task_id ") + recorddetail::inClause(taskIds, QStringLiteral("tid"));
            payloadCond = QStringLiteral(" AND p.task_id ") + recorddetail::inClause(taskIds, QStringLiteral("pid"));
            where += taskCond;
        }

        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT MAX(d.id) AS id, MAX(d.device_id) AS device_id, MAX(d.chip) AS chip, "
            "d.freq_hz, d.bw, d.sf, MAX(d.cr) AS cr, MAX(d.ldro) AS ldro, MAX(d.crc) AS crc, "
            "MAX(d.header) AS header, MAX(d.iq) AS iq, MAX(d.rssi) AS rssi, MAX(d.snr) AS snr, "
            "MAX(d.level) AS level, MAX(d.tag) AS tag, SUM(d.frame_cnt) AS frame_cnt, "
            "MIN(d.first_capture_time) AS first_capture_time, "
            "MAX(d.last_capture_time) AS last_capture_time, SUM(d.hit_count) AS hit_count, "
            "(SELECT p.payload FROM primary_monitor_data p "
            "WHERE p.template_id=:tpl AND p.freq_hz=d.freq_hz AND p.bw=d.bw AND p.sf=d.sf "
            "%1 AND length(p.payload)>0 "
            "ORDER BY p.last_capture_time DESC, p.id DESC LIMIT 1) AS payload "
            "FROM primary_monitor_data d %2 "
            "GROUP BY d.freq_hz, d.bw, d.sf "
            "ORDER BY last_capture_time DESC, id DESC "
            "LIMIT %3 OFFSET %4")
            .arg(payloadCond)
            .arg(where)
            .arg(qMax(0, limit))
            .arg(qMax(0, offset)));
        q.bindValue(QStringLiteral(":tpl"), templateId);
        recorddetail::bindInValues(q, taskIds, QStringLiteral("tid"));
        recorddetail::bindInValues(q, taskIds, QStringLiteral("pid"));
        if (!q.exec())
            return {};
        return recorddetail::readMonitorHistoryRows(q);
    }

    // 删一组历史记录（列表一行 = 同频同 BW 同 SF 的全部库行）。
    // taskIds 非空时只删这些任务的行，别把没勾选的任务一起删掉
    bool removeGroupByTemplate(qint64 templateId, quint32 freqHz, quint8 bw, quint16 sfBit,
                               const QList<qint64> &taskIds)
    {
        QString sql = QStringLiteral(
            "DELETE FROM primary_monitor_data WHERE template_id=:tpl AND freq_hz=:freq "
            "AND bw=:bw AND sf=:sf");
        if (!taskIds.isEmpty()) {
            sql += QStringLiteral(" AND task_id ") + recorddetail::inClause(taskIds, QStringLiteral("tid"));
        }

        QSqlQuery q(m_db);
        q.prepare(sql);
        q.bindValue(QStringLiteral(":tpl"), templateId);
        q.bindValue(QStringLiteral(":freq"), qint64(freqHz));
        q.bindValue(QStringLiteral(":bw"), int(bw));
        q.bindValue(QStringLiteral(":sf"), int(sfBit));
        recorddetail::bindInValues(q, taskIds, QStringLiteral("tid"));
        return q.exec();
    }

private:
    QSqlDatabase m_db;
};

// ================= guard_data =================
class GuardDataMapper
{
public:
    explicit GuardDataMapper(const QSqlDatabase &db) : m_db(db) {}

    bool upsertHit(qint64 taskId, qint64 templateId, const HitSummary &hit,
                   const QByteArray &payload, qint64 capturedAtMs)
    {
        const qint64 rowId = recorddetail::findMergeRowId(m_db, QStringLiteral("guard_data"),
                                                          taskId, hit);
        QSqlQuery q(m_db);
        if (rowId > 0) {
            q.prepare(QStringLiteral(
                "UPDATE guard_data SET sf=sf|:sf, cr=:cr, ldro=:ldro, crc=:crc, header=:hd, iq=:iq, "
                "rssi=:rssi, snr=:snr, level=:level, tag=:tag, frame_cnt=:fc, payload=:pay, "
                "last_capture_time=:cap, hit_count=hit_count+1 WHERE id=:id"));
            recorddetail::bindHit(q, hit);
            q.bindValue(QStringLiteral(":pay"), payload);
            q.bindValue(QStringLiteral(":cap"), capturedAtMs);
            q.bindValue(QStringLiteral(":id"), rowId);
            return q.exec();
        }
        q.prepare(QStringLiteral(
            "INSERT INTO guard_data (task_id, template_id, device_id, chip, freq_hz, bw, sf, "
            "cr, ldro, crc, header, iq, rssi, snr, level, tag, frame_cnt, payload, "
            "first_capture_time, last_capture_time, hit_count) "
            "VALUES (:task, :tpl, :dev, :chip, :freq, :bw, :sf, "
            ":cr, :ldro, :crc, :hd, :iq, :rssi, :snr, :level, :tag, :fc, :pay, :cap, :cap, 1)"));
        q.bindValue(QStringLiteral(":task"), taskId);
        q.bindValue(QStringLiteral(":tpl"),  templateId);
        recorddetail::bindHit(q, hit);
        q.bindValue(QStringLiteral(":pay"),  payload);
        q.bindValue(QStringLiteral(":cap"),  capturedAtMs);
        return q.exec();
    }

    QList<HitSummary> selectByTask(qint64 taskId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT device_id, chip, freq_hz, bw, sf, cr, ldro, crc, header, iq, "
            "rssi, snr, level, tag, frame_cnt, last_capture_time FROM guard_data WHERE task_id=:task"));
        q.bindValue(QStringLiteral(":task"), taskId);
        if (!q.exec())
            return {};
        return recorddetail::readHits(q);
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

#endif // RECORDMAPPERS_H