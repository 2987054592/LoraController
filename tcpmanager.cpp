#include "tcpmanager.h"
#include "loraservice.h"
#include "tcptransport.h"

#include <utility>

TcpManager::TcpManager(QObject *parent)
    : QObject(parent)
{
    // 网络栈：TcpManager 同时拥有 transport 和协议层，LoraService 只使用 transport
    m_transport = new TcpTransport(this);
    m_service = new LoraService(m_transport, this);

    // 把协议层的对外事件翻译成面向 UI 的信号
    connect(m_service, &LoraService::clientConnected,
            this, &TcpManager::deviceConnected);
    connect(m_service, &LoraService::clientDisconnected,
            this, &TcpManager::deviceDisconnected);
    connect(m_service, &LoraService::listenError,
            this, &TcpManager::listenError);
    connect(m_service, &LoraService::deviceBound,
            this, &TcpManager::deviceBound);
    connect(m_service, &LoraService::deviceInfoReceived,
            this, &TcpManager::deviceInfoReceived);
}

bool TcpManager::startServer(quint16 port)
{
    return m_transport->startListen(port);
}

void TcpManager::stopServer()
{
    m_transport->stopListen();
}

bool TcpManager::isRunning() const
{
    return m_transport->isListening();
}

int TcpManager::deviceCount() const
{
    return m_transport->clientCount();
}

QList<loraDeviceStruct> TcpManager::devices() const
{
    return m_transport->devices();
}

bool TcpManager::queryDeviceInfo(const loraDeviceStruct &device,
                                 std::function<void(const Result<loraDeviceInfo> &)> cb)
{
    return m_service && m_service->queryDeviceInfo(device, std::move(cb));
}