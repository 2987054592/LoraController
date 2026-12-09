#include "loraservice.h"

LoraService::LoraService(QObject *parent)
    : QObject(parent)
    , m_transport(TcpTransportInstance())   // 单例：传输资源唯一
{
    // 桥接底层：连接/断开/数据/错误 → 翻译成对外事件
    connect(m_transport, &TcpTransport::clientConnected,
            this, &LoraService::onClientConnected);
    connect(m_transport, &TcpTransport::clientDisconnected,
            this, &LoraService::onClientDisconnected);
    connect(m_transport, &TcpTransport::dataReceived,
            this, &LoraService::onDataReceived);
    connect(m_transport, &TcpTransport::listenError,
            this, &LoraService::listenError);
    connect(m_transport, &TcpTransport::deviceRebound,
            this, &LoraService::deviceBound);

    // ---- 应答注册表：type → 处理函数。新增应答类型只在此注册 + 加处理函数 ----
    registerHandler(AP_PACKET_DEV_INFO_RSP, [this](const loraDeviceStruct &d, const PendingFrame &f) {
        return handleDevInfoRsp(d, f);
    });
}

void LoraService::registerHandler(ap_lora_packet_type_t type, RspHandler handler)
{
    m_handlers.insert(type, std::move(handler));
}

/* ============ 会话能力（转发给 transport，上层不需要知道传输细节） ============ */

bool LoraService::startListen(quint16 port)
{
    return m_transport->startListen(port);
}

void LoraService::stopListen()
{
    m_transport->stopListen();
}

bool LoraService::isListening() const
{
    return m_transport->isListening();
}

int LoraService::clientCount() const
{
    return m_transport->clientCount();
}

QList<loraDeviceStruct> LoraService::devices() const
{
    return m_transport->devices();
}

/* ============================ 握手链路 ============================ */

/* 握手第一步：设备上线 → 广播上线 + 自动下发带绑定的设备信息查询 */
void LoraService::onClientConnected(const loraDeviceStruct &device)
{
    emit clientConnected(device);
    // 自动握手：登记待绑定（应答后换绑真实 ID），不发回调（唯一登记入口）
    m_bindPending.insert(device.id);
    sendPacket(device, AP_PACKET_DEV_INFO_REQ, nullptr, 0, allocSeq());
}

/* 设备断开：清掉该设备的挂起回调、芯片运行态与待绑定状态后转发断开事件 */
void LoraService::onClientDisconnected(const loraDeviceStruct &device)
{
    // 移除该设备所有挂起的通用回调（设备没了, 应答永远不会来, 防悬挂）
    for (auto it = m_pendingResultCbs.begin(); it != m_pendingResultCbs.end();) {
        if (it.value().device.id == device.id)
            it = m_pendingResultCbs.erase(it);
        else
            ++it;
    }

    // 清掉该设备所有芯片运行态，避免任务永远停在 running
    for (auto it = m_chipStates.begin(); it != m_chipStates.end();) {
        if ((it.key() >> 8) == device.id)
            it = m_chipStates.erase(it);
        else
            ++it;
    }

    m_bindPending.remove(device.id);
    emit clientDisconnected(device);
}

/* 统一收包入口：
 * ① seq 命中 pending → ACK，一次性回调；
 * ② 带 seq 的任务上报 → 命中 / TASK_FINISHED / TX 超时，按芯片 activeSeq 归属；
 * ③ 其余 → 按 type 查注册表；未消费则原样透传业务数据。 */
