#include "tcpmanager.h"
#include "tcptransport.h"
#include "tcpservice.h"

TcpManager::TcpManager(QObject *parent)
    : QObject(parent)
{
    m_transport = new TcpTransport(this);
    m_tcpService = new TcpService(m_transport, this);

    connect(m_tcpService, &TcpService::listenError,
            this, &TcpManager::listenError);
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

TcpTransport *TcpManager::transport() const
{
    return m_transport;
}

TcpService *TcpManager::tcpService() const
{
    return m_tcpService;
}
