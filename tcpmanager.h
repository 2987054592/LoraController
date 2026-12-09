#ifndef TCPMANAGER_H
#define TCPMANAGER_H

#include <QObject>
#include <functional>

#include "loracommonstruct.h"

class LoraService;
class TcpTransport;

// 网络栈管理器：持有 TcpTransport + LoraService，对上层提供连接/设备能力
class TcpManager : public QObject
{
    Q_OBJECT
public:
    explicit TcpManager(QObject *parent = nullptr);

    bool startServer(quint16 port);
    void stopServer();
    bool isRunning() const;
    int  deviceCount() const;
    QList<loraDeviceStruct> devices() const;

    // 设备信息查询：由 AppService 调用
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
    TcpTransport *m_transport = nullptr;
    LoraService *m_service = nullptr;
};

#endif // TCPMANAGER_H