#ifndef TEMPLATEMAPPER_H
#define TEMPLATEMAPPER_H

#include <QList>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QSqlDatabase>
#include <QSqlQuery>

#include "templateservice.h"

// TemplateMapper：配置库（loraSystem.db）七张模板表（身份/策略/参数三层）的 SQL 访问层。
// 无状态短生命期对象：Service 从连接池租借连接后构造，栈上使用；SQL 全部收拢在此。
// 职责边界：只做 prepare/bind/exec 与行↔结构体映射；
//          不做业务逻辑、不管事务（事务边界归 TemplateService）、不持 DataManager。
// 条目保存为"全量替换"：deleteXxx + insertXxx（由 Service 在一个事务内编排）。
class TemplateMapper
{
public:
    explicit TemplateMapper(const QSqlDatabase &db) : m_db(db) {}

    // ---- 身份行（template_record）----
    bool insertRecord(const TemplateInfo &info, qint64 &outId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO template_record (type, name, is_shortcut, sync_word, created_at, updated_at) "
            "VALUES (:type, :name, :shortcut, :sw, :created, :updated)"));
        const qint64 ts = QDateTime::currentMSecsSinceEpoch();   // 落库时间在 Mapper 生成
        q.bindValue(QStringLiteral(":type"), int(info.type));
        q.bindValue(QStringLiteral(":name"), info.name);
        q.bindValue(QStringLiteral(":shortcut"), info.isShortcut ? 1 : 0);
        q.bindValue(QStringLiteral(":sw"), int(info.syncWord));
        q.bindValue(QStringLiteral(":created"), ts);
        q.bindValue(QStringLiteral(":updated"), ts);
        if (!q.exec())
            return false;
        outId = q.lastInsertId().toLongLong();
        return true;
    }

    bool updateRecord(const TemplateInfo &info)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "UPDATE template_record SET type=:type, name=:name, is_shortcut=:shortcut, "
            "sync_word=:sw, updated_at=:updated WHERE id=:id"));
        q.bindValue(QStringLiteral(":type"), int(info.type));
        q.bindValue(QStringLiteral(":name"), info.name);
        q.bindValue(QStringLiteral(":shortcut"), info.isShortcut ? 1 : 0);
        q.bindValue(QStringLiteral(":sw"), int(info.syncWord));
        q.bindValue(QStringLiteral(":updated"), QDateTime::currentMSecsSinceEpoch());
        q.bindValue(QStringLiteral(":id"), info.id);
        if (!q.exec())
            return false;
        return q.numRowsAffected() > 0;   // id 不存在时 exec 成功但 0 行受影响，按失败返回
    }

    bool selectRecord(qint64 id, TemplateInfo &out)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("SELECT * FROM template_record WHERE id=:id"));
        q.bindValue(QStringLiteral(":id"), id);
        if (!q.exec() || !q.next())
            return false;
        readIdentity(q, out);
        return true;
    }

    // where 为内部白名单常量（QString()/is_shortcut=1 ORDER BY ...），不接受外部输入
    QList<TemplateInfo> selectAll(const QString &where)
    {
        QList<TemplateInfo> out;
        QSqlQuery q(m_db);
        const QString sql = QStringLiteral("SELECT * FROM template_record")
                            + (where.isEmpty() ? QString() : QStringLiteral(" WHERE ") + where);
        if (q.exec(sql)) {
            while (q.next()) {
                TemplateInfo info;
                readIdentity(q, info);
                out.append(info);
            }
        }
        return out;
    }

    bool deleteRecord(qint64 id)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("DELETE FROM template_record WHERE id=:id"));
        q.bindValue(QStringLiteral(":id"), id);
        return q.exec();
    }

    // ---- template_scan_channel（一行 = 一颗芯片）----
    bool deleteScanChannels(qint64 templateId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("DELETE FROM template_scan_channel WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        return q.exec();
    }

    bool insertScanChannels(const QList<TemplateScanChannel> &items)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO template_scan_channel ("
            "template_id, device_id, chip, is_enable, freq_start, freq_stop, "
            "ch_500k_enable, ch_500k_step, ch_500k_sf_bit, ch_500k_custom, "
            "ch_250k_enable, ch_250k_step, ch_250k_sf_bit, ch_250k_custom, "
            "ch_125k_enable, ch_125k_step, ch_125k_sf_bit, ch_125k_custom, "
            "ch_625k_enable, ch_625k_step, ch_625k_sf_bit, ch_625k_custom) "
            "VALUES ("
            ":tid, :dev, :chip, :en, :fs, :fe, "
            ":e5, :t5, :sf5, :c5, "
            ":e25, :t25, :sf25, :c25, "
            ":e12, :t12, :sf12, :c12, "
            ":e62, :t62, :sf62, :c62)"));
        for (const TemplateScanChannel &it : items) {
            q.bindValue(QStringLiteral(":tid"), it.templateId);
            q.bindValue(QStringLiteral(":dev"), int(it.deviceId));
            q.bindValue(QStringLiteral(":chip"), int(it.chip));
            q.bindValue(QStringLiteral(":en"), it.isEnable ? 1 : 0);
            q.bindValue(QStringLiteral(":fs"), qint64(it.freqStartHz));
            q.bindValue(QStringLiteral(":fe"), qint64(it.freqStopHz));
            q.bindValue(QStringLiteral(":e5"), it.ch500kEnable ? 1 : 0);
            q.bindValue(QStringLiteral(":t5"), qint64(it.ch500kStep));
            q.bindValue(QStringLiteral(":sf5"), int(it.ch500kSfBit));
            q.bindValue(QStringLiteral(":c5"), it.ch500kCustom ? 1 : 0);
            q.bindValue(QStringLiteral(":e25"), it.ch250kEnable ? 1 : 0);
            q.bindValue(QStringLiteral(":t25"), qint64(it.ch250kStep));
            q.bindValue(QStringLiteral(":sf25"), int(it.ch250kSfBit));
            q.bindValue(QStringLiteral(":c25"), it.ch250kCustom ? 1 : 0);
            q.bindValue(QStringLiteral(":e12"), it.ch125kEnable ? 1 : 0);
            q.bindValue(QStringLiteral(":t12"), qint64(it.ch125kStep));
            q.bindValue(QStringLiteral(":sf12"), int(it.ch125kSfBit));
            q.bindValue(QStringLiteral(":c12"), it.ch125kCustom ? 1 : 0);
            q.bindValue(QStringLiteral(":e62"), it.ch625kEnable ? 1 : 0);
            q.bindValue(QStringLiteral(":t62"), qint64(it.ch625kStep));
            q.bindValue(QStringLiteral(":sf62"), int(it.ch625kSfBit));
            q.bindValue(QStringLiteral(":c62"), it.ch625kCustom ? 1 : 0);
            if (!q.exec())
                return false;
        }
        return true;
    }

    // 读通道行；返回 false 表示查询本身失败（与"查到了 0 行"区分开，
    // 调用方在事务内做全量替换时必须先确认读成功，否则会误删其余通道）。
    bool selectScanChannels(qint64 templateId, bool all, QList<TemplateScanChannel> &out)
    {
        QSqlQuery q(m_db);
        const QString sql = QStringLiteral(
            "SELECT * FROM template_scan_channel WHERE template_id=:id")
            + (all ? QString() : QStringLiteral(" AND is_enable=1"));
        q.prepare(sql);
        q.bindValue(QStringLiteral(":id"), templateId);
        if (!q.exec())
            return false;
        while (q.next()) {
            TemplateScanChannel it;
            it.id = q.value(QStringLiteral("id")).toLongLong();
            it.templateId = templateId;
            it.deviceId = quint8(q.value(QStringLiteral("device_id")).toUInt());
            it.chip = quint8(q.value(QStringLiteral("chip")).toUInt());
            it.isEnable = q.value(QStringLiteral("is_enable")).toInt() != 0;
            it.freqStartHz = q.value(QStringLiteral("freq_start")).toUInt();
            it.freqStopHz = q.value(QStringLiteral("freq_stop")).toUInt();
            it.ch500kEnable = q.value(QStringLiteral("ch_500k_enable")).toInt() != 0;
            it.ch500kStep = q.value(QStringLiteral("ch_500k_step")).toUInt();
            it.ch500kSfBit = quint16(q.value(QStringLiteral("ch_500k_sf_bit")).toUInt());
            it.ch500kCustom = q.value(QStringLiteral("ch_500k_custom")).toInt() != 0;
            it.ch250kEnable = q.value(QStringLiteral("ch_250k_enable")).toInt() != 0;
            it.ch250kStep = q.value(QStringLiteral("ch_250k_step")).toUInt();
            it.ch250kSfBit = quint16(q.value(QStringLiteral("ch_250k_sf_bit")).toUInt());
            it.ch250kCustom = q.value(QStringLiteral("ch_250k_custom")).toInt() != 0;
            it.ch125kEnable = q.value(QStringLiteral("ch_125k_enable")).toInt() != 0;
            it.ch125kStep = q.value(QStringLiteral("ch_125k_step")).toUInt();
            it.ch125kSfBit = quint16(q.value(QStringLiteral("ch_125k_sf_bit")).toUInt());
            it.ch125kCustom = q.value(QStringLiteral("ch_125k_custom")).toInt() != 0;
            it.ch625kEnable = q.value(QStringLiteral("ch_625k_enable")).toInt() != 0;
            it.ch625kStep = q.value(QStringLiteral("ch_625k_step")).toUInt();
            it.ch625kSfBit = quint16(q.value(QStringLiteral("ch_625k_sf_bit")).toUInt());
            it.ch625kCustom = q.value(QStringLiteral("ch_625k_custom")).toInt() != 0;
            out.append(it);
        }
        return true;
    }

    // ---- 扫描策略（template_scan_profile，1:1）----
    bool upsertScanProfile(const TemplateScanProfile &p)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT OR REPLACE INTO template_scan_profile ("
            "template_id, is_coverage_assoc, min_cad_scan_channels, exec_times, "
            "is_auto_detect, ad_time, ad_count, "
            "is_auto_guard, ac_time, ac_detect_count, ac_count) "
            "VALUES (:tid, :cov, :minCad, :exec, :adOn, :adTime, :adCount, "
            ":acOn, :acTime, :acDetect, :acCount)"));
        q.bindValue(QStringLiteral(":tid"), p.templateId);
        q.bindValue(QStringLiteral(":cov"), p.isCoverageAssoc ? 1 : 0);
        q.bindValue(QStringLiteral(":minCad"), int(p.minCadScanChannels));
        q.bindValue(QStringLiteral(":exec"), int(p.execTimes));
        q.bindValue(QStringLiteral(":adOn"), p.isAutoDetect ? 1 : 0);
        q.bindValue(QStringLiteral(":adTime"), qint64(p.adTimeMin));
        q.bindValue(QStringLiteral(":adCount"), qint64(p.adCount));
        q.bindValue(QStringLiteral(":acOn"), p.isAutoGuard ? 1 : 0);
        q.bindValue(QStringLiteral(":acTime"), qint64(p.acTimeMin));
        q.bindValue(QStringLiteral(":acDetect"), qint64(p.acDetectCount));
        q.bindValue(QStringLiteral(":acCount"), qint64(p.acCount));
        return q.exec();
    }

    bool selectScanProfile(qint64 templateId, TemplateScanProfile &out)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT * FROM template_scan_profile WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        if (!q.exec() || !q.next())
            return false;
        out.templateId = templateId;
        out.isCoverageAssoc = q.value(QStringLiteral("is_coverage_assoc")).toInt() != 0;
        out.minCadScanChannels = quint8(q.value(QStringLiteral("min_cad_scan_channels")).toUInt());
        out.execTimes = quint16(q.value(QStringLiteral("exec_times")).toUInt());
        out.isAutoDetect = q.value(QStringLiteral("is_auto_detect")).toInt() != 0;
        out.adTimeMin = q.value(QStringLiteral("ad_time")).toUInt();
        out.adCount = q.value(QStringLiteral("ad_count")).toUInt();
        out.isAutoGuard = q.value(QStringLiteral("is_auto_guard")).toInt() != 0;
        out.acTimeMin = q.value(QStringLiteral("ac_time")).toUInt();
        out.acDetectCount = q.value(QStringLiteral("ac_detect_count")).toUInt();
        out.acCount = q.value(QStringLiteral("ac_count")).toUInt();
        return true;
    }

    bool deleteScanProfile(qint64 templateId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("DELETE FROM template_scan_profile WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        return q.exec();
    }

    // ---- template_monitor（重点扫描）----
    bool deleteMonitorItems(qint64 templateId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("DELETE FROM template_monitor WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        return q.exec();
    }

    bool insertMonitorItems(const QList<TemplateMonitorItem> &items)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO template_monitor ("
            "template_id, is_enable, freq_hz, sf, bw, cr, size, size_max, ldro, "
            "iq_reverse, crc_enable, header, history_type, history_id, created_at) "
            "VALUES ("
            ":tid, :en, :freq, :sf, :bw, :cr, :size, :sizemax, :ldro, "
            ":iq, :crc, :hd, :ht, :hid, :created)"));
        const qint64 now = QDateTime::currentMSecsSinceEpoch();   // 落库时间在 Mapper 生成
        for (const TemplateMonitorItem &it : items) {
            q.bindValue(QStringLiteral(":tid"), it.templateId);
            q.bindValue(QStringLiteral(":en"), it.isEnable ? 1 : 0);
            q.bindValue(QStringLiteral(":freq"), qint64(it.freqHz));
            q.bindValue(QStringLiteral(":sf"), int(it.sf));
            q.bindValue(QStringLiteral(":bw"), int(it.bw));
            q.bindValue(QStringLiteral(":cr"), int(it.crMask));
            q.bindValue(QStringLiteral(":size"), int(it.size));
            q.bindValue(QStringLiteral(":sizemax"), int(it.sizeMax));
            q.bindValue(QStringLiteral(":ldro"), int(it.ldro));
            q.bindValue(QStringLiteral(":iq"), it.iqReverse ? 1 : 0);
            q.bindValue(QStringLiteral(":crc"), it.crcEnable ? 1 : 0);
            q.bindValue(QStringLiteral(":hd"), it.header ? 1 : 0);
            q.bindValue(QStringLiteral(":ht"), int(it.historyType));
            q.bindValue(QStringLiteral(":hid"), it.historyId);
            // 已有时间就沿用（全量替换重存时不该把添加时间刷成当前时间）
            q.bindValue(QStringLiteral(":created"), it.createdAt > 0 ? it.createdAt : now);
            if (!q.exec())
                return false;
        }
        return true;
    }

    QList<TemplateMonitorItem> selectMonitorItems(qint64 templateId, bool all)
    {
        QList<TemplateMonitorItem> out;
        QSqlQuery q(m_db);
        const QString sql = QStringLiteral(
            "SELECT * FROM template_monitor WHERE template_id=:id")
            + (all ? QString() : QStringLiteral(" AND is_enable=1"));
        q.prepare(sql);
        q.bindValue(QStringLiteral(":id"), templateId);
        if (q.exec())
            out = readMonitorItems(q);
        return out;
    }

    // 按模板统计条目数（"已添加"页算总页数用）
    int countMonitorItems(qint64 templateId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM template_monitor WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        if (!q.exec() || !q.next())
            return 0;
        return q.value(0).toInt();
    }

    // 按模板取一页条目：分页由 SQL 完成，UI 不缓存全量结果。
    // 排序固定为"添加时间倒序"，保证翻页结果稳定（id 兜底同一时刻写入的多行）。
    QList<TemplateMonitorItem> selectMonitorPage(qint64 templateId, int offset, int limit)
    {
        QList<TemplateMonitorItem> out;
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT * FROM template_monitor WHERE template_id=:id "
            "ORDER BY created_at DESC, id DESC "
            "LIMIT %1 OFFSET %2").arg(qMax(0, limit)).arg(qMax(0, offset)));
        q.bindValue(QStringLiteral(":id"), templateId);
        if (q.exec())
            out = readMonitorItems(q);
        return out;
    }

    // 按主键改启用态：勾选是单行变更，不必整表重存
    bool updateMonitorItemEnabled(qint64 id, bool on)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "UPDATE template_monitor SET is_enable=:en WHERE id=:id"));
        q.bindValue(QStringLiteral(":en"), on ? 1 : 0);
        q.bindValue(QStringLiteral(":id"), id);
        if (!q.exec())
            return false;
        return q.numRowsAffected() > 0;
    }

    // 按主键删单条（操作列的"删除"）
    bool deleteMonitorItem(qint64 id)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("DELETE FROM template_monitor WHERE id=:id"));
        q.bindValue(QStringLiteral(":id"), id);
        if (!q.exec())
            return false;
        return q.numRowsAffected() > 0;
    }

    // ---- 重点扫描策略（template_monitor_profile，1:1）----
    bool upsertMonitorProfile(const TemplateMonitorProfile &p)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT OR REPLACE INTO template_monitor_profile ("
            "template_id, is_auto_guard, ac_time, ac_detect_count, ac_count) "
            "VALUES (:tid, :on, :acTime, :acDetect, :acCount)"));
        q.bindValue(QStringLiteral(":tid"), p.templateId);
        q.bindValue(QStringLiteral(":on"), p.isAutoGuard ? 1 : 0);
        q.bindValue(QStringLiteral(":acTime"), qint64(p.acTimeMin));
        q.bindValue(QStringLiteral(":acDetect"), qint64(p.acDetectCount));
        q.bindValue(QStringLiteral(":acCount"), qint64(p.acCount));
        return q.exec();
    }

    bool selectMonitorProfile(qint64 templateId, TemplateMonitorProfile &out)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT * FROM template_monitor_profile WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        if (!q.exec() || !q.next())
            return false;
        out.templateId = templateId;
        out.isAutoGuard = q.value(QStringLiteral("is_auto_guard")).toInt() != 0;
        out.acTimeMin = q.value(QStringLiteral("ac_time")).toUInt();
        out.acDetectCount = q.value(QStringLiteral("ac_detect_count")).toUInt();
        out.acCount = q.value(QStringLiteral("ac_count")).toUInt();
        return true;
    }

    bool deleteMonitorProfile(qint64 templateId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("DELETE FROM template_monitor_profile WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        return q.exec();
    }

    // ---- 重点扫描遍历矩阵（template_monitor_scan_param，1:1）----
    bool upsertMonitorScanParam(const TemplateMonitorScanParam &p)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT OR REPLACE INTO template_monitor_scan_param ("
            "template_id, cr_mask, start_size, stop_size, "
            "iq_reverse_mask, crc_enable_mask, sync_heads) "
            "VALUES (:tid, :cr, :start, :stop, :iq, :crc, :sync)"));
        q.bindValue(QStringLiteral(":tid"), p.templateId);
        q.bindValue(QStringLiteral(":cr"), int(p.crMask));
        q.bindValue(QStringLiteral(":start"), int(p.startSize));
        q.bindValue(QStringLiteral(":stop"), int(p.stopSize));
        q.bindValue(QStringLiteral(":iq"), int(p.iqReverseMask));
        q.bindValue(QStringLiteral(":crc"), int(p.crcEnableMask));
        q.bindValue(QStringLiteral(":sync"), p.syncHeads);
        return q.exec();
    }

    bool selectMonitorScanParam(qint64 templateId, TemplateMonitorScanParam &out)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT * FROM template_monitor_scan_param WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        if (!q.exec() || !q.next())
            return false;
        out.templateId = templateId;
        out.crMask = quint8(q.value(QStringLiteral("cr_mask")).toUInt());
        out.startSize = quint16(q.value(QStringLiteral("start_size")).toUInt());
        out.stopSize = quint16(q.value(QStringLiteral("stop_size")).toUInt());
        out.iqReverseMask = quint8(q.value(QStringLiteral("iq_reverse_mask")).toUInt());
        out.crcEnableMask = quint8(q.value(QStringLiteral("crc_enable_mask")).toUInt());
        out.syncHeads = q.value(QStringLiteral("sync_heads")).toString();
        return true;
    }

    bool deleteMonitorScanParam(qint64 templateId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "DELETE FROM template_monitor_scan_param WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        return q.exec();
    }

    // ---- template_guard（控守）----
    bool deleteGuardItems(qint64 templateId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("DELETE FROM template_guard WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        return q.exec();
    }

    bool insertGuardItems(const QList<TemplateGuardItem> &items)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT INTO template_guard ("
            "template_id, is_enable, freq_hz, sf, bw, cr, size, ldro, "
            "iq_reverse, crc_enable, header, history_type, history_id) "
            "VALUES ("
            ":tid, :en, :freq, :sf, :bw, :cr, :size, :ldro, "
            ":iq, :crc, :hd, :ht, :hid)"));
        for (const TemplateGuardItem &it : items) {
            q.bindValue(QStringLiteral(":tid"), it.templateId);
            q.bindValue(QStringLiteral(":en"), it.isEnable ? 1 : 0);
            q.bindValue(QStringLiteral(":freq"), qint64(it.freqHz));
            q.bindValue(QStringLiteral(":sf"), int(it.sf));
            q.bindValue(QStringLiteral(":bw"), int(it.bw));
            q.bindValue(QStringLiteral(":cr"), int(it.crMask));
            q.bindValue(QStringLiteral(":size"), int(it.size));
            q.bindValue(QStringLiteral(":ldro"), int(it.ldro));
            q.bindValue(QStringLiteral(":iq"), it.iqReverse ? 1 : 0);
            q.bindValue(QStringLiteral(":crc"), it.crcEnable ? 1 : 0);
            q.bindValue(QStringLiteral(":hd"), it.header ? 1 : 0);
            q.bindValue(QStringLiteral(":ht"), int(it.historyType));
            q.bindValue(QStringLiteral(":hid"), it.historyId);
            if (!q.exec())
                return false;
        }
        return true;
    }

    QList<TemplateGuardItem> selectGuardItems(qint64 templateId, bool all)
    {
        QList<TemplateGuardItem> out;
        QSqlQuery q(m_db);
        const QString sql = QStringLiteral(
            "SELECT * FROM template_guard WHERE template_id=:id")
            + (all ? QString() : QStringLiteral(" AND is_enable=1"));
        q.prepare(sql);
        q.bindValue(QStringLiteral(":id"), templateId);
        if (q.exec()) {
            while (q.next()) {
                TemplateGuardItem it;
                it.id = q.value(QStringLiteral("id")).toLongLong();
                it.templateId = templateId;
                it.isEnable = q.value(QStringLiteral("is_enable")).toInt() != 0;
                it.freqHz = q.value(QStringLiteral("freq_hz")).toUInt();
                it.sf = quint8(q.value(QStringLiteral("sf")).toUInt());
                it.bw = quint8(q.value(QStringLiteral("bw")).toUInt());
                it.crMask = quint8(q.value(QStringLiteral("cr")).toUInt());
                it.size = quint16(q.value(QStringLiteral("size")).toUInt());
                it.ldro = quint8(q.value(QStringLiteral("ldro")).toUInt());
                it.iqReverse = q.value(QStringLiteral("iq_reverse")).toInt() != 0;
                it.crcEnable = q.value(QStringLiteral("crc_enable")).toInt() != 0;
                it.header = q.value(QStringLiteral("header")).toInt() != 0;
                it.historyType = qint8(q.value(QStringLiteral("history_type")).toInt());
                it.historyId = q.value(QStringLiteral("history_id")).toLongLong();
                out.append(it);
            }
        }
        return out;
    }

    // 控守条目分页（"已添加"页）：COUNT + LIMIT/OFFSET，排序按 id 倒序保证翻页稳定
    int countGuardItems(qint64 templateId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM template_guard WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        if (!q.exec() || !q.next())
            return 0;
        return q.value(0).toInt();
    }

    QList<TemplateGuardItem> selectGuardPage(qint64 templateId, int offset, int limit)
    {
        QList<TemplateGuardItem> out;
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT * FROM template_guard WHERE template_id=:id "
            "ORDER BY id DESC LIMIT %1 OFFSET %2")
            .arg(qMax(0, limit)).arg(qMax(0, offset)));
        q.bindValue(QStringLiteral(":id"), templateId);
        if (q.exec()) {
            while (q.next()) {
                TemplateGuardItem it;
                it.id = q.value(QStringLiteral("id")).toLongLong();
                it.templateId = templateId;
                it.isEnable = q.value(QStringLiteral("is_enable")).toInt() != 0;
                it.freqHz = q.value(QStringLiteral("freq_hz")).toUInt();
                it.sf = quint8(q.value(QStringLiteral("sf")).toUInt());
                it.bw = quint8(q.value(QStringLiteral("bw")).toUInt());
                it.crMask = quint8(q.value(QStringLiteral("cr")).toUInt());
                it.size = quint16(q.value(QStringLiteral("size")).toUInt());
                it.ldro = quint8(q.value(QStringLiteral("ldro")).toUInt());
                it.iqReverse = q.value(QStringLiteral("iq_reverse")).toInt() != 0;
                it.crcEnable = q.value(QStringLiteral("crc_enable")).toInt() != 0;
                it.header = q.value(QStringLiteral("header")).toInt() != 0;
                it.historyType = qint8(q.value(QStringLiteral("history_type")).toInt());
                it.historyId = q.value(QStringLiteral("history_id")).toLongLong();
                out.append(it);
            }
        }
        return out;
    }

    bool updateGuardItemEnabled(qint64 id, bool on)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "UPDATE template_guard SET is_enable=:en WHERE id=:id"));
        q.bindValue(QStringLiteral(":en"), on ? 1 : 0);
        q.bindValue(QStringLiteral(":id"), id);
        if (!q.exec())
            return false;
        return q.numRowsAffected() > 0;
    }

    bool deleteGuardItem(qint64 id)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("DELETE FROM template_guard WHERE id=:id"));
        q.bindValue(QStringLiteral(":id"), id);
        if (!q.exec())
            return false;
        return q.numRowsAffected() > 0;
    }

    // ---- 控守策略（template_guard_profile，1:1）----
    bool upsertGuardProfile(const TemplateGuardProfile &p)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "INSERT OR REPLACE INTO template_guard_profile ("
            "template_id, is_auto_collect, ac_time, ac_count, exec_times) "
            "VALUES (:tid, :on, :acTime, :acCount, :exec)"));
        q.bindValue(QStringLiteral(":tid"), p.templateId);
        q.bindValue(QStringLiteral(":on"), p.isAutoCollect ? 1 : 0);
        q.bindValue(QStringLiteral(":acTime"), qint64(p.acTimeMin));
        q.bindValue(QStringLiteral(":acCount"), qint64(p.acCount));
        q.bindValue(QStringLiteral(":exec"), int(p.execTimes));
        return q.exec();
    }

    bool selectGuardProfile(qint64 templateId, TemplateGuardProfile &out)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral(
            "SELECT * FROM template_guard_profile WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        if (!q.exec() || !q.next())
            return false;
        out.templateId = templateId;
        out.isAutoCollect = q.value(QStringLiteral("is_auto_collect")).toInt() != 0;
        out.acTimeMin = q.value(QStringLiteral("ac_time")).toUInt();
        out.acCount = q.value(QStringLiteral("ac_count")).toUInt();
        out.execTimes = quint16(q.value(QStringLiteral("exec_times")).toUInt());
        return true;
    }

    bool deleteGuardProfile(qint64 templateId)
    {
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("DELETE FROM template_guard_profile WHERE template_id=:id"));
        q.bindValue(QStringLiteral(":id"), templateId);
        return q.exec();
    }

