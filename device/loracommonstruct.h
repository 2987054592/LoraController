#ifndef LORACOMMONSTRUCT_H
#define LORACOMMONSTRUCT_H
#include "globalconfig.h"
#include <qglobal.h>
#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QVector>
#include <variant>

#include "lorapayload.h"

using ConnectionId = quint64;   // TCP 连接句柄
using DeviceId     = quint8;    // MCU 上报的真实 ID，0 表示未绑定

// 一颗芯片的完整身份：设备 + 该设备上的芯片号。
// 任务的候选集用 ChipRef，使一台任务可跨多台设备挑芯片。
struct ChipRef {
    DeviceId deviceId = 0;
    quint8   chip = 0;
    bool operator==(const ChipRef &o) const {
        return deviceId == o.deviceId && chip == o.chip;
    }
    bool operator!=(const ChipRef &o) const { return !(*this == o); }
};
quint64 chipKey(const ChipRef &ref);

#pragma pack(push, 1)
/* 设备信息上报 payload：与 MCU 端 lora_device_info_t 完全一致, 定长 57B
 * (fw_version 32B + mcu_id 1B + LoraEthHeader 24B) */
struct loraDeviceInfo {
    char    fwVersion[32];   // 固件版本
    uint8_t mcuId;           // MCU 标识
    // ---- LoraEthHeader ----
    uint8_t serverIp[4];
    uint8_t serverPort;
    uint8_t ip[4];
    uint8_t gateway[4];
    uint8_t netMask[4];
    uint8_t mac[6];
    uint8_t crc;
};
static_assert(sizeof(loraDeviceInfo) == 57, "device info must be 57B");
#pragma pack(pop)

/* ============================ 协议对齐(mcuDevelop/LoraStruct.h) ============================ */

/* 数据包类型: 与 MCU 端 ap_lora_packet_type_t 序号完全一致, 不可重排 */
typedef enum {
    AP_PACKET_DEV_INFO_REQ = 0,
    AP_PACKET_DEV_INFO_RSP,
    AP_PACKET_CH_STATUS_REQ,
    AP_PACKET_CH_STATUS_RSP,
    AP_PACKET_CAD_REQ,
    AP_PACKET_MONITOR_REQ,
    AP_PACKET_GUARD_REQ,
    AP_PACKET_STOP_REQ,
    AP_PACKET_CAD_CFG_REQ,
    AP_PACKET_CAD_CFG_RSP,
    AP_PACKET_CAD_RSP,
    AP_PACKET_MONITOR_RSP,
    AP_PACKET_GUARD_RSP,
    AP_PACKET_STOP_RSP,
    AP_PACKET_SET_ETH_REQ,
    AP_PACKET_SET_ETH_RSP,
    AP_PACKET_ETH_INFO_REQ,
    AP_PACKET_ETH_INFO_RSP,
    AP_PACKET_OTA_HEADER_REQ,
    AP_PACKET_OTA_HEADER_RSP,
    AP_PACKET_OTA_PACKET_REQ,
    AP_PACKET_OTA_PACKET_RSP,
    AP_PACKET_REQ_RESET_REQ,
    AP_PACKET_REQ_RESET_RSP,
    AP_PACKET_REQ_ACK,
    AP_PACKET_LOG,
    AP_PACKET_TASK_FINISHED,
    AP_PACKET_TX_REQ,
    AP_PACKET_TX_RSP,
    AP_PACKET_TX_STOP_REQ,
    AP_PACKET_TX_STOP_RSP,
    AP_PACKET_UNKNOWN = 0xFF
} ap_lora_packet_type_t;



// 协议层完整解码后的类型化 payload。
using LoraPayload = std::variant<
    std::monostate,
    loraDeviceInfo,
    lora_ap_stat_t,
    lora_ap_hit_t,
    lora_ap_tx_stat_t,
    lora_ap_ch_status_t
>;

// 协议层交给设备层的统一消息：payload 已经解码，设备层不再碰字节。
struct LoraMessage {
    ConnectionId connId = 0;
    ap_lora_packet_type_t type = AP_PACKET_UNKNOWN;
    quint16 seq = 0;
    bool    isOk = false;
    quint8  mcuId = 0;
    quint8  errorCode = 0;
    LoraPayload payload;
};

