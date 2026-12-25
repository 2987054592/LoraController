#include "globalconfig.h"
#include "datamanager.h"

#include <QCoreApplication>
#include <QRandomGenerator>
#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <atomic>

namespace {

// 线程子池唯一前缀发号器（连接名全局注册表要求跨线程唯一）。
std::atomic<quint64> g_poolSeq{0};

// 老库补列：CREATE TABLE IF NOT EXISTS 不会给已存在的表加列，
// 这里按 PRAGMA table_info 检查，缺列才 ALTER，已有表结构原样不动。
bool ensureColumn(QSqlQuery &q, const QString &table, const QString &column,
                  const QString &definition)
{
    if (!q.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table))) {
        return false;
    }
    bool exists = false;
    while (q.next()) {
        if (q.value(1).toString().compare(column, Qt::CaseInsensitive) == 0) {
            exists = true;
            break;
        }
    }
    if (exists) {
        return true;
    }
    return q.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3")
                      .arg(table, column, definition));
}

} // namespace

DataManager::DataManager(QObject *parent)
    : QObject(parent)
{
}

DataManager::Pool &DataManager::threadPool()
{
    // 调用方须已持有 m_mutex：池容器只在本函数与 acquire/release 里改，
    // 边改边取引用必须整段持锁，否则并发扩容会失效既有引用。
    const std::thread::id tid = std::this_thread::get_id();
    auto it = m_pools.find(tid);
    if (it == m_pools.end()) {
        Pool p;
        p.tag = QStringLiteral("t%1_").arg(g_poolSeq.fetch_add(1));
        it = m_pools.emplace(tid, std::move(p)).first;
    }
    return it->second;
}

bool DataManager::initialize(int poolSizePerDb)
{

    const QString dir = QCoreApplication::applicationDirPath() + GlobalConfig::dbDirName();
    QDir().mkpath(dir);
    m_sysPath  = dir + QLatin1Char('/') + GlobalConfig::sysDbFileName();
    m_dataPath = dir + QLatin1Char('/') + GlobalConfig::dataDbFileName();

    // 整个预建过程持锁：openConnection 内部会登记进当前线程子池（要求持锁）
    for (int i = 0; i < poolSizePerDb; ++i) {
        QMutexLocker locker(&m_mutex);
        if (!openConnection(QStringLiteral("sys_%1").arg(i), DbRole::System))
            return false;
        if (!openConnection(QStringLiteral("data_%1").arg(i), DbRole::Data))
            return false;
    }
    m_ready = true;
    return true;
}

bool DataManager::openConnection(const QString &baseName, DbRole role)
{
    // 连接名 = 当前线程子池唯一前缀 + 角色基名：全局注册表要求跨线程不重名，
    // 且"sys/data"角色始终可经名字无歧义区分（release 分类判断依赖 _sys_/_data_ 子串）。
    Pool &pool = threadPool();          // 调用方须已持有 m_mutex
    const QString name = pool.tag + baseName;

    QSqlDatabase db = QSqlDatabase::contains(name)
                          ? QSqlDatabase::database(name)
                          : QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    db.setDatabaseName(role == DbRole::System ? m_sysPath : m_dataPath);
    if (!db.open()) {
        return false;
    }
    // 多连接同库：给每个连接一个忙等窗口，避免并发写直接抛 database is locked
    {
        QSqlQuery pragma(db);
        pragma.exec(QStringLiteral("PRAGMA busy_timeout=%1").arg(GlobalConfig::kDbBusyTimeoutMs));
    }
    // 数据域库走 WAL（写者改 -wal 追加、读者照常读主文件），配套条写盘省 fsync：
    // T2 落库单写者（§24）写数据域库时，主线程 UI 查询不再被整库写锁拖住。
    // journal_mode 持久化在库文件头，每条连接执行仅为幂等确认；System 库低频写不改。
    if (role == DbRole::Data) {
        QSqlQuery wal(db);
        wal.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
        wal.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    }
    const bool ok = (role == DbRole::System) ? createSystemTables(db)
                                             : createDataTables(db);
    if (!ok) {
        return false;
    }
    // 连接只登记到当前线程子池：本连接由本线程创建，只能被本线程复用。
    (role == DbRole::System ? pool.sys : pool.data).append(name);
    return true;
}

