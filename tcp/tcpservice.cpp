#include "tcpservice.h"
#include "tcptransport.h"

#include <QtEndian>
#include <QDebug>
#include <cstring>

namespace {
// MCU→上位机的合法帧长下限 = AP_HEADER(8) + AP_RESULT(3)
constexpr int kHeaderSize  = 8;
constexpr int kResultSize  = 3;
constexpr int kMinFrameLen = kHeaderSize + kResultSize;
// 上限保护：当前最大载荷 284B（HIT 命中帧，data[255]），留足余量防脏数据把缓冲撑爆
constexpr int kMaxFrameLen = 2048;
// MCU 魔数 0x5678 的小端字节
constexpr uchar kMagicByte0 = 0x78;
constexpr uchar kMagicByte1 = 0x56;
} // namespace

TcpService::TcpService(TcpTransport *transport, QObject *parent)
    : IFrameSender(parent)
    , m_transport(transport)
{
    Q_ASSERT(m_transport);

    connect(m_transport, &TcpTransport::clientConnected,
            this, &TcpService::clientConnected);
    connect(m_transport, &TcpTransport::clientDisconnected,
            this, &TcpService::clientDisconnected);
    connect(m_transport, &TcpTransport::clientDisconnected,
            this, &TcpService::onClientDisconnected);
    connect(m_transport, &TcpTransport::listenError,
            this, &TcpService::listenError);
    connect(m_transport, &TcpTransport::dataReceived,
            this, &TcpService::onDataReceived);
}

/* 组帧：AP_HEADER(8B) + payload（上位机→MCU 不带 AP_RESULT 信封）。
 * AP_HEADER: MagicNumber(2, 小端) + Length(2, 整帧长度) + PacketType(4)；
 * PacketType 线位：低字节=type，bit8~23=seq。 */
bool TcpService::sendFrame(ConnectionId id, ap_lora_packet_type_t type,
                           quint16 seq, const QByteArray &payload)
{
    const quint16 magic = 0x1234;   // 上位机 → MCU
    const quint16 len   = static_cast<quint16>(kHeaderSize + payload.size());
    const quint32 ptype = static_cast<quint32>(type)
                        | (static_cast<quint32>(seq) << 8);

    char header[kHeaderSize];
    qToLittleEndian<quint16>(magic, header);
    qToLittleEndian<quint16>(len, header + 2);
    qToLittleEndian<quint32>(ptype, header + 4);

    QByteArray frame;
    frame.reserve(len);
    frame.append(header, kHeaderSize);
    if (!payload.isEmpty()) {
        frame.append(payload);
    }

    return m_transport->sendRaw(id, frame);
}

/* 流式收包：TCP 不保证“一次 readyRead = 一帧”，命中上报又是突发多条，
 * 所以这里按连接缓冲 + 魔数定位 + Length 切帧，处理半包/粘包/噪声。 */
void TcpService::onDataReceived(ConnectionId id, const QByteArray &raw)
{
    QByteArray &buf = m_rxBuf[id];
    buf.append(raw);

    for (;;) {
        // ① 找魔数 0x5678（小端 0x78 0x56）；前面的字节是噪声，直接丢
        int magicPos = -1;
        for (int i = 0; i + 1 < buf.size(); ++i) {
            if (static_cast<uchar>(buf.at(i)) == kMagicByte0
                    && static_cast<uchar>(buf.at(i + 1)) == kMagicByte1) {
                magicPos = i;
                break;
            }
        }
        if (magicPos < 0) {
            // 没有魔数：保留最后 1 字节（可能是魔数的前半），其余丢弃
            if (buf.size() > 1) {
                buf = buf.right(1);
            }
            return;
        }
        if (magicPos > 0) {
            buf.remove(0, magicPos);
        }
        if (buf.size() < kHeaderSize) {
            return;                     // 头还没收全
        }

        // ② 按 Length（整帧字节数）判断是否收全
        const uchar *p = reinterpret_cast<const uchar *>(buf.constData());
        const quint16 len = qFromLittleEndian<quint16>(p + 2);
        if (len < kMinFrameLen || len > kMaxFrameLen) {
            buf.remove(0, 2);           // 长度非法 → 假魔数，跳过重新同步
            continue;
        }
        if (buf.size() < len) {
            return;                     // 半包：等下一次 readyRead
        }

        // ③ 切出完整帧并处理（同一缓冲里可能还有下一帧，继续循环）
        const QByteArray frame = buf.left(len);
        buf.remove(0, len);

        LoraMessage msg;
        msg.connId = id;
        QByteArray payload;
        if (!parseFrame(frame, &msg, &payload)) {
            emit protocolError(id, -1, frame.size());
            continue;
        }
        if (!decodePayload(&msg, payload)) {
            // 打印实际 payload 尺寸与头部字节：固件结构一旦改动，这里能直接看出
            // 是少了尾部扩展字段还是多/少了填充，无需抓包。
            qDebug() << "[DECODE-FAIL] type=" << static_cast<int>(msg.type)
                     << "frame=" << frame.size() << "payload=" << payload.size()
                     << "head=" << payload.left(12).toHex(' ');
            emit protocolError(id, static_cast<int>(msg.type), payload.size());
            continue;
        }
        emit messageReceived(id, msg);
    }
}

void TcpService::onClientDisconnected(ConnectionId id)
{
    m_rxBuf.remove(id);   // 断连即丢弃残留半包，避免重连后串帧
}

/* 拆帧：校验魔数/长度，剥离 AP_HEADER(8B) + ap_result_t(3B)。
 * 入参必须是已按 Length 切好的完整帧。 */
bool TcpService::parseFrame(const QByteArray &frame, LoraMessage *msg,
                            QByteArray *payload)
{
    if (frame.size() < kMinFrameLen) {
        return false;
    }

    const uchar *p = reinterpret_cast<const uchar *>(frame.constData());
    if (qFromLittleEndian<quint16>(p) != 0x5678) {
        return false;
    }
    if (qFromLittleEndian<quint16>(p + 2) != frame.size()) {
        return false;
    }

    const quint32 rawPtype = qFromLittleEndian<quint32>(p + 4);
    msg->type      = static_cast<ap_lora_packet_type_t>(rawPtype & 0xFF);
    msg->seq       = static_cast<quint16>((rawPtype >> 8) & 0xFFFF);
    msg->isOk      = p[8] != 0;
    msg->mcuId     = p[9];
    msg->errorCode = p[10];
    *payload       = frame.mid(kMinFrameLen);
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