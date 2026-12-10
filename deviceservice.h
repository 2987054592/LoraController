#ifndef DEVICESERVICE_H
#define DEVICESERVICE_H

#include <QObject>
#include <QByteArray>
#include <functional>

#include "loracommonstruct.h"

class LoraDevice;

// 设备用例服务：把“查询 / 启动 / 停止”翻译成协议请求并负责发送。
// 只操作 LoraDevice 的状态（seq/pending/芯片），自己不持有状态。
class DeviceService : public QObject
{
    Q_OBJECT
public:
    explicit DeviceService(IFrameSender *sender, QObject *parent = nullptr);

    bool queryDeviceInfo(LoraDevice *dev,
                         std::function<void(bool ok, int errorCode,
                                            const loraDeviceInfo &info)> cb = nullptr);
    bool queryChStatus(LoraDevice *dev,
                       std::function<void(bool ok, int errorCode,
                                          const lora_ap_ch_status_t &status)> cb = nullptr);

    bool startScan(LoraDevice *dev, const ScanRequest &req,
                   std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool startMonitor(LoraDevice *dev, quint8 chip, const lora_ap_mg_req_t &req,
                      std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool startGuard(LoraDevice *dev, quint8 chip, const lora_ap_mg_req_t &req,
                    std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool startTx(LoraDevice *dev, quint8 chip, const lora_ap_tx_req_t &req,
                 std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool stopChip(LoraDevice *dev, quint8 chip);
    bool stopTx(LoraDevice *dev, quint8 chip);

private:
    // CAD 是 scan 的内部实现，不对外暴露。
    bool startCad(LoraDevice *dev, quint8 chip, const lora_ap_cad_req_t &req,
                  std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool sendTask(LoraDevice *dev, ap_lora_packet_type_t type, quint8 chip,
                  const void *payload, int len,
                  std::function<void(bool ok, int errorCode)> cb);
    bool sendStop(LoraDevice *dev, ap_lora_packet_type_t type, quint8 chip);

    IFrameSender *m_sender = nullptr;   // 使用，不拥有
};

#endif // DEVICESERVICE_H
