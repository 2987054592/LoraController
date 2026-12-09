#ifndef TCPTRANSPORT_H
#define TCPTRANSPORT_H

#include <QObject>
#include <QMap>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

#include "loracommonstruct.h"

// 底层传输层：QTcpServer + socket 连接管理 + 原始字节收发。
// 只认识 ConnectionId，不认识 MCU ID / 协议 / 任务。
class TcpTransport : public QObject
{
    Q_OBJECT
public:
    explicit TcpTransport(QObject *parent = nullptr);

    bool startListen(quint16 port);
    void stopListen();
    bool isListening() const;
    int  clientCount() const;
    QList<ConnectionId> connections() const;

    // 原始发送：帧由 TcpService 组好，这里只负责写 socket
    bool sendRaw(ConnectionId id, const QByteArray &frame);
    void closeClient(ConnectionId id);
    void closeAllClients();

signals:
    void clientConnected(ConnectionId id, const QString &peer);
    void clientDisconnected(ConnectionId id);
    void dataReceived(ConnectionId id, const QByteArray &data);
    void listenError(const QString &errorString);

private slots:
    void onNewConnection();
    void onClientDisconnect();
    void onClientReadyRead();

private:
    ConnectionId allocConnectionId();

    QTcpServer *m_server = nullptr;
    QMap<ConnectionId, QTcpSocket *> m_clients;
    quint64 m_nextConnectionId = 1;
};

#endif // TCPTRANSPORT_H