QSqlDatabase DataManager::acquire(DbRole role)
{
    QMutexLocker locker(&m_mutex);
    Pool &pool = threadPool();
    QVector<QString> &idle = (role == DbRole::System) ? pool.sys : pool.data;
    if (idle.isEmpty()) {
        // 本线程首次取用（或池被借空）：在当前线程新建连接。
        // 基名带随机后缀，创新前缀下保证连接名在全局注册表中唯一。
        const QString roleTag = (role == DbRole::System) ? QStringLiteral("_sys_extra")
                                                         : QStringLiteral("_data_extra");
        const QString base = QStringLiteral("%1_%2").arg(roleTag)
                                 .arg(QRandomGenerator::global()->generate());
        if (!openConnection(base, role)) {
            // 新建失败（磁盘满/DB 损坏等）：返回无效连接，上层走 isValid 判断路径。
            return QSqlDatabase();
        }
    }
    return QSqlDatabase::database(idle.takeLast());
}

void DataManager::release(const QSqlDatabase &db)
{
    // 无效连接没有连接名，不能入池——否则池里会出现空名，后续 acquire 取到后全部失效。
    if (!db.isValid() || db.connectionName().isEmpty()) {
        return;
    }
    QMutexLocker locker(&m_mutex);
    // 归还到当前线程子池：连接本来就是本线程创建/使用的，跨线程归还会破坏"连接=线程私有"约束。
    Pool &pool = threadPool();
    if (db.connectionName().contains(QStringLiteral("_sys_"))) {
        pool.sys.append(db.connectionName());
    } else {
        pool.data.append(db.connectionName());
    }
}

// ================= 配置库（loraSystem.db，4 表） =================

