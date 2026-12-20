#ifndef RECORDMAPPERS_H
#define RECORDMAPPERS_H

#include <QList>
#include <QByteArray>
#include <QDebug>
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
//   ScanDataMapper     —— scan_data（盲扫命中，含 payload）
//   MonitorDataMapper  —— primary_monitor_data（重点扫描/重点监测命中，含 payload）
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
// confirmed 列：1=真命中（kind=1，RX 解出帧、参数实测）0=仅 CAD 检出/未知。
// 用 MAX 合并（见各 mapper），一次真命中即把整组升级为已确认，不会退回疑似。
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
    q.bindValue(QStringLiteral(":conf"), (hit.kind == 1) ? 1 : 0);
}

// payload 绑定的空值归一：CAD 检出（kind=2）没有采集数据，HitSummary::payload 是
// QByteArray()（null 数组），Qt 的 SQLite 驱动会把 null QByteArray 绑成 SQL NULL，
// 而三张命中表的 payload 列都是 NOT NULL——INSERT 会被约束直接拒掉，现象就是
// "只有 RX 解出帧的命中能落库"。INSERT 里统一用 COALESCE(:pay, x'') 兜住 NULL
//（见各 mapper 的 INSERT 语句）；UPDATE 里的 length(:pay)>0 判断对 NULL 天然安全。

