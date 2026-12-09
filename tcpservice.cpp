#include "tcpservice.h"
#include "tcptransport.h"

#include <cstring>

TcpService::TcpService(TcpTransport *transport, QObject *parent)
    : QObject(parent)
    , m_transport(transport)
{
    Q_ASSERT(m_transport);

    connect(m_transport, &TcpTransport::clientConnected,
            this, &TcpService::clientConnected);
    connect(m_transport, &TcpTransport::clientDisconnected,
            this, &TcpService::clientDisconnected);
    connect(m_transport, &TcpTransport::listenError,
            this, &TcpService::listenError);
    connect(m_transport, &TcpTransport::dataReceived,
            this, &TcpService::onDataReceived);
}

/* 组帧：AP_HEADER(8B) + payload。
 * AP_HEADER: MagicNumber(2) + Length(2) + PacketType(4)。
 * PacketType 线位：低字节=type，高 2 字节=seq（小端）。 */
bool TcpService::sendFrame(ConnectionId id, ap_lora_packet_type_t type,
                           quint16 seq, const QByteArray &payload)
{
    const quint16 magic = 0x1234;   // 上位机 → MCU
    const quint16 len = static_cast<quint16>(8 + payload.size());
    const quint32 ptype = static_cast<quint32>(type)
                        | (static_cast<quint32>(seq) << 8);

    QByteArray frame;
    frame.reserve(len);
    frame.append(reinterpret_cast<const char *>(&magic), 2);
    frame.append(reinterpret_cast<const char *>(&len), 2);
    frame.append(reinterpret_cast<const char *>(&ptype), 4);
    if (!payload.isEmpty()) {
        frame.append(payload);
    }

    return m_transport->sendRaw(id, frame);
}

void TcpService::onDataReceived(ConnectionId id, const QByteArray &raw)
{
    LoraMessage msg;
    msg.connId = id;

    QByteArray payload;
    if (!parseFrame(raw, &msg, &payload)) {
        emit protocolError(id, -1);
        return;
    }

    if (!decodePayload(&msg, payload)) {
        emit protocolError(id, static_cast<int>(msg.type));
        return;
    }

    emit messageReceived(id, msg);
}

/* 拆帧：校验 MCU 魔数，剥离 AP_HEADER(8B) + ap_result_t(3B)。
 * 这里只拆出 type/seq/result 和原始 payload，具体 payload 由 decodePayload 负责。 */
bool TcpService::parseFrame(const QByteArray &raw, LoraMessage *msg,
                            QByteArray *payload)
{
    if (raw.size() < 8 + 3) {
        return false;
    }

    const uchar *p = reinterpret_cast<const uchar *>(raw.constData());
    if (*(const quint16 *)p != 0x5678) {   // MCU 魔数
        return false;
    }

    const quint32 rawPtype = *(const quint32 *)(p + 4);
    msg->type      = static_cast<ap_lora_packet_type_t>(rawPtype & 0xFF);
    msg->seq       = static_cast<quint16>((rawPtype >> 8) & 0xFFFF);
    msg->isOk      = p[8] != 0;
    msg->mcuId     = p[9];
    msg->errorCode = p[10];
    *payload       = raw.mid(11);
    return true;
}

/* 完整解码 payload：按 type + 长度决定放进 variant 的类型。
 * 尺寸不匹配返回 false，由上层报 protocolError。 */
bool TcpService::decodePayload(LoraMessage *msg, const QByteArray &payload)
{
    const int len = payload.size();

    auto decodeInto = [&](auto *out) -> bool {
        if (len != static_cast<int>(sizeof(*out))) {
            return false;
        }
        memcpy(out, payload.constData(), sizeof(*out));
        return true;
    };

    switch (msg->type) {
    case AP_PACKET_DEV_INFO_RSP: {
        loraDeviceInfo v;
        if (!decodeInto(&v)) return false;
        msg->payload = v;
        return true;
    }
    case AP_PACKET_CH_STATUS_RSP: {
        lora_ap_ch_status_t v;
        if (!decodeInto(&v)) return false;
        msg->payload = v;
        return true;
    }
    case AP_PACKET_CAD_RSP:
    case AP_PACKET_MONITOR_RSP:
    case AP_PACKET_GUARD_RSP: {
        if (len == static_cast<int>(sizeof(lora_ap_stat_t))) {
            lora_ap_stat_t v;
            memcpy(&v, payload.constData(), sizeof(v));
            msg->payload = v;
            return true;
        }
        if (len == static_cast<int>(sizeof(lora_ap_hit_t))) {
            lora_ap_hit_t v;
            memcpy(&v, payload.constData(), sizeof(v));
            msg->payload = v;
            return true;
        }
        return false;
    }
    case AP_PACKET_STOP_RSP:
    case AP_PACKET_CAD_CFG_RSP:
    case AP_PACKET_TASK_FINISHED: {
        lora_ap_stat_t v;
        if (!decodeInto(&v)) return false;
        msg->payload = v;
        return true;
    }
    case AP_PACKET_TX_RSP:
    case AP_PACKET_TX_STOP_RSP: {
        lora_ap_tx_stat_t v;
        if (!decodeInto(&v)) return false;
        msg->payload = v;
        return true;
    }
    default:
        // 未知/无 payload 类型：保留 monostate，由上层决定是否忽略
        return true;
    }
}
