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

bool DeviceService::queryDeviceInfo(LoraDevice *dev,
                                    std::function<void(bool, int,
                                                       const loraDeviceInfo &)> cb)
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

    if (!m_sender->sendFrame(dev->connectionId(), AP_PACKET_DEV_INFO_REQ,
                             seq, QByteArray())) {
        dev->removePending(seq);
        return false;
    }
    return true;
}

bool DeviceService::queryChStatus(LoraDevice *dev,
                                  std::function<void(bool, int,
                                                     const lora_ap_ch_status_t &)> cb)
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

    if (!m_sender->sendFrame(dev->connectionId(), AP_PACKET_CH_STATUS_REQ,
                             seq, QByteArray())) {
        dev->removePending(seq);
        return false;
    }
    return true;
}

bool DeviceService::sendTask(LoraDevice *dev, ap_lora_packet_type_t type,
                             quint8 chip, const void *payload, int len,
                             std::function<void(bool, int)> cb)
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

    if (!m_sender->sendFrame(dev->connectionId(), type, seq,
                             toBytes(payload, len))) {
        dev->removePending(seq);
        dev->rollbackTask(chip, seq);
        return false;
    }
    return true;
}

bool DeviceService::startCad(LoraDevice *dev, quint8 chip,
                             const lora_ap_cad_req_t &req,
                             std::function<void(bool, int)> cb)
{
    return sendTask(dev, AP_PACKET_CAD_REQ, chip, &req, sizeof(req), std::move(cb));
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
        const int sfCnt = qMin(g.sf.size(), static_cast<int>(LORA_DYN_MAX_SF));
        wire.cfg.group[i].n_sf = static_cast<quint8>(sfCnt);
        for (int j = 0; j < sfCnt; ++j) {
            wire.cfg.group[i].sf[j] = g.sf.at(j);
        }
    }

    return startCad(dev, wire.chip, wire, std::move(cb));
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

bool DeviceService::sendStop(LoraDevice *dev, ap_lora_packet_type_t type, quint8 chip)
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

    if (!m_sender->sendFrame(dev->connectionId(), type, seq,
                             toBytes(&req, sizeof(req)))) {
        dev->removePending(seq);
        return false;
    }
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
