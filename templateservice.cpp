#include "templateservice.h"

#include "datamanager.h"
#include "templatemapper.h"

// 模板用例服务（配置库 loraSystem.db）：业务编排（事务边界/全量替换）在 Service，SQL 全部在 TemplateMapper。
// 条目保存模式：租借连接 → 事务 → deleteXxx + insertXxx（全量替换）→ commit/rollback → 归还。
// 不跨表查询：本服务只操作 template_* 七张表，不 join、不读数据域。

TemplateService::TemplateService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
{
}

/* 保存身份。新建时在同一事务内补齐该类型必需的初始数据：
 *   Scan    → 默认扫描策略
 *   Primary → 默认重点扫描策略
 *   DMRx    → 默认控守策略
 * 更新已有模板时不动 profile/条目，避免覆盖用户配置。
 * 扫描通道（一行 = 一颗芯片）不再预置：通道必须绑定真实在线的 (device_id, chip)，
 * 预置行的默认值 device_id=0/chip=0 不是有效芯片，启动时会被当成目标设备 0。 */
bool TemplateService::saveIdentity(TemplateInfo &info)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool isNew = (info.id <= 0);
    if (!isNew) {
        const bool ok = mapper.updateRecord(info);
        m_dm->release(db);
        return ok;
    }
    if (!db.transaction()) {
        m_dm->release(db);
        return false;
    }
    bool ok = mapper.insertRecord(info, info.id);
    if (ok) {
        switch (info.type) {
        case TemplateType::Scan: {
            TemplateScanProfile sp;
            sp.templateId = info.id;
            ok = mapper.upsertScanProfile(sp);
            if (ok) {
                TemplateMonitorScanParam mp;
                mp.templateId = info.id;
                ok = mapper.upsertMonitorScanParam(mp);
            }
            break;
        }
        case TemplateType::Primary: {
            TemplateMonitorProfile mp;
            mp.templateId = info.id;
            ok = mapper.upsertMonitorProfile(mp);
            if (ok) {
                TemplateMonitorScanParam sp;
                sp.templateId = info.id;
                ok = mapper.upsertMonitorScanParam(sp);
            }
            break;
        }
        case TemplateType::DMRx: {
            TemplateGuardProfile gp;
            gp.templateId = info.id;
            ok = mapper.upsertGuardProfile(gp);
            break;
        }
        default:
            break;
        }
    }
    ok ? db.commit() : db.rollback();
    if (!ok) {
        info.id = -1;
    }
    m_dm->release(db);
    return ok;
}

bool TemplateService::loadIdentity(qint64 id, TemplateInfo &out)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool ok = mapper.selectRecord(id, out);
    m_dm->release(db);
    return ok;
}

QList<TemplateInfo> TemplateService::listAll()
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return {};
    }
    TemplateMapper mapper(db);
    const QList<TemplateInfo> out = mapper.selectAll(QString());
    m_dm->release(db);
    return out;
}

QList<TemplateInfo> TemplateService::listShortcut()
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return {};
    }
    TemplateMapper mapper(db);
    const QList<TemplateInfo> out =
        mapper.selectAll(QStringLiteral("is_shortcut=1 ORDER BY updated_at DESC"));
    m_dm->release(db);
    return out;
}

bool TemplateService::remove(qint64 id)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    // 未开启外键级联，子表由本服务显式清理（模板域七张表都归本服务）
    if (!db.transaction()) {
        m_dm->release(db);
        return false;
    }
    bool ok = mapper.deleteScanChannels(id);
    if (ok) ok = mapper.deleteMonitorItems(id);
    if (ok) ok = mapper.deleteGuardItems(id);
    if (ok) ok = mapper.deleteScanProfile(id);
    if (ok) ok = mapper.deleteMonitorProfile(id);
    if (ok) ok = mapper.deleteMonitorScanParam(id);
    if (ok) ok = mapper.deleteGuardProfile(id);
    if (ok) ok = mapper.deleteRecord(id);
    ok ? db.commit() : db.rollback();
    m_dm->release(db);
    return ok;
}

// ---- 扫描策略（1:1）----
bool TemplateService::saveScanProfile(const TemplateScanProfile &profile)
{
    if (profile.templateId <= 0) {
        return false;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool ok = mapper.upsertScanProfile(profile);
    m_dm->release(db);
    return ok;
}

TemplateScanProfile TemplateService::loadScanProfile(qint64 templateId)
{
    TemplateScanProfile out;
    out.templateId = templateId;
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;         // 缺连接/缺行时返回默认值，调用方无需判空
    }
    TemplateMapper mapper(db);
    mapper.selectScanProfile(templateId, out);
    m_dm->release(db);
    return out;
}

