#ifndef LORACOMMONSTRUCT_H
#define LORACOMMONSTRUCT_H
#include <qglobal.h>

struct scanStruct{
    quint16 hz; //频率
    quint16 sf; //SF
    qint16 level; //电平(dBuV)
    quint64 first_capture_time; //首次捕获时间
    quint64 finally_capture_time; //最后捕获时间
    quint32 capture_count; //捕获次数
    quint8 key_monitoring; //重点检测(0/1)
};

struct loraDeviceStruct {
    quint8 id; //设备ID
    quint8 online; //是否在线(0/1)
};
bool operator<(const loraDeviceStruct &a, const loraDeviceStruct &b);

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

#endif // LORACOMMONSTRUCT_H