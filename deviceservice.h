#ifndef DEVICESERVICE_H
#define DEVICESERVICE_H

#include <QObject>
#include <QByteArray>
#include <functional>

#include "loracommonstruct.h"

class LoraDevice;

// 设备用例服务：把“查询 / 启动 / 停止”翻译成协议请求并负责发送。
// 只操作 LoraDevice 的状态（seq/pending/芯片），自己不持有状态。
// 只依赖 IFrameSender（接口即 QObject）：依赖倒置，不关心具体协议实现。
class DeviceService : public QObject
{
    Q_OBJECT
public:
    explicit DeviceService(IFrameSender *sender, QObject *parent = nullptr);

    bool queryDeviceInfo(LoraDevice *dev,
                         std::function<void(bool ok, int errorCode,
                                            const loraDeviceInfo &info)> cb = nullptr,
                         std::function<void(bool sent)> sent = {});
    bool queryChStatus(LoraDevice *dev,
                       std::function<void(bool ok, int errorCode,
                                          const lora_ap_ch_status_t &status)> cb = nullptr,
                       std::function<void(bool sent)> sent = {});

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
    bool sendTask(LoraDevice *dev, ap_lora_packet_type_t type, quint8 chip,
                  const void *payload, int len,
                  std::function<void(bool ok, int errorCode)> cb,
                  std::function<void(bool sent)> sent = {});
    bool sendStop(LoraDevice *dev, ap_lora_packet_type_t type, quint8 chip,
                  std::function<void(bool sent)> sent = {});
    // 跨线程发送：本对象随 DeviceManager 在 T4，TcpService（接口实现）在主线程，
    // 一律经 IFrameSender 句柄 queued 投递。sendFrame 在投递执行时才知道帧是否
    // 真写进 TCP，结果经 done 回投本对象线程（发送发起线程）；done 为空则不回传，
    // 失败由断开/ACK 超时清扫兜底。
    void sendFrameAsync(ConnectionId id, ap_lora_packet_type_t type,
                        quint16 seq, const QByteArray &payload,
                        std::function<void(bool sent)> done = {});

    IFrameSender *m_sender = nullptr;   // 使用，不拥有
};

#endif // DEVICESERVICE_H