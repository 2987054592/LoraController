#ifndef DEVICEMANAGER_H
#define DEVICEMANAGER_H

#include <QObject>
#include <QMap>
#include <QList>
#include <functional>

#include "loracommonstruct.h"
#include "itaskcommandport.h"

class LoraDevice;
class TcpService;
class DeviceService;
class QTimer;

// 设备管理器：拥有 LoraDevice × N 与 DeviceService。
// 负责连接→设备的创建/绑定/换绑、收包路由、对外设备用例门面。
class DeviceManager : public QObject, public ITaskCommandPort
{
    Q_OBJECT
public:
    explicit DeviceManager(TcpService *service, QObject *parent = nullptr);

    QList<LoraDevice *> devices() const;
    LoraDevice *device(DeviceId id) const;
    LoraDevice *deviceByConnection(ConnectionId id) const;

    // ---- 设备用例门面（AppService 只调这里）----
    bool queryDeviceInfo(DeviceId id,
                         std::function<void(bool ok, int errorCode,
                                            const loraDeviceInfo &info)> cb = nullptr);
    bool queryChStatus(DeviceId id,
                       std::function<void(bool ok, int errorCode,
                                          const lora_ap_ch_status_t &status)> cb = nullptr,
                       std::function<void(bool sent)> sentDone = {});

    bool startScan(DeviceId id, const ScanRequest &req,
                   std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool startMonitor(DeviceId id, quint8 chip, const lora_ap_mg_req_t &req,
                      std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool startGuard(DeviceId id, quint8 chip, const lora_ap_mg_req_t &req,
                    std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool startTx(DeviceId id, quint8 chip, const lora_ap_tx_req_t &req,
                 std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool stopChip(DeviceId id, quint8 chip);
    bool stopTx(DeviceId id, quint8 chip) override;

    // ---- ITaskCommandPort（任务层下发契约）----
    bool isDeviceOnline(DeviceId id) const override;
    bool sendScan(DeviceId id, const ScanRequest &req,
                  std::function<void(bool ok, int errorCode)> cb = nullptr) override;
    bool sendMonitor(DeviceId id, const RxTaskRequest &req,
                     std::function<void(bool ok, int errorCode)> cb = nullptr) override;
    bool sendGuard(DeviceId id, const RxTaskRequest &req,
                   std::function<void(bool ok, int errorCode)> cb = nullptr) override;
    bool sendTx(DeviceId id, const TxRequest &req,
                std::function<void(bool ok, int errorCode)> cb = nullptr) override;
    bool stop(DeviceId id, quint8 chip) override;

signals:
    void deviceAdded(DeviceId id);
    void deviceRemoved(DeviceId id);
    void deviceBound(DeviceId id);
    void deviceInfoChanged(DeviceId id);
    void chipHit(DeviceId id, quint8 chip, const lora_ap_hit_t &hit);
    void chipTaskFinished(DeviceId id, quint8 chip, const lora_ap_stat_t &stat);
    void chipTaskAborted(DeviceId id, quint8 chip, int reqType, int errorCode);

private slots:
    void onClientConnected(ConnectionId id, const QString &peer);
    void onClientDisconnected(ConnectionId id);
    void onMessageReceived(ConnectionId id, const LoraMessage &msg);
    void onAckTimeoutSweep();   // ACK 超时清扫（设备在线但不响应的兜底）

private:
    void onDeviceBound(LoraDevice *dev);

    TcpService *m_service = nullptr;
    DeviceService *m_deviceService = nullptr;   // 拥有
    QTimer *m_ackTimer = nullptr;               // 拥有：pending 超时清扫定时器
    QMap<ConnectionId, LoraDevice *> m_byConnection;
    QMap<DeviceId, LoraDevice *> m_byDeviceId;
};

#endif // DEVICEMANAGER_H