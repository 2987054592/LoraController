#include "recordmappers.h"

namespace recorddetail {

// 写库失败不能静默：约束冲突只会让 exec 返回 false，没有日志就表现为"某类命中进不了库"。
bool execOrWarn(QSqlQuery &q, const char *what)
{
    if (q.exec())
        return true;
    qWarning() << "[HitMapper]" << what << "失败:" << q.lastError().text();
    return false;
}

// 主表快照字段统一绑定（三张主表/三张明细表同构的字段集合）
void bindSnapshot(QSqlQuery &q, const HitSummary &hit)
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
qint64 findMainId(const QSqlDatabase &db, const QString &mainTable,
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
bool writeHitInTxn(QSqlDatabase db, const QString &mainTable,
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
bool writeHit(QSqlDatabase db, const QString &mainTable,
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
bool removeMainWithDetails(QSqlDatabase db, const QString &mainTable,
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
QList<HitSummary> readHits(QSqlQuery &q)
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
QList<MonitorHistoryRow> readMonitorHistoryRows(QSqlQuery &q)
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
QList<HitDetailRow> readDetailRows(QSqlQuery &q)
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