// 设备服务向上发布的领域事件：UI 可直接消费，不暴露协议结构。
struct HitSummary {
    DeviceId id = 0;
    quint8 chip = 0;
    quint32 freqHz = 0;
    quint8 sf = 0;
    quint8 bw = 0;
    // RX 解调参数（命中帧自带，升级链确认结果用——遗留 #29 补齐）
    quint8 cr = 0;
    quint8 ldro = 0;
    quint8 crc = 0;
    quint8 header = 0;
    quint8 iq = 0;
    qint16 rssi = 0;
    qint8 snr = 0;
    // 电平（dBm）：直接取下位机上报的 RSSI，不做换算。
    qint16 level = 0;
    quint16 tag = 0;
    quint32 lastSeenMs = 0;
    quint8 frameCnt = 0;
    // 升级分流依据（固件命中帧自带）
    quint8 kind = 0;        // 1=RX 成功（参数已确认）2=CAD 命中但 RX 超时（疑似，需遍历确认）
    quint8 phase = 0;       // 来源阶段（命中帧自带）：1=SCAN 2=MONITOR 3=GUARD——落库路由按它分流
    quint8 dataLen = 0;     // 收到的负载长度（字节，0=未解析）
    // CR 探测标记（上位机侧，非协议字段）：组装命中时按 (device,chip) 运行态补录。
    qint64 taskId = 0;      // 归属任务号（0=未知/无运行任务）
    bool isCrProbe = false; // 命中来自 CR 探测子任务：不参与升级计数与参数确认
    QByteArray payload;     // 收到的原始负载（长度即 dataLen；kind=2 未解出帧时为空）
};

// 命中历史行：主表（scan_data / primary_monitor_data / guard_data）的整行回读。
// 主表一行 = 一次任务内同频点同带宽同 SF 的一条信号（关联键 task_id + freq_hz + bw + sf）；
// captureCount / rxConfirmed 由明细表实时统计派生，不落列。
// 表里没有的展示项（同步字/网络）不在此结构，由上层按模板信息另行注入。
struct MonitorHistoryRow {
    qint64  id = -1;                // 主表行 id（归哪张表由 dataType 决定）
    qint64  taskId = -1;
    quint32 freqHz = 0;
    quint8  bw = 0;
    quint8  sf = 0;                 // 单值 SF
    quint8  cr = 0;
    quint8  ldro = 0;
    quint8  crc = 0;
    quint8  header = 0;
    quint8  iq = 0;
    qint16  rssi = 0;               // 电平（dBm）：最近一次 kind=1 上报的 RSSI
    qint8   snr = 0;
    quint16 tag = 0;
    quint32 frameCnt = 0;           // 检测次数（主表 frame_cnt 快照）
    quint16 size = 0;               // 数据长度（最近一次 kind=1 确认值；0=未知）
    qint64  firstCaptureMs = 0;
    qint64  lastCaptureMs = 0;
    quint32 captureCount = 0;       // 派生：明细总行数（CAD 疑似 + RX 确认）
    quint32 confirmedCount = 0;     // 派生：明细中 kind=1（RX 确认）的行数
    bool    rxConfirmed = false;    // 派生：明细中存在 kind=1（RX 确认）
    int     dataType = 1;           // 数据来源（统一历史视图）：0=扫描 1=重点监测 2=控守
};

// 历史记录筛选条件：未设置的字段表示不限
struct MonitorHistoryFilter {
    int dataType = -1;              // 模板类型：0=扫描 1=重点监测 2=控守 -1=全部
    int freqBand = 0;               // 频段：0=全部 1=433MHz 2=868MHz（以 600MHz 分界）
    int bw = 0;                     // 带宽编码：0=全部 4=125K 5=250K 6=500K
    int sf = 0;                     // SF：0=全部 6..12
    bool includeScan = false;       // 是否纳入扫描会话数据（重点监测模板包含，控守模板不包含）
};

// 命中明细行：明细表（scan_record / primary_monitor_record / guard_record）的一行 = 一次命中上报。
// 详情弹窗按 captured_at 升序逐次展开。
struct HitDetailRow {
    qint64   id = -1;
    qint64   mainId = -1;
    qint64   taskId = -1;
    DeviceId deviceId = 0;
    quint8   chip = 0;
    quint32  freqHz = 0;
    quint8   bw = 0;
    quint8   sf = 0;
    quint8   kind = 0;              // 1=RX 确认 2=CAD 疑似
    quint8   cr = 0;
    quint8   ldro = 0;
    quint8   crc = 0;
    quint8   header = 0;
    quint8   iq = 0;
    quint16  size = 0;
    qint16   rssi = 0;
    qint8    snr = 0;
    quint16  tag = 0;
    quint32  frameCnt = 0;
    QByteArray payload;             // 本次上报的原始负载（kind=2 为空）
    qint64   capturedAtMs = 0;
};

