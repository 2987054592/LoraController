#include "tcptransport.h"

#include <QHostAddress>
#include <QVariant>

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
    m_server->close();

    // 退场/停服路径（阶段三 §25）：同步拆除全部连接，不依赖异步 disconnected →
    // deleteLater 链——那条链需要事件循环继续运转，而 stopListen 常在退场时以
    // BlockingQueued 投递调用，随后 T1 事件循环即退出，异步链可能来不及执行，
    // 残留 socket（T1 线程亲和）会在主线程随 TcpTransport 析构 → 跨线程销毁告警。
    // 这里直接在本线程（T1）内摘线并就地销毁，保证 socket 在亲和线程内析构。
    const QList<QTcpSocket *> sockets = m_clients.values();
    m_clients.clear();
    for (QTcpSocket *socket : sockets) {
        socket->disconnect(this);   // 先摘掉 readyRead/disconnected 连接，防 re-enter
        socket->abort();            // 立即断开并重置；不再等待 flush
        delete socket;              // 本线程销毁，线程亲和一致
    }
}

bool TcpTransport::isListening() const
{
    return m_server->isListening();
}

int TcpTransport::clientCount() const
{
    return m_clients.size();
}

QList<ConnectionId> TcpTransport::connections() const
{
    return m_clients.keys();
}

bool TcpTransport::sendRaw(ConnectionId id, const QByteArray &frame)
{
    QTcpSocket *socket = m_clients.value(id, nullptr);
    if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
        return false;
    }
    return socket->write(frame) == frame.size();
}

void TcpTransport::closeClient(ConnectionId id)
{
    if (QTcpSocket *socket = m_clients.value(id, nullptr)) {
        socket->disconnectFromHost();
    }
}

void TcpTransport::closeAllClients()
{
    const QList<QTcpSocket *> sockets = m_clients.values();
    for (QTcpSocket *socket : sockets) {
        if (socket) {
            socket->disconnectFromHost();
        }
    }
}

ConnectionId TcpTransport::allocConnectionId()
{
    for (;;) {
        const ConnectionId id = m_nextConnectionId++;
        if (id != 0 && !m_clients.contains(id)) {
            return id;
        }
    }
}

void TcpTransport::onNewConnection()
{
    while (m_server->hasPendingConnections()) {
        QTcpSocket *socket = m_server->nextPendingConnection();
        if (!socket) {
            continue;
        }

        socket->setParent(this);
        const ConnectionId id = allocConnectionId();
        socket->setProperty("connectionId", QVariant::fromValue<qulonglong>(id));
        m_clients.insert(id, socket);

        connect(socket, &QTcpSocket::readyRead,
                this, &TcpTransport::onClientReadyRead);
        connect(socket, &QTcpSocket::disconnected,
                this, &TcpTransport::onClientDisconnect);

        const QString peer = QString("%1:%2")
                .arg(socket->peerAddress().toString())
                .arg(socket->peerPort());
        emit clientConnected(id, peer);
    }
}

void TcpTransport::onClientDisconnect()
{
    auto *socket = qobject_cast<QTcpSocket *>(sender());
    if (!socket) {
        return;
    }

    const ConnectionId id = socket->property("connectionId").toULongLong();
    m_clients.remove(id);
    emit clientDisconnected(id);
    socket->deleteLater();
}

void TcpTransport::onClientReadyRead()
{
    auto *socket = qobject_cast<QTcpSocket *>(sender());
    if (!socket) {
        return;
    }

    const ConnectionId id = socket->property("connectionId").toULongLong();
    emit dataReceived(id, socket->readAll());
}