void LoraService::onDataReceived(const loraDeviceStruct &device, const QByteArray &raw)
{
    PendingFrame frame;
    if (!parseFrame(raw, &frame)) {
        emit dataArrived(device, raw);
        return;
    }

    const quint32 key = seqKey(device.id, frame.seq);

    // ① ACK：固件保证同 seq 的 ACK 先于本任务任何上报
    if (frame.seq != 0 && consumePendingCallback(key, frame))
        return;

    // ② 任务上报：命中 / 结束 / TX 超时
    if (frame.seq != 0) {
        if ((frame.type == AP_PACKET_CAD_RSP
             || frame.type == AP_PACKET_MONITOR_RSP
             || frame.type == AP_PACKET_GUARD_RSP)
            && frame.payloadLen == static_cast<int>(sizeof(lora_ap_hit_t))) {
            lora_ap_hit_t hit;
            memcpy(&hit, frame.payload, sizeof(hit));
            const quint32 ck = chipKey(device.id, hit.chip);
            auto it = m_chipStates.find(ck);
            if (it != m_chipStates.end() && it->running
                && it->activeSeq == frame.seq) {
                emit chipHit(device, hit.chip, hit);
            }
            return;   // 旧任务残留命中直接丢弃
        }

        if (frame.type == AP_PACKET_TASK_FINISHED
            && frame.payloadLen == static_cast<int>(sizeof(lora_ap_stat_t))) {
            lora_ap_stat_t stat;
            memcpy(&stat, frame.payload, sizeof(stat));
            const quint32 ck = chipKey(device.id, stat.chip);
            auto it = m_chipStates.find(ck);
            if (it != m_chipStates.end() && it->activeSeq == frame.seq) {
                m_pendingResultCbs.remove(seqKey(device.id, it->activeSeq));
                m_chipStates.erase(it);
                if (frame.isOk) {
                    emit chipTaskFinished(device, stat.chip, stat);
                } else {
                    emit chipTaskAborted(device, stat.chip, -1, stat.err_code);
                }
                return;
            }
        }

        if (frame.type == AP_PACKET_TX_STOP_RSP
            && frame.payloadLen == static_cast<int>(sizeof(lora_ap_tx_stat_t))) {
            lora_ap_tx_stat_t st;
            memcpy(&st, frame.payload, sizeof(st));
            const quint32 ck = chipKey(device.id, st.chip);
            auto it = m_chipStates.find(ck);
            if (it != m_chipStates.end() && it->activeSeq == frame.seq) {
                const int reqType = static_cast<int>(it->reqType);
                m_chipStates.erase(it);
                emit chipTaskAborted(device, st.chip, reqType, 2);
                return;
            }
        }
    }

    // ③ 普通应答 / 握手 / 业务透传
    auto it = m_handlers.find(frame.type);
    if (it != m_handlers.end() && it.value()(device, frame))
        return;   // 已消费（握手类已内部处理，不再进业务流）

    emit dataArrived(device, raw);
}

/* 应答到达时按 (device, seq) 认领挂起的 ACK 回调：
 * 命中 → 触发并移除(一次性) → true。
 * 前提：固件保证 ACK 先于本任务任何上报。 */
bool LoraService::consumePendingCallback(quint32 key, const PendingFrame &frame)
{
    auto it = m_pendingResultCbs.find(key);
    if (it == m_pendingResultCbs.end())
        return false;
    auto cb = it.value().handler;
    m_pendingResultCbs.erase(it);   // 进入即删除，后续同 seq 上报不再走回调
    if (cb)
        cb(frame);   // 模板闭包内部已按各自 T 从 frame 解码成 Result<T>
    return true;
}

/* ============================ key / seq ============================ */

quint32 LoraService::seqKey(quint8 deviceId, quint16 seq)
{
    return (static_cast<quint32>(deviceId) << 16) | seq;
}

quint32 LoraService::chipKey(quint8 deviceId, quint8 chip)
{
    return (static_cast<quint32>(deviceId) << 8) | chip;
}

/* 请求序号分配：跳过 pending 与所有芯片 activeSeq，避免 16 位回绕后串任务 */
quint16 LoraService::allocSeq()
{
    for (int i = 0; i < 65535; ++i) {
        m_nextSeq = static_cast<quint16>(m_nextSeq + 1);
        if (m_nextSeq == 0)
            continue;
        if (!isSeqInUse(m_nextSeq))
            return m_nextSeq;
    }
    return 0;
}

bool LoraService::isSeqInUse(quint16 seq) const
{
    for (auto it = m_pendingResultCbs.constBegin();
         it != m_pendingResultCbs.constEnd(); ++it) {
        if ((it.key() & 0xFFFF) == seq)
            return true;
    }

    for (auto it = m_chipStates.constBegin();
         it != m_chipStates.constEnd(); ++it) {
        if (it->running && it->activeSeq == seq)
            return true;
    }
    return false;
}

/* 停止某颗芯片的任务：STOP 使用自己的 seq，通过回调捕获 chip/oldSeq 收尾 */
bool LoraService::stopChip(const loraDeviceStruct &device, quint8 chip)
{
    const quint32 ck = chipKey(device.id, chip);
    const quint16 oldSeq = m_chipStates.value(ck).activeSeq;

    lora_ap_stop_req_t req {};
    req.chip = chip;

    return sendQuery<lora_ap_stat_t>(
        device, AP_PACKET_STOP_REQ, &req, sizeof(req),
        [this, device, chip, ck, oldSeq](const Result<lora_ap_stat_t> &res) {
            if (oldSeq != 0)
                m_pendingResultCbs.remove(seqKey(device.id, oldSeq));

            auto it = m_chipStates.find(ck);
            if (it == m_chipStates.end())
                return;

            const int reqType = static_cast<int>(it->reqType);
            m_chipStates.erase(it);

            if (res.isOk) {
                emit chipTaskFinished(device, chip, res.data);
            } else {
                emit chipTaskAborted(device, chip, reqType, res.errorCode);
            }
        });
}