// ---- 重点扫描策略（1:1）----
bool TemplateService::saveMonitorProfile(const TemplateMonitorProfile &profile)
{
    if (profile.templateId <= 0) {
        return false;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool ok = mapper.upsertMonitorProfile(profile);
    m_dm->release(db);
    return ok;
}

TemplateMonitorProfile TemplateService::loadMonitorProfile(qint64 templateId)
{
    TemplateMonitorProfile out;
    out.templateId = templateId;
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    TemplateMapper mapper(db);
    mapper.selectMonitorProfile(templateId, out);
    m_dm->release(db);
    return out;
}

// ---- 重点扫描遍历矩阵（1:1）----
bool TemplateService::saveMonitorScanParam(const TemplateMonitorScanParam &param)
{
    if (param.templateId <= 0) {
        return false;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool ok = mapper.upsertMonitorScanParam(param);
    m_dm->release(db);
    return ok;
}

TemplateMonitorScanParam TemplateService::loadMonitorScanParam(qint64 templateId)
{
    TemplateMonitorScanParam out;
    out.templateId = templateId;
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    TemplateMapper mapper(db);
    mapper.selectMonitorScanParam(templateId, out);
    m_dm->release(db);
    return out;
}

// ---- 控守策略（1:1）----
bool TemplateService::saveGuardProfile(const TemplateGuardProfile &profile)
{
    if (profile.templateId <= 0) {
        return false;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool ok = mapper.upsertGuardProfile(profile);
    m_dm->release(db);
    return ok;
}

TemplateGuardProfile TemplateService::loadGuardProfile(qint64 templateId)
{
    TemplateGuardProfile out;
    out.templateId = templateId;
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return out;
    }
    TemplateMapper mapper(db);
    mapper.selectGuardProfile(templateId, out);
    m_dm->release(db);
    return out;
}

bool TemplateService::saveScanChannels(qint64 templateId,
                                       const QList<TemplateScanChannel> &items,
                                       bool clearWhenEmpty)
{
    if (items.isEmpty() && !clearWhenEmpty) {
        return true;    // 未传条目且不要求清空 → 视为"不改动"
    }
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    if (!db.transaction()) {
        m_dm->release(db);
        return false;
    }
    // 全量替换：先删旧再批量插入，事务保证原子性
    bool ok = mapper.deleteScanChannels(templateId);
    if (ok && !items.isEmpty()) {
        QList<TemplateScanChannel> withTid = items;
        for (TemplateScanChannel &it : withTid)
            it.templateId = templateId;
        ok = mapper.insertScanChannels(withTid);
    }
    ok ? db.commit() : db.rollback();
    m_dm->release(db);
    return ok;
}

QList<TemplateScanChannel> TemplateService::loadScanChannels(qint64 templateId, bool all)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return {};
    }
    TemplateMapper mapper(db);
    QList<TemplateScanChannel> out;
    mapper.selectScanChannels(templateId, all, out);
    m_dm->release(db);
    return out;
}