private:
    // 结果集 → 重点扫描条目行（selectMonitorItems / selectMonitorPage 共用）
    static QList<TemplateMonitorItem> readMonitorItems(QSqlQuery &q)
    {
        QList<TemplateMonitorItem> out;
        while (q.next()) {
            TemplateMonitorItem it;
            it.id = q.value(QStringLiteral("id")).toLongLong();
            it.templateId = q.value(QStringLiteral("template_id")).toLongLong();
            it.isEnable = q.value(QStringLiteral("is_enable")).toInt() != 0;
            it.freqHz = q.value(QStringLiteral("freq_hz")).toUInt();
            it.sf = quint8(q.value(QStringLiteral("sf")).toUInt());
            it.bw = quint8(q.value(QStringLiteral("bw")).toUInt());
            it.crMask = quint8(q.value(QStringLiteral("cr")).toUInt());
            it.size = quint16(q.value(QStringLiteral("size")).toUInt());
            it.sizeMax = quint16(q.value(QStringLiteral("size_max")).toUInt());
            it.ldro = quint8(q.value(QStringLiteral("ldro")).toUInt());
            it.iqReverse = q.value(QStringLiteral("iq_reverse")).toInt() != 0;
            it.crcEnable = q.value(QStringLiteral("crc_enable")).toInt() != 0;
            it.header = q.value(QStringLiteral("header")).toInt() != 0;
            it.historyType = qint8(q.value(QStringLiteral("history_type")).toInt());
            it.historyId = q.value(QStringLiteral("history_id")).toLongLong();
            it.createdAt = q.value(QStringLiteral("created_at")).toLongLong();
            out.append(it);
        }
        return out;
    }

    static void readIdentity(QSqlQuery &q, TemplateInfo &out)
    {
        out.id = q.value(QStringLiteral("id")).toLongLong();
        out.type = TemplateType(q.value(QStringLiteral("type")).toInt());
        out.name = q.value(QStringLiteral("name")).toString();
        out.isShortcut = q.value(QStringLiteral("is_shortcut")).toInt() != 0;
        out.syncWord = quint16(q.value(QStringLiteral("sync_word")).toUInt());
        out.createdAt = q.value(QStringLiteral("created_at")).toLongLong();
        out.updatedAt = q.value(QStringLiteral("updated_at")).toLongLong();
    }

    QSqlDatabase m_db;
};

#endif // TEMPLATEMAPPER_H