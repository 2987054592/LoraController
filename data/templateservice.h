#ifndef TEMPLATESERVICE_H
#define TEMPLATESERVICE_H

#include "globalconfig.h"
#include <QObject>
#include <QList>
#include <QSqlDatabase>

#include "tasktemplate.h"
#include "loracommonstruct.h"

class DataManager;

// 模板身份（template_record）。
// 升级策略（自动检测/控守阈值）不在身份表，已上提到各模板的 profile 表（宏观层）。
struct TemplateInfo {
    qint64 id = -1;                 // template_record.id（新建前为 -1）
    TemplateType type = TemplateType::Scan;
    QString name;
    bool isShortcut = false;        // 快速启动：启动页/主界面一键即跑
    quint16 syncWord = GlobalConfig::kDefaultSyncWord;      // 网络同步字（模板级唯一；命中帧不带，开局/升级都取这里）
    qint64 createdAt = 0;           // 创建时间（ms，落库时生成）
    qint64 updatedAt = 0;           // 最后更新时间（ms）
};

// 扫描策略（template_scan_profile，1:1 模板）：只放会话级规则，与具体芯片无关。
struct TemplateScanProfile {
    qint64  templateId = -1;
    bool    isCoverageAssoc = true; // 关联 SF：同任务同频同 BW 的多 SF 命中归并
    quint8  minCadScanChannels = 1; // 最少固定驻守通道数（会话级资源）
    quint16 execTimes = 1;          // 全表遍历轮数
    // 阀门①：扫描 → 重点扫描
    bool    isAutoDetect = false;
    quint32 adTimeMin = 0;          // 时间窗（分钟）
    quint32 adCount = 0;            // 次数阈值
    // 阀门②：扫描升级出的重点扫描（MonitorScan）确认数据 → 控守（间接链路）
    bool    isAutoGuard = false;
    quint32 acTimeMin = 0;
    quint32 acDetectCount = 0;
    quint32 acCount = 0;            // 下发固件执行次数（到达控守后的采集次数）
};

// 扫描参数（template_scan_channel）：一行 = 一颗芯片（UI 的"通道"页签）。
// 只放"扫哪里、怎么扫"，升级策略在 TemplateScanProfile。
//   SF 位图：bit0=SF6 … bit6=SF12（127 = SF6~SF12 全选）
struct TemplateScanChannel {
    qint64  id = -1;
    qint64  templateId = -1;
    quint8  deviceId = 0;           // MCU 上报的真实设备 ID
    quint8  chip = 0;               // 该设备上的芯片号
    bool    isEnable = true;
    quint32 freqStartHz = 433000000;
    quint32 freqStopHz  = 434000000;
    // 4 个 BW 组
    bool    ch500kEnable = true;
    quint32 ch500kStep = 100000;
    quint16 ch500kSfBit = 127;
    bool    ch500kCustom = false;   // 500K 自定义步进开关
    bool    ch250kEnable = false;
    quint32 ch250kStep = 100000;
    quint16 ch250kSfBit = 127;
    bool    ch250kCustom = false;   // 250K 自定义步进开关
    bool    ch125kEnable = false;
    quint32 ch125kStep = 100000;
    quint16 ch125kSfBit = 127;
    bool    ch125kCustom = false;   // 125K 自定义步进开关
    bool    ch625kEnable = false;   // 固件无 62.5K 枚举，当前仅存库
    quint32 ch625kStep = 100000;
    quint16 ch625kSfBit = 127;
    bool    ch625kCustom = false;   // 62.5K 自定义步进开关
};

// 重点扫描策略（template_monitor_profile，1:1 模板）：阀门③ 重点扫描 → 控守。
struct TemplateMonitorProfile {
    qint64  templateId = -1;
    bool    isAutoGuard = false;
    quint32 acTimeMin = 0;
    quint32 acDetectCount = 0;
    quint32 acCount = 0;
};

// 重点扫描遍历矩阵（template_monitor_scan_param，1:1 模板）：
// MonitorScan 任务的遍历配置，扫描页"重点扫描配置"与重点扫描运行时共读同一模板的这一行。
// 位图字段可多选（每位置位独立），运行时按 size×CR×IQ×CRC 展开；sync_heads 唯一值不遍历。
//   cr_mask          bit0=CR1 … bit3=CR4
//   iq_reverse_mask  bit0=不翻转、bit1=翻转
//   crc_enable_mask  bit0=关闭、bit1=开启
//   start_size/stop_size  数据长度区间（<= start 视为单值）
struct TemplateMonitorScanParam {
    qint64  templateId = -1;
    quint8  crMask = 0x0F;          // CR 位图
    quint16 startSize = 1;          // 数据长度起始
    quint16 stopSize = 255;         // 数据长度终止
    quint8  iqReverseMask = 0x03;   // IQ 翻转位图
    quint8  crcEnableMask = 0x02;   // CRC 位图
    QString syncHeads = QStringLiteral("0x34");  // 同步头（唯一值）
};

// 重点扫描条目（template_monitor）：完整 RX 参数，开局与升级都用它组装 MONITOR_REQ。
// cr 为位图：单位=固定参数直接监测；多位=任务内逐个 CR 遍历确认。
struct TemplateMonitorItem {
    qint64  id = -1;
    qint64  templateId = -1;
    bool    isEnable = true;
    quint32 freqHz = 433000000;
    quint8  sf = 8;
    quint8  bw = 4;                 // 4=125K 5=250K 6=500K
    quint8  crMask = 0x0F;          // bit0=CR1 … bit3=CR4
    quint16 size = 255;             // 数据长度：起始值（0=未知，历史导入时命中帧没带长度）
    quint16 sizeMax = 0;            // 数据长度：终止值（<= size 视为单值）
    quint8  ldro = 0;               // 低速率优化（命中帧确认值）
    bool    iqReverse = false;
    bool    crcEnable = false;
    bool    header = false;         // 0=显式 1=隐式
    qint8   historyType = 0;        // 0=扫描导入(未命中) 1=重点导入 2=控守导入 3=扫描命中导入 -1=手工
    qint64  historyId = -1;
    qint64  createdAt = 0;          // 添加时间（ms，落库时生成；0=未落库）
};