bool TemplateService::saveScanChannel(qint64 templateId,
                                      const TemplateScanChannel &channel,
                                      bool coverageAssoc)
{
    if (templateId <= 0) {
        return false;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    if (!db.transaction()) {
        m_dm->release(db);
        return false;
    }

    // 通道表是全量替换（delete + insert），所以事务内先把其余通道读出来。
    // 读失败必须直接回滚：否则会把"读到的空集"当成真实数据，删掉别的芯片行。
    QList<TemplateScanChannel> all;
    if (!mapper.selectScanChannels(templateId, true, all)) {
        db.rollback();
        m_dm->release(db);
        return false;
    }

    TemplateScanChannel row = channel;
    row.templateId = templateId;
    bool replaced = false;
    for (TemplateScanChannel &item : all) {
        if (item.deviceId == row.deviceId && item.chip == row.chip) {
            item = row;         // 同芯片覆盖（is_enable 随 row 带过来，编辑不改启用态）
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        all.append(row);
    }

    bool ok = mapper.deleteScanChannels(templateId);
    if (ok && !all.isEmpty()) {
        ok = mapper.insertScanChannels(all);
    }

    // 关联 SF 是模板级策略：只改这一个开关，其余字段以库内现有值为准
    if (ok) {
        TemplateScanProfile profile;
        if (!mapper.selectScanProfile(templateId, profile)) {
            profile = TemplateScanProfile{};   // 老模板缺 profile 行 → 用默认值建行
        }
        profile.templateId = templateId;
        profile.isCoverageAssoc = coverageAssoc;
        ok = mapper.upsertScanProfile(profile);
    }

    ok ? db.commit() : db.rollback();
    m_dm->release(db);
    return ok;
}

bool TemplateService::saveMonitorItems(qint64 templateId,
                                       const QList<TemplateMonitorItem> &items,
                                       bool clearWhenEmpty)
{
    if (items.isEmpty() && !clearWhenEmpty) {
        return true;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    if (!db.transaction()) {
        m_dm->release(db);
        return false;
    }
    bool ok = mapper.deleteMonitorItems(templateId);
    if (ok && !items.isEmpty()) {
        QList<TemplateMonitorItem> withTid = items;
        for (TemplateMonitorItem &it : withTid)
            it.templateId = templateId;
        ok = mapper.insertMonitorItems(withTid);
    }
    ok ? db.commit() : db.rollback();
    m_dm->release(db);
    return ok;
}

QList<TemplateMonitorItem> TemplateService::loadMonitorItems(qint64 templateId, bool all)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return {};
    }
    TemplateMapper mapper(db);
    const QList<TemplateMonitorItem> out = mapper.selectMonitorItems(templateId, all);
    m_dm->release(db);
    return out;
}

int TemplateService::monitorItemCount(qint64 templateId)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return 0;
    }
    TemplateMapper mapper(db);
    const int count = mapper.countMonitorItems(templateId);
    m_dm->release(db);
    return count;
}

QList<TemplateMonitorItem> TemplateService::monitorItemPage(qint64 templateId,
                                                            int offset, int limit)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return {};
    }
    TemplateMapper mapper(db);
    const QList<TemplateMonitorItem> out = mapper.selectMonitorPage(templateId, offset, limit);
    m_dm->release(db);
    return out;
}

bool TemplateService::setMonitorItemEnabled(qint64 id, bool on)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool ok = mapper.updateMonitorItemEnabled(id, on);
    m_dm->release(db);
    return ok;
}

bool TemplateService::removeMonitorItem(qint64 id)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool ok = mapper.deleteMonitorItem(id);
    m_dm->release(db);
    return ok;
}

bool TemplateService::saveGuardItems(qint64 templateId,
                                     const QList<TemplateGuardItem> &items,
                                     bool clearWhenEmpty)
{
    if (items.isEmpty() && !clearWhenEmpty) {
        return true;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    if (!db.transaction()) {
        m_dm->release(db);
        return false;
    }
    bool ok = mapper.deleteGuardItems(templateId);
    if (ok && !items.isEmpty()) {
        QList<TemplateGuardItem> withTid = items;
        for (TemplateGuardItem &it : withTid)
            it.templateId = templateId;
        ok = mapper.insertGuardItems(withTid);
    }
    ok ? db.commit() : db.rollback();
    m_dm->release(db);
    return ok;
}

QList<TemplateGuardItem> TemplateService::loadGuardItems(qint64 templateId, bool all)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return {};
    }
    TemplateMapper mapper(db);
    const QList<TemplateGuardItem> out = mapper.selectGuardItems(templateId, all);
    m_dm->release(db);
    return out;
}

int TemplateService::guardItemCount(qint64 templateId)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return 0;
    }
    TemplateMapper mapper(db);
    const int count = mapper.countGuardItems(templateId);
    m_dm->release(db);
    return count;
}

QList<TemplateGuardItem> TemplateService::guardItemPage(qint64 templateId, int offset, int limit)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return {};
    }
    TemplateMapper mapper(db);
    const QList<TemplateGuardItem> out = mapper.selectGuardPage(templateId, offset, limit);
    m_dm->release(db);
    return out;
}

bool TemplateService::setGuardItemEnabled(qint64 id, bool on)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool ok = mapper.updateGuardItemEnabled(id, on);
    m_dm->release(db);
    return ok;
}

bool TemplateService::removeGuardItem(qint64 id)
{
    QSqlDatabase db = m_dm->acquire(DbRole::System);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return false;
    }
    TemplateMapper mapper(db);
    const bool ok = mapper.deleteGuardItem(id);
    m_dm->release(db);
    return ok;
}

TaskTemplate TemplateService::toTaskTemplate(const TemplateInfo &info)
{
    TaskTemplate t;
    t.id = info.id;
    t.name = info.name;
    t.type = info.type;
    return t;
}