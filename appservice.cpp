#include "appservice.h"
#include "tcpmanager.h"

#include <utility>

AppService::AppService(TcpManager *tcp, QObject *parent)
    : QObject(parent)
    , m_tcp(tcp)
{
    Q_ASSERT(m_tcp);

    // 设备事件从网络栈管理器转发给 UI 用例层
    connect(m_tcp, &TcpManager::deviceConnected,
            this, &AppService::deviceConnected);
    connect(m_tcp, &TcpManager::deviceDisconnected,
            this, &AppService::deviceDisconnected);
    connect(m_tcp, &TcpManager::listenError,
            this, &AppService::listenError);
    connect(m_tcp, &TcpManager::deviceBound,
            this, &AppService::deviceBound);
    connect(m_tcp, &TcpManager::deviceInfoReceived,
            this, &AppService::deviceInfoReceived);
}

bool AppService::isRunning() const
{
    return m_tcp && m_tcp->isRunning();
}

int AppService::deviceCount() const
{
    return m_tcp ? m_tcp->deviceCount() : 0;
}

QList<loraDeviceStruct> AppService::devices() const
{
    return m_tcp ? m_tcp->devices() : QList<loraDeviceStruct>();
}

bool AppService::queryDeviceInfo(const loraDeviceStruct &device,
                                 std::function<void(const Result<loraDeviceInfo> &)> cb)
{
    return m_tcp && m_tcp->queryDeviceInfo(device, std::move(cb));
}