bool DataManager::createSystemTables(const QSqlDatabase &db)
{
    QSqlQuery q(db);
    const QStringList ddl = {
// ================= 模板域 =================
// ---- template_record：模板身份 ----
// 一行 = 用户创建的一个模板；任务必须通过模板启动（创建模板 → 存库 → 选模板启动）。
// 升级策略不在本表，已上提到各类型的 profile 表（宏观层）。
//   id            模板自增主键；各条目表的 template_id 引用它
//   type          模板类型，值与 TemplateType 枚举一致：0=Scan 1=Primary 2=DMRx
//   name          模板名：列表/启动页展示
//   is_shortcut   快速启动标记：1=启动页/主界面一键即跑
//   sync_word     网络同步字（模板级唯一；命中帧不带同步字，开局与升级都从这里取）
//   created_at / updated_at  创建/最后更新时间戳（ms）
QStringLiteral("CREATE TABLE IF NOT EXISTS template_record ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "type INTEGER NOT NULL DEFAULT 0,"
               "name TEXT NOT NULL DEFAULT '',"
               "is_shortcut INTEGER NOT NULL DEFAULT 0,"
               "sync_word INTEGER NOT NULL DEFAULT 0x3444,"
               "created_at INTEGER NOT NULL DEFAULT 0,"
               "updated_at INTEGER NOT NULL DEFAULT 0)"),

// ---- template_scan_profile：扫描策略（1:1 模板）----
// 只放"整次扫描会话"的规则，与具体芯片参数无关：
//   is_coverage_assoc       关联 SF：同任务内同频点同 BW 的多 SF 命中归并成一条记录
//   min_cad_scan_channels   最少固定驻守 CAD 通道数（会话级资源）
//   exec_times              全表遍历轮数（默认 1）
//   is_auto_detect / ad_time / ad_count        阀门①：ad_time 分钟内累计命中 ≥ ad_count 次 → 升级重点扫描
//   is_auto_guard / ac_time / ac_detect_count / ac_count
//                                              阀门②：扫描升级出的重点扫描（MonitorScan）确认数据，
//                                              ac_time 分钟内按测点计数 ≥ ac_detect_count 次 → 起控守；
//                                              走“扫描→重点扫描→控守”间接链路；ac_count = 下发固件执行次数
QStringLiteral("CREATE TABLE IF NOT EXISTS template_scan_profile ("
               "template_id INTEGER PRIMARY KEY,"
               "is_coverage_assoc INTEGER NOT NULL DEFAULT 1,"
               "min_cad_scan_channels INTEGER NOT NULL DEFAULT 1,"
               "exec_times INTEGER NOT NULL DEFAULT 1,"
               "is_auto_detect INTEGER NOT NULL DEFAULT 0,"
               "ad_time INTEGER NOT NULL DEFAULT 0,"
               "ad_count INTEGER NOT NULL DEFAULT 0,"
               "is_auto_guard INTEGER NOT NULL DEFAULT 0,"
               "ac_time INTEGER NOT NULL DEFAULT 0,"
               "ac_detect_count INTEGER NOT NULL DEFAULT 0,"
               "ac_count INTEGER NOT NULL DEFAULT 0)"),

// ---- template_scan_channel：扫描参数（一行 = 一颗芯片）----
// 只放该芯片"扫哪里、怎么扫"，不含任何升级策略（策略在 template_scan_profile）。
//   id / template_id        自增主键 / 所属模板
//   device_id / chip        MCU 真实设备 ID / 该设备上的芯片号（候选来源）
//   is_enable               条目级启用开关：启动时只取 is_enable=1
//   freq_start / freq_stop  扫描频段起止（Hz）
//   ch_500k_enable / _step / _sf_bit
//   ch_250k_... / ch_125k_... / ch_625k_...
//                           4 个 BW 组各自：是否开启 / 扫频步进(Hz) / SF 位图
//                           SF 位图定义：bit0=SF6 … bit6=SF12（127=SF6~SF12 全选）
//                           注：固件 lora_bw_t 只有 125/250/500K，62.5K 组当前仅存库不消费
//   UNIQUE(template_id, device_id, chip)  同一模板同一芯片只允许一行
QStringLiteral("CREATE TABLE IF NOT EXISTS template_scan_channel ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "template_id INTEGER NOT NULL,"
               "device_id INTEGER NOT NULL DEFAULT 0,"
               "chip INTEGER NOT NULL DEFAULT 0,"
               "is_enable INTEGER NOT NULL DEFAULT 1,"
               "freq_start INTEGER NOT NULL DEFAULT 433000000,"
               "freq_stop INTEGER NOT NULL DEFAULT 434000000,"
               "ch_500k_enable INTEGER NOT NULL DEFAULT 1,"
               "ch_500k_step INTEGER NOT NULL DEFAULT 100000,"
               "ch_500k_sf_bit INTEGER NOT NULL DEFAULT 127,"
               "ch_500k_custom INTEGER NOT NULL DEFAULT 0,"
               "ch_250k_enable INTEGER NOT NULL DEFAULT 0,"
               "ch_250k_step INTEGER NOT NULL DEFAULT 100000,"
               "ch_250k_sf_bit INTEGER NOT NULL DEFAULT 127,"
               "ch_250k_custom INTEGER NOT NULL DEFAULT 0,"
               "ch_125k_enable INTEGER NOT NULL DEFAULT 0,"
               "ch_125k_step INTEGER NOT NULL DEFAULT 100000,"
               "ch_125k_sf_bit INTEGER NOT NULL DEFAULT 127,"
               "ch_125k_custom INTEGER NOT NULL DEFAULT 0,"
               "ch_625k_enable INTEGER NOT NULL DEFAULT 0,"
               "ch_625k_step INTEGER NOT NULL DEFAULT 100000,"
               "ch_625k_sf_bit INTEGER NOT NULL DEFAULT 127,"
               "ch_625k_custom INTEGER NOT NULL DEFAULT 0,"
               "UNIQUE(template_id, device_id, chip))"),

// ---- template_monitor_profile：重点扫描策略（1:1 模板，宏观层）----
//   is_auto_guard / ac_time / ac_detect_count / ac_count
//                           阀门③：ac_time 分钟内累计确认 ≥ ac_detect_count 次 → 升级控守
QStringLiteral("CREATE TABLE IF NOT EXISTS template_monitor_profile ("
               "template_id INTEGER PRIMARY KEY,"
               "is_auto_guard INTEGER NOT NULL DEFAULT 0,"
               "ac_time INTEGER NOT NULL DEFAULT 0,"
               "ac_detect_count INTEGER NOT NULL DEFAULT 0,"
               "ac_count INTEGER NOT NULL DEFAULT 0)"),

// ---- template_monitor：重点扫描条目（N 行/模板）----
// 一行 = 一个待确认/待监测的信号参数（完整 RX 参数，开局与升级都用它组装 MONITOR_REQ）。
//   id / template_id        自增主键 / 所属模板
//   is_enable               条目级启用开关
//   freq_hz / sf / bw       频点（Hz）/ 扩频因子 / 带宽（4=125K 5=250K 6=500K）
//   cr                      编码率位图：bit0=CR1 … bit3=CR4（15=4 个 CR 全试；
//                           单位=固定参数直接监测，多位=任务内逐个 CR 遍历确认）
//   size                    数据长度起始值（1..255；0=未知，历史导入时命中帧没带长度；
//                           隐式头模式下即 pkt_len）
//   size_max                数据长度终止值（<= size 视为单值；0/0 = 未知）
//   iq_reverse              IQ 翻转
//   crc_enable              CRC 开关
//   header                  头类型：0=显式 1=隐式
//   history_type            来源：0=扫描导入 1=重点导入 2=控守导入 -1=手工录入
//   history_id              来源记录 id（去重/回溯；-1=无来源）
//   created_at              添加时间戳（ms，"已添加"页展示）
//   注：升级阀门不在本表，统一在 template_monitor_profile
QStringLiteral("CREATE TABLE IF NOT EXISTS template_monitor ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "template_id INTEGER NOT NULL,"
               "is_enable INTEGER NOT NULL DEFAULT 1,"
               "freq_hz INTEGER NOT NULL DEFAULT 433000000,"
               "sf INTEGER NOT NULL DEFAULT 8,"
               "bw INTEGER NOT NULL DEFAULT 4,"
               "cr INTEGER NOT NULL DEFAULT 15,"
               "size INTEGER NOT NULL DEFAULT 255,"
               "size_max INTEGER NOT NULL DEFAULT 0,"
               "ldro INTEGER NOT NULL DEFAULT 0,"
               "iq_reverse INTEGER NOT NULL DEFAULT 0,"
               "crc_enable INTEGER NOT NULL DEFAULT 0,"
               "header INTEGER NOT NULL DEFAULT 0,"
               "history_type INTEGER NOT NULL DEFAULT 0,"
               "history_id INTEGER NOT NULL DEFAULT -1,"
               "created_at INTEGER NOT NULL DEFAULT 0)"),

// ---- template_monitor_scan_param：重点扫描遍历矩阵（1:1 模板）----
// 扫描页"重点扫描配置"与重点扫描运行时共读这一行：同一时间只运行一个模板，
// MonitorScan 派生自当前模板，用的就是本模板的 pollParam。
//   cr_mask            CR 位图：bit0=CR1 … bit3=CR4（15=4 个全试）
//   start_size / stop_size  数据长度区间（<= start 视为单值）
//   iq_reverse_mask    IQ 翻转位图：bit0=不翻转、bit1=翻转（3=两种都试）
//   crc_enable_mask    CRC 位图：bit0=关闭、bit1=开启（2=只试开启）
//   sync_heads         同步头（唯一值，不参与遍历）
QStringLiteral("CREATE TABLE IF NOT EXISTS template_monitor_scan_param ("
               "template_id INTEGER PRIMARY KEY,"
               "cr_mask INTEGER NOT NULL DEFAULT 15,"
               "start_size INTEGER NOT NULL DEFAULT 1,"
               "stop_size INTEGER NOT NULL DEFAULT 255,"
               "iq_reverse_mask INTEGER NOT NULL DEFAULT 3,"
               "crc_enable_mask INTEGER NOT NULL DEFAULT 2,"
               "sync_heads TEXT NOT NULL DEFAULT '0x34')"),

// ---- template_guard_profile：控守策略（1:1 模板，宏观层）----
//   is_auto_collect         是否自动采集（收包后落库）
//   ac_time / ac_count      自动采集的时间窗（分钟）与采集次数阈值
//   exec_times              收包轮数（0=无限轮次）
QStringLiteral("CREATE TABLE IF NOT EXISTS template_guard_profile ("
               "template_id INTEGER PRIMARY KEY,"
               "is_auto_collect INTEGER NOT NULL DEFAULT 0,"
               "ac_time INTEGER NOT NULL DEFAULT 0,"
               "ac_count INTEGER NOT NULL DEFAULT 0,"
               "exec_times INTEGER NOT NULL DEFAULT 0)"),

// ---- template_guard：控守条目（N 行/模板）----
// 一行 = 一个控守目标（完整固定参数，不遍历）；也是"确认升级→控守（重点扫描/重点监测确认数据达标后派生）"时的基底参数。
//   id / template_id        自增主键 / 所属模板
//   is_enable               条目级启用开关
//   freq_hz / sf / bw       固定 RX 参数
//   cr                      编码率单值 1..4（控守是定点接收，不遍历）
//   size / iq_reverse / crc_enable / header   同上
//   history_type / history_id                             来源标记（同重点扫描）
//   注：自动采集策略不在本表，统一在 template_guard_profile
QStringLiteral("CREATE TABLE IF NOT EXISTS template_guard ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "template_id INTEGER NOT NULL,"
               "is_enable INTEGER NOT NULL DEFAULT 1,"
               "freq_hz INTEGER NOT NULL DEFAULT 433000000,"
               "sf INTEGER NOT NULL DEFAULT 8,"
               "bw INTEGER NOT NULL DEFAULT 4,"
               "cr INTEGER NOT NULL DEFAULT 1,"
               "size INTEGER NOT NULL DEFAULT 255,"
               "ldro INTEGER NOT NULL DEFAULT 0,"
               "iq_reverse INTEGER NOT NULL DEFAULT 0,"
               "crc_enable INTEGER NOT NULL DEFAULT 0,"
               "header INTEGER NOT NULL DEFAULT 0,"
               "history_type INTEGER NOT NULL DEFAULT 0,"
               "history_id INTEGER NOT NULL DEFAULT -1)"),
    };

    for (const QString &sql : ddl) {
        if (!q.exec(sql)) {
            return false;
        }
    }
    // 配置库的老表升级（新建库已带上这些列，这里是给已有 loraSystem.db 补列）
    if (!ensureColumn(q, QStringLiteral("template_monitor"), QStringLiteral("size_max"),
                      QStringLiteral("INTEGER NOT NULL DEFAULT 0"))) {
        return false;
    }
    if (!ensureColumn(q, QStringLiteral("template_monitor"), QStringLiteral("ldro"),
                      QStringLiteral("INTEGER NOT NULL DEFAULT 0"))) {
        return false;
    }
    if (!ensureColumn(q, QStringLiteral("template_guard"), QStringLiteral("ldro"),
                      QStringLiteral("INTEGER NOT NULL DEFAULT 0"))) {
        return false;
    }
    // 老库补列：template_scan_channel.ch_*_custom（自定义步进开关）
    for (const QString &c : { QStringLiteral("ch_500k_custom"),
                              QStringLiteral("ch_250k_custom"),
                              QStringLiteral("ch_125k_custom"),
                              QStringLiteral("ch_625k_custom") }) {
        if (!ensureColumn(q, QStringLiteral("template_scan_channel"), c,
                          QStringLiteral("INTEGER NOT NULL DEFAULT 0"))) {
            return false;
        }
    }
    return true;
}

