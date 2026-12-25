#include "deviceservice.h"
#include "loradevice.h"

namespace {

template<typename T>
Result<T> toResult(const LoraMessage &msg)
{
    Result<T> res;
    res.type      = msg.type;
    res.isOk      = msg.isOk ? 1 : 0;
    res.mcuId     = msg.mcuId;
    res.errorCode = msg.errorCode;
    if (auto *p = std::get_if<T>(&msg.payload)) {
        res.data = *p;
    }
    return res;
}

QByteArray toBytes(const void *payload, int len)
{
    if (!payload || len <= 0) {
        return QByteArray();
    }
    return QByteArray(static_cast<const char *>(payload), len);
}

} // namespace

DeviceService::DeviceService(IFrameSender *sender, QObject *parent)
    : QObject(parent)
    , m_sender(sender)
{
    Q_ASSERT(m_sender);
}

void DeviceService::sendFrameAsync(ConnectionId id, ap_lora_packet_type_t type,
                                   quint16 seq, const QByteArray &payload,
                                   std::function<void(bool)> done)
{
    // 接口即 QObject：以 m_sender 为上下文 queued 投递。投递目标线程亲和由
    // m_sender（TcpService，阶段三已迁入 T1-Net）决定：每次下发排队到 T1 事件循环，
    // 组帧与 sendRaw 写 socket 都在 T1 执行，发送与收包/拆包同属 T1，天然串行。
    // sendFrame 是否真写进 TCP 要到投递执行时才确定，是异步事实：
    // 结果以 this（本对象所在线程）为上下文回投，准确地落回发送发起线程。
    // done 为空则完全等同原行为，失败由断开/ACK 超时清扫兜底。
    QMetaObject::invokeMethod(m_sender,
        [this, id, type, seq, payload, done = std::move(done)]() {
            const bool sent = m_sender->sendFrame(id, type, seq, payload);
            if (done) {
                QMetaObject::invokeMethod(this,
                    [done, sent]() { done(sent); },
                    Qt::QueuedConnection);
            }
        },
        Qt::QueuedConnection);
}

bool DeviceService::queryDeviceInfo(LoraDevice *dev,
                                    std::function<void(bool, int,
                                                       const loraDeviceInfo &)> cb,
                                    std::function<void(bool)> sent)
{
    if (!dev) {
        return false;
    }

    const quint16 seq = dev->allocateSeq();
    if (seq == 0) {
        return false;
    }

    dev->addPending(seq, [dev, cb](const LoraMessage &msg) {
        const Result<loraDeviceInfo> res = toResult<loraDeviceInfo>(msg);
        if (res.isOk) {
            dev->setInfo(res.data);
        }
        if (cb) {
            cb(res.isOk != 0, res.errorCode, res.data);
        }
    });

    sendFrameAsync(dev->connectionId(), AP_PACKET_DEV_INFO_REQ, seq, QByteArray(),
                   std::move(sent));
    return true;
}

bool DeviceService::queryChStatus(LoraDevice *dev,
                                  std::function<void(bool, int,
                                                     const lora_ap_ch_status_t &)> cb,
                                  std::function<void(bool)> sent)
{
    if (!dev) {
        return false;
    }

    const quint16 seq = dev->allocateSeq();
    if (seq == 0) {
        return false;
    }

    dev->addPending(seq, [cb](const LoraMessage &msg) {
        const Result<lora_ap_ch_status_t> res = toResult<lora_ap_ch_status_t>(msg);
        if (cb) {
            cb(res.isOk != 0, res.errorCode, res.data);
        }
    });

    sendFrameAsync(dev->connectionId(), AP_PACKET_CH_STATUS_REQ, seq, QByteArray(),
                   std::move(sent));
    return true;
}