// 写库失败不能静默：约束冲突（如 payload NOT NULL）只让 exec 返回 false，
// 之前没有任何日志，表现成"某类命中就是进不了库"，只能靠比对库内容才发现。
inline bool execOrWarn(QSqlQuery &q, const char *what)
{
    if (q.exec())
        return true;
    qWarning() << "[HitMapper]" << what << "失败:" << q.lastError().text();
    return false;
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
        r.dataType       = q.value(QStringLiteral("dataType")).toInt();   // 统一视图：0=扫描 1=重点监测 2=控守
        r.confirmed      = q.value(QStringLiteral("confirmed")).toInt() != 0;
        r.size           = quint16(q.value(QStringLiteral("size")).toUInt());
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

    // 模板 → 会话 id 集合（历史统一查询的归属解析：命中表只认 task_id）。
    // 含进行中的会话（finished_at=0）——历史页要能边跑边看
    QList<qint64> selectIdsByTemplate(qint64 templateId)
    {
        QList<qint64> out;
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("SELECT id FROM task_record WHERE template_id=:tpl"));
        q.bindValue(QStringLiteral(":tpl"), templateId);
        if (!q.exec()) {
            return out;
        }
        while (q.next()) {
            out.append(q.value(0).toLongLong());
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

    // 命中写入（task 键控：归属解析走 task_record，本表不冗余 template_id）
    bool upsertHit(qint64 taskId, const HitSummary &hit, qint64 capturedAtMs)
    {
        const qint64 rowId = recorddetail::findMergeRowId(m_db, QStringLiteral("scan_data"),
                                                          taskId, hit);
        QSqlQuery q(m_db);
        if (rowId > 0) {
            // 关联写入：同频同 BW 的重复命中 → 合并 SF 位图 + 累加次数 + 刷新末次时间
            // payload 与监测表同口径：空载荷不覆盖已有载荷（CAD 检出那次没有采集数据）
            q.prepare(QStringLiteral(
                "UPDATE scan_data SET sf=sf|:sf, cr=:cr, ldro=:ldro, crc=:crc, header=:hd, iq=:iq, "
                "rssi=:rssi, snr=:snr, level=:level, tag=:tag, frame_cnt=:fc, "
                "confirmed=MAX(confirmed, :conf), "
                "size=CASE WHEN :size<>0 THEN :size ELSE size END, "
                "payload=CASE WHEN length(:pay)>0 THEN :pay ELSE payload END, "
                "last_capture_time=:cap, hit_count=hit_count+1 WHERE id=:id"));
            recorddetail::bindHit(q, hit);
            q.bindValue(QStringLiteral(":size"), int(hit.dataLen));
            q.bindValue(QStringLiteral(":pay"), hit.payload);
            q.bindValue(QStringLiteral(":cap"), capturedAtMs);
            q.bindValue(QStringLiteral(":id"), rowId);
            return q.exec();
        }
        q.prepare(QStringLiteral(
            "INSERT INTO scan_data (task_id, device_id, chip, freq_hz, bw, sf, "
            "cr, ldro, crc, header, iq, confirmed, size, rssi, snr, level, tag, frame_cnt, payload, "
            "first_capture_time, last_capture_time, hit_count) "
            "VALUES (:task, :dev, :chip, :freq, :bw, :sf, "
            ":cr, :ldro, :crc, :hd, :iq, :conf, :size, :rssi, :snr, :level, :tag, :fc, "
            "COALESCE(:pay, x''), :cap, :cap, 1)"));
        q.bindValue(QStringLiteral(":task"), taskId);
        recorddetail::bindHit(q, hit);
        q.bindValue(QStringLiteral(":size"), int(hit.dataLen));
        q.bindValue(QStringLiteral(":pay"),  hit.payload);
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

    // 删一组命中（同频同 BW 同 SF 的全部库行，按任务集合过滤；扫描行的解调参数列无意义）
    bool removeGroupByTasks(quint32 freqHz, quint8 bw, quint16 sfBit,
                            const QList<qint64> &taskIds)
    {
        QString sql = QStringLiteral(
            "DELETE FROM scan_data WHERE freq_hz=:freq AND bw=:bw AND sf=:sf");
        if (!taskIds.isEmpty()) {
            sql += QStringLiteral(" AND task_id ") + recorddetail::inClause(taskIds, QStringLiteral("tid"));
        }
        QSqlQuery q(m_db);
        q.prepare(sql);
        q.bindValue(QStringLiteral(":freq"), qint64(freqHz));
        q.bindValue(QStringLiteral(":bw"), int(bw));
        q.bindValue(QStringLiteral(":sf"), int(sfBit));
        recorddetail::bindInValues(q, taskIds, QStringLiteral("tid"));
        return q.exec();
    }

private:
    QSqlDatabase m_db;
};

// ================= primary_monitor_data =================
class MonitorDataMapper
{
public:
    explicit MonitorDataMapper(const QSqlDatabase &db) : m_db(db) {}

    // 命中写入（task 键控）。size 取命中帧 data_len（发送方包长确认值；扫描/CAD 命中为 0）
    bool upsertHit(qint64 taskId, const HitSummary &hit, qint64 capturedAtMs)
    {
        const qint64 rowId = recorddetail::findMergeRowId(m_db,
                                                          QStringLiteral("primary_monitor_data"),
                                                          taskId, hit);
        QSqlQuery q(m_db);
        if (rowId > 0) {
            // rssi/level/snr 取"最近一次非 0"的上报值：命中帧的 rssi 只在 CAD 检出时填，
            // RX 确认命中带 0，直接覆盖会把 CAD 的电平冲成 0（历史页电平永远 0 的根因）。
            // payload 同理，空载荷不覆盖已有载荷；size 取最近非 0 的确认值。
            q.prepare(QStringLiteral(
                "UPDATE primary_monitor_data SET sf=sf|:sf, cr=:cr, ldro=:ldro, crc=:crc, "
                "header=:hd, iq=:iq, "
                "confirmed=MAX(confirmed, :conf), "
                "size=CASE WHEN :size<>0 THEN :size ELSE size END, "
                "rssi=CASE WHEN :rssi<>0 THEN :rssi ELSE rssi END, "
                "snr=CASE WHEN :snr<>0 THEN :snr ELSE snr END, "
                "level=CASE WHEN :level<>0 THEN :level ELSE level END, "
                "tag=:tag, frame_cnt=:fc, "
                "payload=CASE WHEN length(:pay)>0 THEN :pay ELSE payload END, "
                "last_capture_time=:cap, hit_count=hit_count+1 WHERE id=:id"));
            recorddetail::bindHit(q, hit);
            q.bindValue(QStringLiteral(":size"), int(hit.dataLen));
            q.bindValue(QStringLiteral(":pay"), hit.payload);
            q.bindValue(QStringLiteral(":cap"), capturedAtMs);
            q.bindValue(QStringLiteral(":id"), rowId);
            return q.exec();
        }
        q.prepare(QStringLiteral(
            "INSERT INTO primary_monitor_data (task_id, device_id, chip, freq_hz, bw, sf, "
            "cr, ldro, crc, header, iq, confirmed, size, rssi, snr, level, tag, frame_cnt, payload, "
            "first_capture_time, last_capture_time, hit_count) "
            "VALUES (:task, :dev, :chip, :freq, :bw, :sf, "
            ":cr, :ldro, :crc, :hd, :iq, :conf, :size, :rssi, :snr, :level, :tag, :fc, "
            "COALESCE(:pay, x''), :cap, :cap, 1)"));
        q.bindValue(QStringLiteral(":task"), taskId);
        recorddetail::bindHit(q, hit);
        q.bindValue(QStringLiteral(":size"), int(hit.dataLen));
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

    // 删一组历史记录（列表一行 = 同频同 BW 同 SF 的全部库行）。
    // 按 taskIds 过滤（命中表 task 键控，模板/时间归属由 task_record 解析，本表不冗余）；
    // taskIds 为空等于"不加任务过滤"，调用方（DataService）保证已解析出会话集合。
    bool removeGroupByTasks(quint32 freqHz, quint8 bw, quint16 sfBit,
                            const QList<qint64> &taskIds)
    {
        QString sql = QStringLiteral(
            "DELETE FROM primary_monitor_data WHERE freq_hz=:freq AND bw=:bw AND sf=:sf");
        if (!taskIds.isEmpty()) {
            sql += QStringLiteral(" AND task_id ") + recorddetail::inClause(taskIds, QStringLiteral("tid"));
        }

        QSqlQuery q(m_db);
        q.prepare(sql);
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

    bool upsertHit(qint64 taskId, const HitSummary &hit,
                   const QByteArray &payload, qint64 capturedAtMs)
    {
        const qint64 rowId = recorddetail::findMergeRowId(m_db, QStringLiteral("guard_data"),
                                                          taskId, hit);
        QSqlQuery q(m_db);
        if (rowId > 0) {
            // payload 与另两张命中表同口径：空载荷不覆盖已有载荷
            q.prepare(QStringLiteral(
                "UPDATE guard_data SET sf=sf|:sf, cr=:cr, ldro=:ldro, crc=:crc, header=:hd, iq=:iq, "
                "rssi=:rssi, snr=:snr, level=:level, tag=:tag, frame_cnt=:fc, "
                "payload=CASE WHEN length(:pay)>0 THEN :pay ELSE payload END, "
                "confirmed=MAX(confirmed, :conf), "
                "last_capture_time=:cap, hit_count=hit_count+1 WHERE id=:id"));
            recorddetail::bindHit(q, hit);
            q.bindValue(QStringLiteral(":pay"), payload);
            q.bindValue(QStringLiteral(":cap"), capturedAtMs);
            q.bindValue(QStringLiteral(":id"), rowId);
            return q.exec();
        }
        q.prepare(QStringLiteral(
            "INSERT INTO guard_data (task_id, device_id, chip, freq_hz, bw, sf, "
            "cr, ldro, crc, header, iq, confirmed, rssi, snr, level, tag, frame_cnt, payload, "
            "first_capture_time, last_capture_time, hit_count) "
            "VALUES (:task, :dev, :chip, :freq, :bw, :sf, "
            ":cr, :ldro, :crc, :hd, :iq, :conf, :rssi, :snr, :level, :tag, :fc, "
            "COALESCE(:pay, x''), :cap, :cap, 1)"));
        q.bindValue(QStringLiteral(":task"), taskId);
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

    // 删一组控守捕获（同频同 BW 同 SF 的全部库行，按任务集合过滤）
    bool removeGroupByTasks(quint32 freqHz, quint8 bw, quint16 sfBit,
                            const QList<qint64> &taskIds)
    {
        QString sql = QStringLiteral(
            "DELETE FROM guard_data WHERE freq_hz=:freq AND bw=:bw AND sf=:sf");
        if (!taskIds.isEmpty()) {
            sql += QStringLiteral(" AND task_id ") + recorddetail::inClause(taskIds, QStringLiteral("tid"));
        }
        QSqlQuery q(m_db);
        q.prepare(sql);
        q.bindValue(QStringLiteral(":freq"), qint64(freqHz));
        q.bindValue(QStringLiteral(":bw"), int(bw));
        q.bindValue(QStringLiteral(":sf"), int(sfBit));
        recorddetail::bindInValues(q, taskIds, QStringLiteral("tid"));
        return q.exec();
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

// ================= HistoryMapper：历史统一查询（跨三张命中表的只读视图） =================
// 对齐 New ScanDataTableHelper::queryAllHistoryDetail（APQLoraDBHelper.cpp:2894-2960）
// 的 UNION ALL 形态：三张命中表各自 GROUP BY (freq_hz, bw, sf) 后拼接，dataType 区分——
//   scan_data → 0（扫描行：解调参数命中帧本就不带，UI 按 dataType 显示 "-"）
//   primary_monitor_data → 1（重点监测）    guard_data → 2（控守）
// 归属过滤只用 taskIds（命中表 task 键控）；"模板/时间范围 → 会话集合"的解析
// 在 DataService 层经 task_record 完成，本 mapper 不认识模板。
// 分页由外层包装完成（UNION 内层不能直接 LIMIT 翻页）。
// 层级说明：本 mapper 跨表只读，独立于"一 mapper 一表"的写规则；写仍各归各表 mapper。
class HistoryMapper
{
public:
    explicit HistoryMapper(const QSqlDatabase &db) : m_db(db) {}

    // 统一计数：与列表同一去重口径（同频同 BW 同 SF 算一条），条数算页数用
    int count(const QList<qint64> &taskIds) const
    {
        QList<qint64> bindValues;
        QSqlQuery q(m_db);
        if (!q.prepare(QStringLiteral("SELECT COUNT(*) FROM (%1)").arg(unionSql(taskIds, &bindValues)))) {
            // prepare 失败时 stmt 无效，exec 会误报 "Parameter count mismatch"，
            // 真实错误在这里才看得到——必须单独告警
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
            return 0;   // 空结果集（COUNT(*) 恒有一行，这里只是防御）
        }
        return q.value(0).toInt();
    }

    // 统一分页：外层 ORDER BY + LIMIT/OFFSET；排序固定"最后捕获倒序"（id 兜底稳定翻页）
    QList<MonitorHistoryRow> selectPage(int offset, int limit,
                                        const QList<qint64> &taskIds) const
    {
        QList<qint64> bindValues;
        QSqlQuery q(m_db);
        QString sql = QStringLiteral("SELECT * FROM (%1)").arg(unionSql(taskIds, &bindValues));
        sql += QStringLiteral(" ORDER BY last_capture_time DESC, id DESC LIMIT %1 OFFSET %2")
                   .arg(qMax(0, limit)).arg(qMax(0, offset));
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
        return recorddetail::readMonitorHistoryRows(q);
    }

private:
    // ============ 绑定机制说明（2026-12-18 实测教训） ============
    // 全部用位置占位符（?），SQL 字符串与绑定值严格按出现顺序同步生成。
    // 不用命名占位符的原因：QSQLITE 在 exec 时校验"语句参数个数 == 绑定值个数"，
    // 命名方案下三段占位符集合随段内子查询变化（早期扫描段没有 payload 子查询），
    // 多余绑定值触发 "Parameter count mismatch"，整个查询静默失败——Python 模拟（sqlite3
    // 忽略多余命名参数）查得通、Qt 里查不出来，两边行为不一致最难排查。

    // task 过滤：AND <alias>.task_id IN (?,?,...)；值按出现顺序追加进 values
    static QString idIn(const QList<qint64> &taskIds, QList<qint64> *values,
                        const QString &alias)
    {
        if (taskIds.isEmpty()) {
            return QString();
        }
        QStringList marks;
        for (int i = 0; i < taskIds.size(); ++i) {
            marks.append(QStringLiteral("?"));
            values->append(taskIds.at(i));
        }
        return QStringLiteral(" AND %1.task_id IN (%2)").arg(alias, marks.join(','));
    }

    // 最近一次非空载荷子查询（三段通用：scan_data 也已落 payload 列）
    // 注意结尾必须带空格：后面直接拼 "FROM ..."，少空格会拼出 "payloadFROM" 导致语法错误
    static QString payloadSub(const QString &table, const QList<qint64> &taskIds,
                              QList<qint64> *values)
    {
        return QStringLiteral(
            "(SELECT p.payload FROM %1 p WHERE p.freq_hz=d.freq_hz AND p.bw=d.bw "
            "AND p.sf=d.sf%2 AND length(p.payload)>0 "
            "ORDER BY p.last_capture_time DESC, p.id DESC LIMIT 1) AS payload ")
            .arg(table, idIn(taskIds, values, QStringLiteral("p")));
    }

    // 单段查询。三段列清单必须完全一致：
    //   size 只有 scan_data / primary_monitor_data 有列（命中帧 data_len）→ guard_data 用字面量 0 占位；
    //   解调参数列（cr/crc/iq/header/confirmed）三表都有，照常带出——扫描行是否显示
    //   由 UI 按 dataType + confirmed 决定（对齐 New"数据层带全套、界面选择显示"）。
    //   rssi/snr/tag 也必须带出：readMonitorHistoryRows 按列名回读，缺列会刷
    //   "QSqlQuery::value: unknown field name" 告警，取到的值恒为 0。
    QString segmentSql(const QString &table, int dataType,
                       const QList<qint64> &taskIds, QList<qint64> *values) const
    {
        const QString sizeExpr = (dataType == 2) ? QStringLiteral("0")
                                                 : QStringLiteral("MAX(d.size)");
        QString sql = QStringLiteral(
            "SELECT MAX(d.id) AS id, MAX(d.device_id) AS device_id, MAX(d.chip) AS chip, "
            "d.freq_hz, d.bw, d.sf, "
            "MAX(d.level) AS level, MAX(d.rssi) AS rssi, MAX(d.snr) AS snr, MAX(d.tag) AS tag, "
            "SUM(d.hit_count) AS hit_count, "
            "MAX(d.frame_cnt) AS frame_cnt, "
            "MIN(d.first_capture_time) AS first_capture_time, "
            "MAX(d.last_capture_time) AS last_capture_time, "
            "MAX(d.cr) AS cr, MAX(d.ldro) AS ldro, MAX(d.crc) AS crc, "
            "MAX(d.header) AS header, MAX(d.iq) AS iq, MAX(d.confirmed) AS confirmed, "
            "%1 AS size, "
            "%2 AS dataType, ").arg(sizeExpr, QString::number(dataType));

        // 载荷子查询在 SELECT 列表里：它的 ? 先出现，绑定值先收集
        sql += payloadSub(table, taskIds, values);

        // WHERE 的 ? 后出现，绑定值后收集——与 SQL 里 ? 的物理顺序严格一致
        sql += QStringLiteral("FROM %1 d WHERE 1=1%2 GROUP BY d.freq_hz, d.bw, d.sf")
                   .arg(table, idIn(taskIds, values, QStringLiteral("d")));
        return sql;
    }

    QString unionSql(const QList<qint64> &taskIds, QList<qint64> *values) const
    {
        return segmentSql(QStringLiteral("scan_data"), 0, taskIds, values)
             + QStringLiteral("\nUNION ALL\n")
             + segmentSql(QStringLiteral("primary_monitor_data"), 1, taskIds, values)
             + QStringLiteral("\nUNION ALL\n")
             + segmentSql(QStringLiteral("guard_data"), 2, taskIds, values);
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