#ifndef APPSERVICE_H
#define APPSERVICE_H

#include <QObject>
#include <functional>

#include "loracommonstruct.h"

class TcpManager;

// UI 用例入口：页面只依赖 AppService，不依赖 TcpManager/LoraService。
// 后续的任务模板、开始/停止任务等用例也加在这里。
class AppService : public QObject
{
    Q_OBJECT
public:
    explicit AppService(TcpManager *tcp, QObject *parent = nullptr);

    bool isRunning() const;
    int  deviceCount() const;
    QList<loraDeviceStruct> devices() const;

    bool queryDeviceInfo(const loraDeviceStruct &device,
                         std::function<void(const Result<loraDeviceInfo> &)> cb = nullptr);

signals:
    void deviceConnected(const loraDeviceStruct &device);
    void deviceDisconnected(const loraDeviceStruct &device);
    void listenError(const QString &errorString);
    void deviceBound(const loraDeviceStruct &oldDev, const loraDeviceStruct &newDev);
    void deviceInfoReceived(const loraDeviceStruct &device, const loraDeviceInfo &info);

private:
    TcpManager *m_tcp = nullptr;   // 使用，不拥有
};

#endif // APPSERVICE_H
