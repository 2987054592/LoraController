#include "tcpmanager.h"
#include "loraservice.h"

#include <utility>

// 兼容旧入口：原 tcpmanager *TcpInstance() 调用点不用改
TcpManager *TcpInstance()
{
    return TcpManager::instance();
}

TcpManager *TcpManager::instance()
{
    static TcpManager mgr;
    return &mgr;
}

TcpManager::TcpManager(QObject *parent)
    : QObject(parent)
{
    // 门面只持有协议层；传输层由 LoraService 单例自持，不把底层暴露到门面
    m_service = new LoraService(this);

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
    return m_service->startListen(port);
}

void TcpManager::stopServer()
{
    m_service->stopListen();
}

bool TcpManager::isRunning() const
{
    return m_service->isListening();
}

int TcpManager::deviceCount() const
{
    return m_service->clientCount();
}

QList<loraDeviceStruct> TcpManager::devices() const
{
    return m_service->devices();
}

bool TcpManager::queryDeviceInfo(const loraDeviceStruct &device,
                                 std::function<void(const Result<loraDeviceInfo> &)> cb)
{
    return m_service && m_service->queryDeviceInfo(device, std::move(cb));
}