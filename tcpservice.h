#ifndef TCPSERVICE_H
#define TCPSERVICE_H

#include <QObject>
#include <QByteArray>

#include "loracommonstruct.h"

class TcpTransport;

// 协议层：负责组帧、完整拆帧（含 payload 解码），不持有设备/任务状态。
class TcpService : public QObject, public IFrameSender
{
    Q_OBJECT
public:
    explicit TcpService(TcpTransport *transport, QObject *parent = nullptr);

    // 组帧并发送：PacketType = type | (seq << 8)
    bool sendFrame(ConnectionId id, ap_lora_packet_type_t type,
                   quint16 seq, const QByteArray &payload) override;

signals:
    void clientConnected(ConnectionId id, const QString &peer);
    void clientDisconnected(ConnectionId id);
    void messageReceived(ConnectionId id, const LoraMessage &msg);
    void protocolError(ConnectionId id, int type);
    void listenError(const QString &errorString);

private slots:
    void onDataReceived(ConnectionId id, const QByteArray &raw);

private:
    bool parseFrame(const QByteArray &raw, LoraMessage *msg, QByteArray *payload);
    bool decodePayload(LoraMessage *msg, const QByteArray &payload);

    TcpTransport *m_transport = nullptr;   // 使用，不拥有
};

#endif // TCPSERVICE_H
