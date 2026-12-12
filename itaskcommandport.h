#ifndef ITASKCOMMANDPORT_H
#define ITASKCOMMANDPORT_H

#include <functional>
#include "loracommonstruct.h"

// 任务层 → 设备层的下发契约。
// 由 DeviceManager 实现；TaskManager 只依赖本接口，不认识 DeviceManager。
class ITaskCommandPort
{
public:
    virtual ~ITaskCommandPort() = default;

    virtual bool isDeviceOnline(DeviceId id) const = 0;

    virtual bool sendScan(DeviceId id, const ScanRequest &req,
                          std::function<void(bool ok, int errorCode)> cb = nullptr) = 0;
    virtual bool sendMonitor(DeviceId id, const RxTaskRequest &req,
                             std::function<void(bool ok, int errorCode)> cb = nullptr) = 0;
    virtual bool sendGuard(DeviceId id, const RxTaskRequest &req,
                           std::function<void(bool ok, int errorCode)> cb = nullptr) = 0;
    virtual bool sendTx(DeviceId id, const TxRequest &req,
                        std::function<void(bool ok, int errorCode)> cb = nullptr) = 0;

    // scan/控守/坚守 共用 STOP_REQ；Tx 单独走 TX_STOP_REQ。
    virtual bool stop(DeviceId id, quint8 chip) = 0;
    virtual bool stopTx(DeviceId id, quint8 chip) = 0;
};

#endif // ITASKCOMMANDPORT_H