// 控守策略（template_guard_profile，1:1 模板）。
struct TemplateGuardProfile {
    qint64  templateId = -1;
    bool    isAutoCollect = false;  // 是否自动采集
    quint32 acTimeMin = 0;
    quint32 acCount = 0;
    quint16 execTimes = 0;          // 0=无限轮次（控守常驻）
};

// 控守条目（template_guard）：完整 RX 参数，开局与升级都用它组装 GUARD_REQ。
// cr 为位图：单位=固定参数直接守；多位=任务内逐个 CR 遍历确认（与重点监测同构）。
struct TemplateGuardItem {
    qint64  id = -1;
    qint64  templateId = -1;
    bool    isEnable = true;
    quint32 freqHz = 433000000;
    quint8  sf = 8;
    quint8  bw = 4;
    quint8  crMask = 0x0F;          // bit0=CR1 … bit3=CR4
    quint16 size = 255;
    quint8  ldro = 0;               // 低速率优化（命中帧确认值）
    bool    iqReverse = false;
    bool    crcEnable = false;
    bool    header = false;
    qint8   historyType = 0;
    qint64  historyId = -1;
};

// 模板用例服务：身份 + 策略(profile) + 条目集的保存与装载（事务边界在此）。
// SQL 全部在 TemplateMapper；条目保存为"全量替换"（事务内 delete + insert）。
// 不跨表查询：本服务只碰 template_* 七张表，不 join、不读数据域。
class TemplateService : public QObject
{
    Q_OBJECT
public:
    explicit TemplateService(DataManager *dm, QObject *parent = nullptr);

    // ---- 身份 ----
    // 新建时自动落默认 profile，且扫描模板额外自动生成一行默认通道
    bool saveIdentity(TemplateInfo &info);
    bool loadIdentity(qint64 id, TemplateInfo &out);
    QList<TemplateInfo> listAll();
    QList<TemplateInfo> listShortcut();     // 快速启动列表：is_shortcut=1
    bool remove(qint64 id);

    // ---- 扫描策略（1:1）----
    bool saveScanProfile(const TemplateScanProfile &profile);
    TemplateScanProfile loadScanProfile(qint64 templateId);

    // ---- 扫描参数（一行 = 一颗芯片）----
    bool saveScanChannels(qint64 templateId, const QList<TemplateScanChannel> &items,
                          bool clearWhenEmpty = true);
    QList<TemplateScanChannel> loadScanChannels(qint64 templateId, bool all);

    // 单颗芯片通道参数 + 关联 SF 开关：一个连接、一个事务内完成
    // "读现有行 → 合并本芯片 → 全量替换写回 → 更新策略 isCoverageAssoc"，
    // 任一步失败整体回滚，避免"通道已写入、策略没写成"的半截状态。
    // 其余策略字段以库内现有值为准（事务内读取），缺行时用默认值建行。
    bool saveScanChannel(qint64 templateId, const TemplateScanChannel &channel,
                         bool coverageAssoc);

    // ---- 重点扫描策略（1:1）----
    bool saveMonitorProfile(const TemplateMonitorProfile &profile);
    TemplateMonitorProfile loadMonitorProfile(qint64 templateId);

    // ---- 重点扫描遍历矩阵（1:1，扫描页配置/运行时共读）----
    bool saveMonitorScanParam(const TemplateMonitorScanParam &param);
    TemplateMonitorScanParam loadMonitorScanParam(qint64 templateId);

    // ---- 重点扫描条目 ----
    bool saveMonitorItems(qint64 templateId, const QList<TemplateMonitorItem> &items,
                          bool clearWhenEmpty = true);
    QList<TemplateMonitorItem> loadMonitorItems(qint64 templateId, bool all);
    // "已添加"页的分页查询（分页在 SQL 里做：COUNT 算页数，LIMIT/OFFSET 取一页）
    int monitorItemCount(qint64 templateId);
    QList<TemplateMonitorItem> monitorItemPage(qint64 templateId, int offset, int limit);
    // 单行变更：勾选启用态 / 删除一条
    bool setMonitorItemEnabled(qint64 id, bool on);
    bool removeMonitorItem(qint64 id);

    // ---- 控守策略（1:1）----
    bool saveGuardProfile(const TemplateGuardProfile &profile);
    TemplateGuardProfile loadGuardProfile(qint64 templateId);

    // ---- 控守条目 ----
    bool saveGuardItems(qint64 templateId, const QList<TemplateGuardItem> &items,
                        bool clearWhenEmpty = true);
    QList<TemplateGuardItem> loadGuardItems(qint64 templateId, bool all);
    // "已添加"页的分页查询 + 单行启停/删除
    int guardItemCount(qint64 templateId);
    QList<TemplateGuardItem> guardItemPage(qint64 templateId, int offset, int limit);
    bool setGuardItemEnabled(qint64 id, bool on);
    bool removeGuardItem(qint64 id);

    // 供 UI 创建"会话身份模板"用（id=DB id，name/type 对齐）。
    static TaskTemplate toTaskTemplate(const TemplateInfo &info);

private:
    DataManager *m_dm = nullptr;    // 使用，不拥有
};

#endif // TEMPLATESERVICE_H