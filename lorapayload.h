#ifndef LORAPAYLOAD_H
#define LORAPAYLOAD_H

#include <stdint.h>

// 与 LoraCopy/mcuDevelop/LoraStruct.h 对齐的定长载荷结构。
// 当前 LoraController 只有 loraDeviceInfo，这里补齐任务/命中/状态相关结构。
// 全部 1 字节对齐，并用 static_assert 校验尺寸。

#define LORA_DYN_MAX_GROUP  4
#define LORA_DYN_MAX_SF     8
// 载荷定长上限（与下位机 rx_active_buf/上位机定长对齐）：255 = LoRa 单包载荷硬上限，
// TX_REQ / HIT 帧与两处 runtime 缓冲统一按此定长
#define LORA_TX_PAYLOAD_MAX 255

#pragma pack(push, 1)

typedef struct {
    uint8_t bw;
    uint8_t n_sf;
    uint8_t sf[LORA_DYN_MAX_SF];
    uint32_t freq_step;     // 本组扫频步进 Hz（0 = 回退到全局 freq_step）
} lora_scan_bw_group_t;

typedef struct {
    uint32_t freq_start;
    uint32_t freq_stop;
    uint32_t freq_step;
    uint16_t exec_times;
    uint8_t  n_group;
    lora_scan_bw_group_t group[LORA_DYN_MAX_GROUP];
    uint32_t n_freq;
    uint16_t group_total_sf;
    uint16_t total;
} lora_scan_config_t;

typedef struct {
    uint8_t  chip;
    uint8_t  cad_symb_nb;
    uint8_t  cad_det_peak;
    uint8_t  cad_det_min;
    uint32_t cad_timeout;
} lora_ap_cad_cfg_req_t;

typedef struct {
    uint8_t chip;
    lora_scan_config_t cfg;
} lora_ap_cad_req_t;

typedef struct {
    uint8_t  chip;
    uint32_t freq_hz;
    uint8_t  sf;
    uint8_t  bw;
    uint8_t  cr;
    uint8_t  ldro;
    uint8_t  header;
    uint8_t  iq;
    uint16_t sync_word;
    uint8_t  crc;
    uint8_t  pkt_len;
    uint16_t exec_times;
} lora_ap_mg_req_t;

typedef struct {
    uint8_t chip;
} lora_ap_stop_req_t;

typedef struct {
    uint8_t  chip;
    uint32_t freq_hz;
    uint8_t  sf;
    uint8_t  bw;
    uint8_t  cr;
    uint8_t  ldro;
    uint8_t  crc;
    uint8_t  header;
    uint8_t  iq;
    int8_t   tx_dbm;
    uint16_t interval_ms;
    uint8_t  payload_len;
    uint8_t  payload[LORA_TX_PAYLOAD_MAX];
} lora_ap_tx_req_t;

typedef struct {
    uint8_t  chip;
    uint8_t  kind;
    uint8_t  result;
    uint8_t  running;
    uint8_t  err_code;
    uint32_t tx_total;
    uint32_t tick_ms;
} lora_ap_tx_stat_t;

typedef struct {
    uint8_t  chip;
    uint8_t  kind;
    uint8_t  result;
    uint8_t  phase;
    uint8_t  running;
    uint8_t  err_code;
    uint32_t table_len;
    uint32_t round_cnt;
    uint32_t round_limit;
    uint32_t hits;
    uint32_t cur_idx;
    uint32_t tick_ms;
} lora_ap_stat_t;

typedef struct {
    uint8_t  chip;
    uint8_t  kind;
    uint8_t  phase;
    uint16_t idx;
    uint32_t freq_hz;
    uint8_t  sf;
    uint8_t  bw;
    uint8_t  cr;
    uint8_t  ldro;
    uint8_t  crc;
    uint8_t  header;
    uint8_t  iq;
    int16_t  rssi;
    int8_t   snr;
    uint8_t  frame_cnt;
    uint32_t last_seen_ms;
    uint16_t round_cnt;
    uint16_t tag;
    uint8_t  data_len;
    uint8_t  data[LORA_TX_PAYLOAD_MAX];
} lora_ap_hit_t;

typedef struct {
    uint8_t channel_count;
    lora_ap_stat_t ch[4];
} lora_ap_ch_status_t;

#pragma pack(pop)

static_assert(sizeof(lora_scan_bw_group_t) == 14,  "scan bw group must be 14B");
static_assert(sizeof(lora_scan_config_t)  == 79,  "scan config must be 79B");
static_assert(sizeof(lora_ap_cad_cfg_req_t) == 8, "cad cfg must be 8B");
static_assert(sizeof(lora_ap_cad_req_t)   == 80,  "cad req must be 80B");
static_assert(sizeof(lora_ap_mg_req_t)    == 17,  "mg req must be 17B");
static_assert(sizeof(lora_ap_stop_req_t)  == 1,   "stop req must be 1B");
static_assert(sizeof(lora_ap_tx_req_t)    == 271, "tx req must be 271B");
static_assert(sizeof(lora_ap_tx_stat_t)   == 13,  "tx stat must be 13B");
static_assert(sizeof(lora_ap_stat_t)      == 30,  "stat must be 30B");
static_assert(sizeof(lora_ap_hit_t)       == 284, "hit must be 284B");
static_assert(sizeof(lora_ap_ch_status_t) == 121, "ch status must be 121B");

#endif // LORAPAYLOAD_H