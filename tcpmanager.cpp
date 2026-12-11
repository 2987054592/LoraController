#include "tcpmanager.h"
#include "tcptransport.h"

TcpManager::TcpManager(TcpTransport *transport, QObject *parent)
    : QObject(parent)
    , m_transport(transport)
{
    Q_ASSERT(m_transport);

    connect(m_transport, &TcpTransport::listenError,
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