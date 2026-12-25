#ifndef TCPSERVICE_H
#define TCPSERVICE_H

#include <QObject>
#include <QByteArray>
#include <QHash>

#include "loracommonstruct.h"

class TcpTransport;

// 协议层：负责组帧、拆帧（含 TCP 流式拼包）、payload 解码，不持有设备/任务状态。
// 下位机一帧 = AP_HEADER(8B) + AP_RESULT(3B) + payload，Length 字段=整帧字节数。
class TcpService : public IFrameSender
{
    Q_OBJECT
public:
    explicit TcpService(TcpTransport *transport, QObject *parent = nullptr);

    // 组帧并发送：PacketType = type | (seq << 8)
    // 多线程拆分后本对象留在主线程，跨线程发送方一律持 IFrameSender 句柄
    // （接口即 QObject）queued invokeMethod 投递到这里，本实现随对象线程执行。
    bool sendFrame(ConnectionId id, ap_lora_packet_type_t type,
                   quint16 seq, const QByteArray &payload) override;

signals:
    void clientConnected(ConnectionId id, const QString &peer);
    void clientDisconnected(ConnectionId id);
    void messageReceived(ConnectionId id, const LoraMessage &msg);
    void protocolError(ConnectionId id, int type, int payloadLen);
    void listenError(const QString &errorString);

private slots:
    void onDataReceived(ConnectionId id, const QByteArray &raw);
    void onClientDisconnected(ConnectionId id);

private:
    // 解析一条“完整帧”（长度已按 Length 切好）
    bool parseFrame(const QByteArray &frame, LoraMessage *msg, QByteArray *payload);
    bool decodePayload(LoraMessage *msg, const QByteArray &payload);

    TcpTransport *m_transport = nullptr;   // 使用，不拥有
    QHash<ConnectionId, QByteArray> m_rxBuf;   // 每连接的收包缓冲（半包/粘包）
};

#endif // TCPSERVICE_H