// 任务/会话记录行：task_record 的整行回读（任务搜索页按启动时间筛选用）。
// template_name 是启动时的模板名快照，模板后来改名也不影响历史记录。
struct TaskRecordInfo {
    qint64  id = -1;
    qint64  templateId = -1;
    QString templateName;
    int     templateType = 0;       // 0=Scan 1=Primary 2=DMRx
    qint64  startedAtMs = 0;        // 会话开始时间戳
    qint64  finishedAtMs = 0;       // 会话结束时间戳（0=进行中）
    int     status = 0;             // 会话状态（TaskState 的 int 值）
    QString summary;                // 会话汇总文本
};

struct TaskSummary {
    DeviceId id = 0;
    quint8 chip = 0;
    quint8 phase = 0;
    quint8 result = 0;
    quint32 hits = 0;
    quint32 roundCnt = 0;
    quint32 roundLimit = 0;
    quint8 errCode = 0;
};

/* 扫描领域请求：UI 与服务层之间的参数契约，不涉及 wire 结构。
 * 由 DeviceService 在内部转换为 lora_ap_cad_req_t 后下发。 */
struct ScanBwGroup {
    quint8 bw = GlobalConfig::kDefaultBw;            // 0x04/0x05/0x06 = 125/250/500K
    QVector<quint8> sf;          // 5..12，最多 LORA_DYN_MAX_SF 个
    quint32 stepHz = 0;          // 本组扫频步进（Hz）；0 = 回退到 ScanRequest::freqStepHz
};

struct ScanRequest {
    quint8  chip = GlobalConfig::kDefaultChip;            // dev 分支：1=SX1262，5=LLCC68
    quint32 freqStartHz = GlobalConfig::kDefaultFreqStartHz;
    quint32 freqStopHz  = GlobalConfig::kDefaultFreqStopHz;
    quint32 freqStepHz  = GlobalConfig::kDefaultFreqStepHz;
    quint16 execTimes   = 1;     // CAD 必须 > 0
    QVector<ScanBwGroup> groups; // 1..LORA_DYN_MAX_GROUP 组
};

/* 重点监测/控守/重点扫描任务请求：单点 RX 参数。
 * crMask 只服务于上位机的"重点扫描"多步遍历（哪些 CR 需要试），不下发固件；
 * 每一步下发时把 cr 覆盖成当前游标对应的单值。 */
struct RxTaskRequest {
    quint8  chip = GlobalConfig::kDefaultChip;
    quint32 freqHz = 433000000;
    quint8  sf = GlobalConfig::kDefaultSf;
    quint8  bw = GlobalConfig::kDefaultBw;
    quint8  cr = GlobalConfig::kDefaultCr;
    quint8  crMask = GlobalConfig::kAllCrMask;   // 待试 CR 位图：bit0=CR1 … bit3=CR4（任务层内部使用）
    quint8  ldro = 0;
    quint8  header = 0;
    quint8  iq = 0;
    quint16 syncWord = GlobalConfig::kDefaultSyncWord;
    quint8  crc = 1;
    quint8  pktLen = 0;
    quint16 execTimes = 1;   // 重点监测必须 >0；控守 0=无限
};

/* 发射任务请求。 */
struct TxRequest {
    quint8  chip = GlobalConfig::kDefaultChip;
    quint32 freqHz = 433000000;
    quint8  sf = GlobalConfig::kDefaultSf;
    quint8  bw = GlobalConfig::kDefaultBw;
    quint8  cr = GlobalConfig::kDefaultCr;
    quint8  ldro = 0;
    quint8  crc = 1;
    quint8  header = 0;
    quint8  iq = 0;
    qint8   txDbm = -6;
    quint16 intervalMs = 200;
    QByteArray payload;
};

/* ==== 任务下发单元：请求 + 该请求的目标候选集 ====
 * 一个 Launch = 一次"在哪些芯片上跑这个请求"。
 * 开局（startTemplate）与升级（SignalTaskTracker 派生）都用它，
 * 请求与目标一一对应，不再有共享/平行候选列表。 */