/* DEV_INFO_RSP 处理器：只处理握手换绑/信号兜底。
 * 主动查询的回调已在 onDataReceived 按 seq 消费掉, 不会走到这里。 */
bool LoraService::handleDevInfoRsp(const loraDeviceStruct &device, const PendingFrame &frame)
{
    // 拆帧/成功位校验不过 → 未消费, 交主流程透传业务流
    Result<loraDeviceInfo> info;
    if (!decodeResult(frame, &info) || !info.isOk)
        return false;

    // 3) 只有"刚连接"的自动握手才绑 ID；上位机云从信号路径拿资料、不绑 ID
    if (!m_bindPending.contains(device.id)) {
        emit deviceInfoReceived(device, info.data);
        return true;
    }
    m_bindPending.remove(device.id);

    // 自动握手：换绑 device(临时编号) → device(真实 MCU ID)
    loraDeviceStruct real = device;
    real.id = info.data.mcuId;
    if (m_transport->rebindDevice(device, real)) {
        // 绑定完成：资料以真实 ID 上报
        emit deviceInfoReceived(real, info.data);
        return true;
    }
    // 换绑失败(真实 ID 已占用): 退回查询语义, 资料照发, ID 维持临时编号
    emit deviceInfoReceived(device, info.data);
    return true;
}

/* ============================ 组帧 / 拆帧 ============================ */

/* 组帧主干：只负责拼 AP_HEADER + payload，payload 可空（长度 0 的命令帧）。
 * PacketType 线位: 低字节=type, 高2字节=seq(小端), 与 MCU 端 LoraStruct.h 对位:
 *   上位机组包: PacketType = type | (seq << 8); 持续上报 seq=0 */
bool LoraService::sendPacket(const loraDeviceStruct &device, ap_lora_packet_type_t type,
                             const void *payload, int payloadLen, quint16 seq)
{
    // AP_HEADER: MagicNumber(2) + Length(2) + PacketType(4) = 8B
    quint16 magic = 0x1234;                          // 上位机 → MCU
    quint16 len   = static_cast<quint16>(8 + payloadLen);
    quint32 ptype = static_cast<quint32>(type) | (static_cast<quint32>(seq) << 8);

    QByteArray frame;
    frame.reserve(len);
    frame.append(reinterpret_cast<const char*>(&magic), 2);
    frame.append(reinterpret_cast<const char*>(&len), 2);
    frame.append(reinterpret_cast<const char*>(&ptype), 4);
    if (payload && payloadLen > 0)
        frame.append(reinterpret_cast<const char*>(payload), payloadLen);

    return m_transport->sendRaw(device, frame);
}

/* 查询设备信息：纯命令，无 payload。
 * 传 cb → 走通用 sendQuery 通道，应答一到 => Result<loraDeviceInfo> 一次性回调；
 * 不传 cb → 保持信号路径。自动握手走 onClientConnected 内部登记，不经过这里 */
bool LoraService::queryDeviceInfo(const loraDeviceStruct &device,
                                  std::function<void(const Result<loraDeviceInfo> &)> cb)
{
    return sendQuery<loraDeviceInfo>(device, AP_PACKET_DEV_INFO_REQ,
                                     nullptr, 0, std::move(cb));
}

/* 拆帧主干：校验 MCU 魔数并剥离 AP_HEADER(8B) + ap_result_t(3B)，
 * 一次性产出 PendingFrame；成功返回 true
 * PacketType 拆解: 低字节=type, 高2字节=seq(持续上报恒0) */
bool LoraService::parseFrame(const QByteArray &raw, PendingFrame *frame)
{
    if (raw.size() < 8 + 3)
        return false;

    const uchar *p = reinterpret_cast<const uchar*>(raw.constData());
    if (*(const quint16*)p != 0x5678)                // MCU 魔数
        return false;

    const quint32 rawPtype = *(const quint32*)(p + 4);
    frame->type           = static_cast<ap_lora_packet_type_t>(rawPtype & 0xFF);
    frame->seq            = static_cast<quint16>((rawPtype >> 8) & 0xFFFF);
    frame->isOk           = p[8];   // ap_result_t.success
    frame->mcuId          = p[9];   // ap_result_t.mcu0
    frame->errorCode      = p[10];  // ap_result_t.errorCode
    frame->payload        = p + 11; // payload 起点
    frame->payloadLen     = raw.size() - 11;
    return true;
}