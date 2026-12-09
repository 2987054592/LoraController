#include "tcptransport.h"

TcpTransport *TcpTransportInstance()
{
    static TcpTransport inst;
    return &inst;
}

TcpTransport::TcpTransport(QObject *parent)
    : QObject(parent)
    , m_server(new QTcpServer(this))
{
    connect(m_server, &QTcpServer::newConnection, this, &TcpTransport::onNewConnection);
    connect(m_server, &QTcpServer::acceptError,
            this, [this](QAbstractSocket::SocketError) {
                emit listenError(m_server->errorString());
            });
}

bool TcpTransport::startListen(quint16 port)
{
    if (!m_server->listen(QHostAddress::Any, port)) {
        emit listenError(m_server->errorString());
        return false;
    }
    return true;
}

void TcpTransport::stopListen()
{
    closeAllClients();
    m_server->close();
}

bool TcpTransport::isListening() const
{
    return m_server->isListening();
}

int TcpTransport::clientCount() const
{
    return m_clients.size();
}

QList<loraDeviceStruct> TcpTransport::devices() const
{
    return m_clients.keys();
}

void TcpTransport::onNewConnection()
{
    while (QTcpSocket *sock = m_server->nextPendingConnection()) {
        // 临时设备编号：握手换绑完成前先用它当 key。
        // 取当前未被占用的最小编号，避免与已换绑的真实 ID 撞车
        loraDeviceStruct dev;
        dev.id = allocTempId();
        dev.online = 1;
        m_clients.insert(dev, sock);

        connect(sock, &QTcpSocket::disconnected, this, &TcpTransport::onClientDisconnect);
        connect(sock, &QTcpSocket::readyRead, this, &TcpTransport::onClientReadyRead);

        emit clientConnected(dev);
    }
}

/* 返回当前映射中未占用的最小设备编号(从1起) */
quint8 TcpTransport::allocTempId() const
{
    quint8 id = 1;
    while (m_clients.contains(loraDeviceStruct{id, 0}))
        ++id;
    return id;
}

void TcpTransport::onClientDisconnect()
{
    QTcpSocket *sock = qobject_cast<QTcpSocket *>(sender());
    if (!sock)
        return;

    const loraDeviceStruct dev = m_clients.key(sock, loraDeviceStruct());
    m_clients.remove(dev);
    sock->deleteLater();
    emit clientDisconnected(dev);
}

void TcpTransport::onClientReadyRead()
{
    QTcpSocket *sock = qobject_cast<QTcpSocket *>(sender());
    if (!sock)
        return;

    const loraDeviceStruct dev = m_clients.key(sock, loraDeviceStruct());
    emit dataReceived(dev, sock->readAll());
}

bool TcpTransport::sendRaw(const loraDeviceStruct &device, const QByteArray &frame)
{
    QTcpSocket *sock = m_clients.value(device, nullptr);
    if (!sock || sock->state() != QAbstractSocket::ConnectedState)
        return false;

    sock->write(frame);
    return true;
}

bool TcpTransport::rebindDevice(const loraDeviceStruct &oldDev, const loraDeviceStruct &newDev)
{
    QTcpSocket *sock = m_clients.take(oldDev);
    if (!sock)
        return false;

    // 新 ID 已被另一台占用：身份冲突，恢复原 key，由上层决定处理
    if (m_clients.contains(newDev)) {
        m_clients.insert(oldDev, sock);
        return false;
    }

    m_clients.insert(newDev, sock);
    emit deviceRebound(oldDev, newDev);
    return true;
}

void TcpTransport::closeClient(const loraDeviceStruct &device)
{
    QTcpSocket *sock = m_clients.take(device);
    if (sock) {
        sock->disconnectFromHost();
        sock->deleteLater();
    }
}

void TcpTransport::closeAllClients()
{
    for (QTcpSocket *sock : qAsConst(m_clients)) {
        sock->disconnectFromHost();
        sock->deleteLater();
    }
    m_clients.clear();
}