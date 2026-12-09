#ifndef TCPMANAGER_H
#define TCPMANAGER_H

#include <QObject>
#include <functional>

#include "loracommonstruct.h"

class LoraService;

// 管理门面：对 UI 暴露业务能力，只持有协议层
// 依赖方向: TcpManager → LoraService → TcpTransport（单向无环）
class TcpManager : public QObject
{
    Q_OBJECT
public:
    static TcpManager *instance();

    bool startServer(quint16 port);
    void stopServer();
    bool isRunning() const;
    int  deviceCount() const;
    QList<loraDeviceStruct> devices() const;

    // 业务入口：UI 只通过门面查设备信息，不直接接触协议层
    bool queryDeviceInfo(const loraDeviceStruct &device,
                         std::function<void(const Result<loraDeviceInfo> &)> cb = nullptr);

signals:
    void deviceConnected(const loraDeviceStruct &device);
    void deviceDisconnected(const loraDeviceStruct &device);
    void listenError(const QString &errorString);
    // 设备握手绑定完成（真实 MCU ID 已生效），旧 ID → 新 ID 供 UI 重映射
    void deviceBound(const loraDeviceStruct &oldDev, const loraDeviceStruct &newDev);
    // 设备信息资料（主动查询 / 自动握手应答解析结果）
    void deviceInfoReceived(const loraDeviceStruct &device, const loraDeviceInfo &info);

private:
    explicit TcpManager(QObject *parent = nullptr);

    LoraService *m_service = nullptr;
};
TcpManager *TcpInstance();
#endif // TCPMANAGER_H