bool DeviceService::sendTask(LoraDevice *dev, ap_lora_packet_type_t type,
                             quint8 chip, const void *payload, int len,
                             std::function<void(bool, int)> cb,
                             std::function<void(bool)> sent)
{
    if (!dev) {
        return false;
    }

    const quint16 seq = dev->allocateSeq();
    if (seq == 0) {
        return false;
    }

    dev->beginTask(chip, seq, type);
    dev->addPending(seq, [cb](const LoraMessage &msg) {
        if (cb) {
            cb(msg.isOk, msg.errorCode);
        }
    });

    sendFrameAsync(dev->connectionId(), type, seq, toBytes(payload, len),
                   std::move(sent));
    return true;
}


/* 领域请求 → wire 结构：只做字段搬运，派生量留 0 由固件重算。 */
bool DeviceService::startScan(LoraDevice *dev, const ScanRequest &req,
                              std::function<void(bool, int)> cb)
{
    lora_ap_cad_req_t wire {};
    wire.chip = req.chip;
    wire.cfg.freq_start = req.freqStartHz;
    wire.cfg.freq_stop  = req.freqStopHz;
    wire.cfg.freq_step  = req.freqStepHz;
    wire.cfg.exec_times = req.execTimes;

    const int groupCnt = qMin(req.groups.size(), static_cast<int>(LORA_DYN_MAX_GROUP));
    wire.cfg.n_group = static_cast<quint8>(groupCnt);
    for (int i = 0; i < groupCnt; ++i) {
        const ScanBwGroup &g = req.groups.at(i);
        wire.cfg.group[i].bw = g.bw;
        wire.cfg.group[i].freq_step = g.stepHz;   // 每组独立步进；0 = 固件回退全局 freq_step
        const int sfCnt = qMin(g.sf.size(), static_cast<int>(LORA_DYN_MAX_SF));
        wire.cfg.group[i].n_sf = static_cast<quint8>(sfCnt);
        for (int j = 0; j < sfCnt; ++j) {
            wire.cfg.group[i].sf[j] = g.sf.at(j);
        }
    }
    return sendTask(dev, AP_PACKET_CAD_REQ, wire.chip, &wire, sizeof(wire), std::move(cb));
}

bool DeviceService::startMonitor(LoraDevice *dev, quint8 chip,
                                 const lora_ap_mg_req_t &req,
                                 std::function<void(bool, int)> cb)
{
    return sendTask(dev, AP_PACKET_MONITOR_REQ, chip, &req, sizeof(req), std::move(cb));
}

bool DeviceService::startGuard(LoraDevice *dev, quint8 chip,
                               const lora_ap_mg_req_t &req,
                               std::function<void(bool, int)> cb)
{
    return sendTask(dev, AP_PACKET_GUARD_REQ, chip, &req, sizeof(req), std::move(cb));
}

bool DeviceService::startTx(LoraDevice *dev, quint8 chip,
                            const lora_ap_tx_req_t &req,
                            std::function<void(bool, int)> cb)
{
    return sendTask(dev, AP_PACKET_TX_REQ, chip, &req, sizeof(req), std::move(cb));
}

bool DeviceService::sendStop(LoraDevice *dev, ap_lora_packet_type_t type, quint8 chip,
                             std::function<void(bool)> sent)
{
    if (!dev) {
        return false;
    }

    const quint16 seq = dev->allocateSeq();
    if (seq == 0) {
        return false;
    }

    dev->beginStop(chip, seq, type);

    lora_ap_stop_req_t req {};
    req.chip = chip;

    sendFrameAsync(dev->connectionId(), type, seq, toBytes(&req, sizeof(req)),
                   std::move(sent));
    return true;
}

bool DeviceService::stopChip(LoraDevice *dev, quint8 chip)
{
    return sendStop(dev, AP_PACKET_STOP_REQ, chip);
}

bool DeviceService::stopTx(LoraDevice *dev, quint8 chip)
{
    return sendStop(dev, AP_PACKET_TX_STOP_REQ, chip);
}