struct ScanLaunch {
    ScanRequest req;
    QList<ChipRef> candidates;
    quint8  minCadScanChannels = 1;   // 最少核心驻守芯片数（会话级，取自 template_scan_profile）
};
struct RxLaunch {            // 重点监测/控守共用；具体类型由模板 type 决定
    RxTaskRequest req;
    QList<ChipRef> candidates;
};
// 重点扫描遍历计划：由 pollParam（template_monitor_scan_param）按 hit 收缩后
// 展开成组合列表；每组合一次 MONITOR_REQ。syncHeads 唯一值不参与遍历。
// 组合 = {cr, iq, crc, pktLen}；freq/sf/bw/ldro 不在此（取 base+applyHit）。
struct MonitorScanStep {
    quint8 cr = 1;        // 单值 CR（1..4）
    quint8 iq = 0;        // 0=不翻转 1=翻转
    quint8 crc = 0;       // 0=关闭 1=开启
    quint8 pktLen = 255;  // 数据长度（qMin 已防止超出 255）
};
struct MonitorScanPlan {
    QList<MonitorScanStep> steps;   // 笛卡尔积展开（CRC 最外 → IQ → CR → size 最内）
    quint16 syncWord = GlobalConfig::kDefaultSyncWord;      // 同步字（不遍历；解析失败回退模板身份表）
    quint8  header = 1;             // 隐式头 optionalHead=true（kind=1 时取命中值）
    quint16 execTimes = 5;          // 每组合收包数（文档 exec_cnt_max）
    bool isCrProbe = false;         // CR 探测子任务：CR1..CR4 各试一次，命中不参与参数/升级
    bool isEmpty() const { return steps.isEmpty(); }
};
// 开局 CAD-only 下发单元：请求（身份参数 freq/sf/bw/ldro 取条目）+ pollParam 组合表。
// 组合字段（cr/iq/crc/pktLen）由 plan.steps 逐步覆盖，send 时以 plan 为准。
struct MonitorScanLaunch {
    RxLaunch launch;
    MonitorScanPlan plan;
};
// 控守下发单元：请求（身份参数）+ 组合遍历 plan（同测点多条目归并）。
// 结构与 MonitorScanLaunch 一致；语义差异只在 execTimes=0 表示无限常驻。
struct GuardLaunch {
    RxLaunch launch;
    MonitorScanPlan plan;
};
struct TxLaunch {
    TxRequest req;
    QList<ChipRef> candidates;
};

/* ==== 发送请求壳(上位机→MCU) ====
 * 对齐发送帧: AP_HEADER(8B) + payload(T) */
template<typename T>
struct Request {
    ap_lora_packet_type_t type;  // 命令号 AP_PACKET_XXX_REQ
    T       data;                // 与 MCU 定长对齐的 payload
};

/* ==== 接收结果壳(MCU→上位机) ====
 * 对齐上报帧: AP_HEADER(8B) + ap_result_t(3B) + payload(T)
 * isOk=success  mcuId=ap_result_t.mcu0  errorCode=ap_result_t.errorCode */
template<typename T>
struct Result {
    ap_lora_packet_type_t type;  // 上报类型 AP_PACKET_XXX_RSP
    uint8_t isOk;                // 0=失败 1=成功
    uint8_t mcuId;               // MCU 标识
    uint8_t errorCode;           // 错误/结果码
    T       data;
};

/* 帧发送抽象：接口即 QObject。
 * 具体实现（TcpService）留在主线程；调用方（T4 侧业务）只持接口句柄。
 * 因接口本身继承 QObject，可原地 QMetaObject::invokeMethod 做 queued 投递，
 * 目标线程亲和性由具体实现对象决定，调用方无需关心具体类型
 * （依赖倒置与跨线程投递两全，不新增桥类）。 */
class IFrameSender : public QObject
{
    Q_OBJECT
public:
    explicit IFrameSender(QObject *parent = nullptr) : QObject(parent) {}
    ~IFrameSender() override = default;

    // 组帧并发送：PacketType = type | (seq << 8)。返回值只代表帧已投出，不代表固件受理。
    virtual bool sendFrame(ConnectionId id, ap_lora_packet_type_t type,
                           quint16 seq, const QByteArray &payload) = 0;
};

/* 多线程拆分（阶段一）：T4 实时业务链搬出主线程后，以下类型会随
 * queued 信号 / invokeMethod 跨线程投递，必须在类型声明处挂元类型声明，
 * 并在 main 启动时逐个 qRegisterMetaType（见 main.cpp）。 */
Q_DECLARE_METATYPE(lora_ap_hit_t)
Q_DECLARE_METATYPE(LoraMessage)
Q_DECLARE_METATYPE(HitSummary)
Q_DECLARE_METATYPE(TaskSummary)

#endif // LORACOMMONSTRUCT_H