// ================= 数据库（loraData.db，1 会话表 + 3 主表 + 3 明细表 + 1 发射表） =================

bool DataManager::createDataTables(const QSqlDatabase &db)
{
    QSqlQuery q(db);
    const QStringList ddl = {
// ================= 会话域 =================
// ---- task_record：会话/任务记录（每次 startTemplate 开会话写一行）----
// 数据域各表通过 task_id 引用它；template_id 在数据表里冗余一份，便于按模板直接过滤（不做跨表查询）。
//   id               会话记录自增主键
//   template_id      本次会话由哪个模板启动（手动/升级会话为 -1）
//   template_name    模板名快照（模板删除后历史仍可读）
//   template_type    模板类型快照（0=Scan 1=Primary 2=DMRx）
//   started_at       会话开始时间戳（ms）
//   finished_at      会话结束时间戳（0=进行中）
//   status           会话状态（沿用 TaskState 的 int 值）
//   summary          会话汇总文本（命中数/结果摘要）
QStringLiteral("CREATE TABLE IF NOT EXISTS task_record ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "template_id INTEGER NOT NULL DEFAULT -1,"
               "template_name TEXT NOT NULL DEFAULT '',"
               "template_type INTEGER NOT NULL DEFAULT 0,"
               "started_at INTEGER NOT NULL DEFAULT 0,"
               "finished_at INTEGER NOT NULL DEFAULT 0,"
               "status INTEGER NOT NULL DEFAULT 0,"
               "summary TEXT NOT NULL DEFAULT '')"),

// ================= 数据域 =================
// 命中存储拆成"主表 + 明细表"两层（扫描/重点监测/控守三个模式各一对同构表）：
//   主表   scan_data / primary_monitor_data / guard_data
//   明细表 scan_record / primary_monitor_record / guard_record
// 归属模型（2026-12-18 拍板）：主表与明细表都只挂 task_id，不冗余 template_id——
//   模板/时间范围的归属解析统一走 task_record（会话注册表），命中表是纯数据。
//
// 主表：一行 = 同一任务内同频点同带宽同 SF 的"信号"（关联键 (task_id, freq_hz, bw, sf)）。
//   sf                 单值 SF（不再用位图）
//   cr/ldro/crc/header/iq/size/rssi/snr/tag/frame_cnt
//                      最近一次 kind=1（RX 确认）上报的快照；kind=2 不覆盖这些字段
//   first/last_capture_time  首次/最后捕获时间（任何 kind 都刷新 last）
//   不存 hit_count（捕获次数由明细表 kind=2 行数统计得出）、不存 confirmed（由明细是否含 kind=1 派生）、
//   不存 level（与 rssi 重复）、不存 payload / device_id / chip（只在明细表）
//   主表列：id, task_id, freq_hz, bw, sf, cr, ldro, crc, header, iq, size, rssi, snr, tag,
//           frame_cnt, first_capture_time, last_capture_time
QStringLiteral("CREATE TABLE IF NOT EXISTS scan_data ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "task_id INTEGER NOT NULL DEFAULT -1,"
               "freq_hz INTEGER NOT NULL DEFAULT 0,"
               "bw INTEGER NOT NULL DEFAULT 0,"
               "sf INTEGER NOT NULL DEFAULT 0,"
               "cr INTEGER NOT NULL DEFAULT 0,"
               "ldro INTEGER NOT NULL DEFAULT 0,"
               "crc INTEGER NOT NULL DEFAULT 0,"
               "header INTEGER NOT NULL DEFAULT 0,"
               "iq INTEGER NOT NULL DEFAULT 0,"
               "size INTEGER NOT NULL DEFAULT 0,"
               "rssi INTEGER NOT NULL DEFAULT 0,"
               "snr INTEGER NOT NULL DEFAULT 0,"
               "tag INTEGER NOT NULL DEFAULT 0,"
               "frame_cnt INTEGER NOT NULL DEFAULT 0,"
               "first_capture_time INTEGER NOT NULL DEFAULT 0,"
               "last_capture_time INTEGER NOT NULL DEFAULT 0)"),

// ---- primary_monitor_data：重点扫描/重点监测主表（结构与 scan_data 相同）----
QStringLiteral("CREATE TABLE IF NOT EXISTS primary_monitor_data ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "task_id INTEGER NOT NULL DEFAULT -1,"
               "freq_hz INTEGER NOT NULL DEFAULT 0,"
               "bw INTEGER NOT NULL DEFAULT 0,"
               "sf INTEGER NOT NULL DEFAULT 0,"
               "cr INTEGER NOT NULL DEFAULT 0,"
               "ldro INTEGER NOT NULL DEFAULT 0,"
               "crc INTEGER NOT NULL DEFAULT 0,"
               "header INTEGER NOT NULL DEFAULT 0,"
               "iq INTEGER NOT NULL DEFAULT 0,"
               "size INTEGER NOT NULL DEFAULT 0,"
               "rssi INTEGER NOT NULL DEFAULT 0,"
               "snr INTEGER NOT NULL DEFAULT 0,"
               "tag INTEGER NOT NULL DEFAULT 0,"
               "frame_cnt INTEGER NOT NULL DEFAULT 0,"
               "first_capture_time INTEGER NOT NULL DEFAULT 0,"
               "last_capture_time INTEGER NOT NULL DEFAULT 0)"),

// ---- guard_data：控守主表（结构与 scan_data 相同）----
QStringLiteral("CREATE TABLE IF NOT EXISTS guard_data ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "task_id INTEGER NOT NULL DEFAULT -1,"
               "freq_hz INTEGER NOT NULL DEFAULT 0,"
               "bw INTEGER NOT NULL DEFAULT 0,"
               "sf INTEGER NOT NULL DEFAULT 0,"
               "cr INTEGER NOT NULL DEFAULT 0,"
               "ldro INTEGER NOT NULL DEFAULT 0,"
               "crc INTEGER NOT NULL DEFAULT 0,"
               "header INTEGER NOT NULL DEFAULT 0,"
               "iq INTEGER NOT NULL DEFAULT 0,"
               "size INTEGER NOT NULL DEFAULT 0,"
               "rssi INTEGER NOT NULL DEFAULT 0,"
               "snr INTEGER NOT NULL DEFAULT 0,"
               "tag INTEGER NOT NULL DEFAULT 0,"
               "frame_cnt INTEGER NOT NULL DEFAULT 0,"
               "first_capture_time INTEGER NOT NULL DEFAULT 0,"
               "last_capture_time INTEGER NOT NULL DEFAULT 0)"),

// 明细表：一行 = 一次命中上报（每次上报都 INSERT，不合并，kind=1 / kind=2 都落库）。
//   id                 自增主键
//   main_id            所属主表行 id（同表主键：scan_record → scan_data.id，以此类推）
//   task_id            所属会话（与主表一致，便于按任务直接过滤/统计）
//   device_id / chip   命中来源设备与芯片（DeviceId = MCU 真实 ID）
//   freq_hz / bw / sf  本次命中的频点 / 带宽 / 单值 SF
//   kind               1=RX 确认（参数实测、带有效负载）2=CAD 疑似（无帧、负载为空）
//   cr/ldro/crc/header/iq/size/rssi/snr/tag/frame_cnt  本次命中自带的原始值
//   payload            原始负载（命中帧 data[] 的前 data_len 字节；仅 CAD 疑似时为空）
//   captured_at        本次捕获时间戳（ms，上位机时钟）
//   明细列：id, main_id, task_id, device_id, chip, freq_hz, bw, sf, kind, cr, ldro, crc,
//           header, iq, size, rssi, snr, tag, frame_cnt, payload, captured_at
QStringLiteral("CREATE TABLE IF NOT EXISTS scan_record ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "main_id INTEGER NOT NULL DEFAULT -1,"
               "task_id INTEGER NOT NULL DEFAULT -1,"
               "device_id INTEGER NOT NULL DEFAULT 0,"
               "chip INTEGER NOT NULL DEFAULT 0,"
               "freq_hz INTEGER NOT NULL DEFAULT 0,"
               "bw INTEGER NOT NULL DEFAULT 0,"
               "sf INTEGER NOT NULL DEFAULT 0,"
               "kind INTEGER NOT NULL DEFAULT 0,"
               "cr INTEGER NOT NULL DEFAULT 0,"
               "ldro INTEGER NOT NULL DEFAULT 0,"
               "crc INTEGER NOT NULL DEFAULT 0,"
               "header INTEGER NOT NULL DEFAULT 0,"
               "iq INTEGER NOT NULL DEFAULT 0,"
               "size INTEGER NOT NULL DEFAULT 0,"
               "rssi INTEGER NOT NULL DEFAULT 0,"
               "snr INTEGER NOT NULL DEFAULT 0,"
               "tag INTEGER NOT NULL DEFAULT 0,"
               "frame_cnt INTEGER NOT NULL DEFAULT 0,"
               "payload BLOB NOT NULL DEFAULT x'',"
               "captured_at INTEGER NOT NULL DEFAULT 0)"),

// ---- primary_monitor_record：重点扫描/重点监测明细（结构与 scan_record 相同）----
QStringLiteral("CREATE TABLE IF NOT EXISTS primary_monitor_record ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "main_id INTEGER NOT NULL DEFAULT -1,"
               "task_id INTEGER NOT NULL DEFAULT -1,"
               "device_id INTEGER NOT NULL DEFAULT 0,"
               "chip INTEGER NOT NULL DEFAULT 0,"
               "freq_hz INTEGER NOT NULL DEFAULT 0,"
               "bw INTEGER NOT NULL DEFAULT 0,"
               "sf INTEGER NOT NULL DEFAULT 0,"
               "kind INTEGER NOT NULL DEFAULT 0,"
               "cr INTEGER NOT NULL DEFAULT 0,"
               "ldro INTEGER NOT NULL DEFAULT 0,"
               "crc INTEGER NOT NULL DEFAULT 0,"
               "header INTEGER NOT NULL DEFAULT 0,"
               "iq INTEGER NOT NULL DEFAULT 0,"
               "size INTEGER NOT NULL DEFAULT 0,"
               "rssi INTEGER NOT NULL DEFAULT 0,"
               "snr INTEGER NOT NULL DEFAULT 0,"
               "tag INTEGER NOT NULL DEFAULT 0,"
               "frame_cnt INTEGER NOT NULL DEFAULT 0,"
               "payload BLOB NOT NULL DEFAULT x'',"
               "captured_at INTEGER NOT NULL DEFAULT 0)"),

// ---- guard_record：控守明细（结构与 scan_record 相同）----
QStringLiteral("CREATE TABLE IF NOT EXISTS guard_record ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "main_id INTEGER NOT NULL DEFAULT -1,"
               "task_id INTEGER NOT NULL DEFAULT -1,"
               "device_id INTEGER NOT NULL DEFAULT 0,"
               "chip INTEGER NOT NULL DEFAULT 0,"
               "freq_hz INTEGER NOT NULL DEFAULT 0,"
               "bw INTEGER NOT NULL DEFAULT 0,"
               "sf INTEGER NOT NULL DEFAULT 0,"
               "kind INTEGER NOT NULL DEFAULT 0,"
               "cr INTEGER NOT NULL DEFAULT 0,"
               "ldro INTEGER NOT NULL DEFAULT 0,"
               "crc INTEGER NOT NULL DEFAULT 0,"
               "header INTEGER NOT NULL DEFAULT 0,"
               "iq INTEGER NOT NULL DEFAULT 0,"
               "size INTEGER NOT NULL DEFAULT 0,"
               "rssi INTEGER NOT NULL DEFAULT 0,"
               "snr INTEGER NOT NULL DEFAULT 0,"
               "tag INTEGER NOT NULL DEFAULT 0,"
               "frame_cnt INTEGER NOT NULL DEFAULT 0,"
               "payload BLOB NOT NULL DEFAULT x'',"
               "captured_at INTEGER NOT NULL DEFAULT 0)"),

// ---- tx_record：发射记录（TxTask 每次启动写一行）----
//   id / task_id / template_id    自增主键 / 所属会话 / 所属模板（冗余，免跨表）
//   device_id / chip              发射目标设备与芯片
//   freq_hz / sf / bw             发射频点与调制参数
//   tx_dbm                        发射功率（dBm，负值，默认 -6）
//   interval_ms                   发射间隔（ms）
//   payload                       发射载荷（HEX 串）
//   sent_at                       发出时间戳（ms）
QStringLiteral("CREATE TABLE IF NOT EXISTS tx_record ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "task_id INTEGER NOT NULL DEFAULT -1,"
               "template_id INTEGER NOT NULL DEFAULT -1,"
               "device_id INTEGER NOT NULL DEFAULT 0,"
               "chip INTEGER NOT NULL DEFAULT 0,"
               "freq_hz INTEGER NOT NULL DEFAULT 0,"
               "sf INTEGER NOT NULL DEFAULT 0,"
               "bw INTEGER NOT NULL DEFAULT 0,"
               "tx_dbm INTEGER NOT NULL DEFAULT -6,"
               "interval_ms INTEGER NOT NULL DEFAULT 200,"
               "payload TEXT NOT NULL DEFAULT '',"
               "sent_at INTEGER NOT NULL DEFAULT 0)"),
    };

    for (const QString &sql : ddl) {
        if (!q.exec(sql)) {
            return false;
        }
    }
    return true;
}