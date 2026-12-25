#include "loradevice.h"

LoraDevice::LoraDevice(ConnectionId connId, QObject *parent)
    : QObject(parent)
    , m_connId(connId)
{
}

void LoraDevice::setInfo(const loraDeviceInfo &info)
{
    const bool wasBound = isBound();
    const DeviceId oldId = m_deviceId;

    m_info = info;
    m_deviceId = info.mcuId;

    if (!wasBound || oldId != m_deviceId) {
        emit bound(m_deviceId);
    }
    emit infoChanged();
}

/* ============================ 状态维护 ============================ */

quint16 LoraDevice::allocateSeq()
{
    for (int i = 0; i < 65535; ++i) {
        m_nextSeq = static_cast<quint16>(m_nextSeq + 1);
        if (m_nextSeq == 0) {
            continue;
        }
        if (!isSeqInUse(m_nextSeq)) {
            return m_nextSeq;
        }
    }
    return 0;
}

bool LoraDevice::isSeqInUse(quint16 seq) const
{
    if (m_pending.contains(seq)) {
        return true;
    }
    for (auto it = m_chips.constBegin(); it != m_chips.constEnd(); ++it) {
        if (it->running && it->activeSeq == seq) {
            return true;
        }
    }
    return false;
}

void LoraDevice::addPending(quint16 seq, std::function<void(const LoraMessage &)> handler)
{
    m_pending.insert(seq, PendingAck{
        std::move(handler),
        QDateTime::currentMSecsSinceEpoch()
    });
}

void LoraDevice::removePending(quint16 seq)
{
    m_pending.remove(seq);
}

void LoraDevice::beginTask(quint8 chip, quint16 seq, ap_lora_packet_type_t type)
{
    // 同芯片新任务抢占旧任务
    auto old = m_chips.find(chip);
    if (old != m_chips.end() && old->running) {
        m_pending.remove(old->activeSeq);
        emit chipTaskAborted(m_deviceId, chip,
                             static_cast<int>(old->reqType), 1);
    }

    ChipRuntime rt;
    rt.running = true;
    rt.activeSeq = seq;
    rt.reqType = type;
    rt.startedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_chips.insert(chip, rt);
}

void LoraDevice::rollbackTask(quint8 chip, quint16 seq)
{
    m_pending.remove(seq);

    auto it = m_chips.find(chip);
    if (it != m_chips.end() && it->activeSeq == seq) {
        m_chips.erase(it);
    }
}

void LoraDevice::beginStop(quint8 chip, quint16 seq, ap_lora_packet_type_t type)
{
    const quint16 oldSeq = m_chips.value(chip).activeSeq;

    addPending(seq, [this, chip, oldSeq, type](const LoraMessage &msg) {
        if (oldSeq != 0) {
            m_pending.remove(oldSeq);
        }

        auto it = m_chips.find(chip);
        if (it == m_chips.end()) {
            return;
        }
        const int reqType = static_cast<int>(it->reqType);
        m_chips.erase(it);

        if (type == AP_PACKET_STOP_REQ) {
            if (msg.isOk) {
                if (auto *p = std::get_if<lora_ap_stat_t>(&msg.payload)) {
                    emit chipTaskFinished(m_deviceId, chip, *p);
                }
            } else {
                emit chipTaskAborted(m_deviceId, chip, reqType, msg.errorCode);
            }
        } else {
            if (!msg.isOk) {
                emit chipTaskAborted(m_deviceId, chip, reqType, msg.errorCode);
            }
        }
    });
}

/* ============================ 上报归属 ============================ */

bool LoraDevice::onAck(const LoraMessage &msg)
{
    auto it = m_pending.find(msg.seq);
    if (it == m_pending.end()) {
        return false;
    }

    auto cb = it.value().handler;
    m_pending.erase(it);

    // 任务 ACK 失败：清芯片并上报异常（停止请求的 seq 不在芯片里，不会误伤）
    if (!msg.isOk) {
        for (auto c = m_chips.begin(); c != m_chips.end(); ++c) {
            if (c->running && c->activeSeq == msg.seq) {
                emit chipTaskAborted(m_deviceId, c.key(),
                                     static_cast<int>(c->reqType), msg.errorCode);
                m_chips.erase(c);
                break;
            }
        }
    }

    if (cb) {
        cb(msg);
    }
    return true;
}

void LoraDevice::onHit(quint16 seq, const lora_ap_hit_t &hit)
{
    auto it = m_chips.find(hit.chip);
    if (it == m_chips.end() || !it->running || it->activeSeq != seq) {
        return;
    }
    emit chipHit(m_deviceId, hit.chip, hit);
}

void LoraDevice::onTaskFinished(quint16 seq, const lora_ap_stat_t &stat)
{
    auto it = m_chips.find(stat.chip);
    if (it == m_chips.end() || it->activeSeq != seq) {
        return;
    }

    m_pending.remove(it->activeSeq);
    m_chips.erase(it);

    if (stat.result == 0) {
        emit chipTaskFinished(m_deviceId, stat.chip, stat);
    } else {
        emit chipTaskAborted(m_deviceId, stat.chip, -1, stat.err_code);
    }
}

void LoraDevice::onTxTimeout(quint16 seq, const lora_ap_tx_stat_t &stat)
{
    auto it = m_chips.find(stat.chip);
    if (it == m_chips.end() || it->activeSeq != seq) {
        return;
    }

    const int reqType = static_cast<int>(it->reqType);
    m_chips.erase(it);
    emit chipTaskAborted(m_deviceId, stat.chip, reqType, 2);
}

void LoraDevice::abortAll(const QString &reason)
{
    Q_UNUSED(reason);

    m_pending.clear();
    for (auto it = m_chips.begin(); it != m_chips.end(); ++it) {
        if (it->running) {
            emit chipTaskAborted(m_deviceId, it.key(),
                                 static_cast<int>(it->reqType), 3);
        }
    }
    m_chips.clear();
}

/* 过期 pending 合成一条失败应答调用原回调（errorCode=2 与 AP_RESULT 码表"超时"一致）；
 * 若过期 seq 是任务请求（芯片运行态 activeSeq），同步上报芯片任务异常并清芯片运行态，
 * 避免"已中止任务"继续消费命中/结束上报。停止请求的 seq 不在芯片表，其回调收到
 * 失败应答会自行清芯片并上报（beginStop 的 !msg.isOk 分支），不会误伤。 */
void LoraDevice::sweepPendingTimeouts(qint64 nowMs, qint64 timeoutMs)
{
    QList<quint16> expired;
    for (auto it = m_pending.constBegin(); it != m_pending.constEnd(); ++it) {
        if (nowMs - it->createdAtMs > timeoutMs) {
            expired.append(it.key());
        }
    }

    for (const quint16 seq : expired) {
        auto it = m_pending.find(seq);
        if (it == m_pending.end()) {
            continue;   // 前面回调重入时已被清理（如停止回调顺带清了旧任务 pending）
        }
        const PendingAck pending = it.value();
        m_pending.erase(it);

        LoraMessage fake;
        fake.seq = seq;
        fake.isOk = false;
        fake.errorCode = 2;
        if (pending.handler) {
            pending.handler(fake);
        }

        for (auto c = m_chips.begin(); c != m_chips.end(); ++c) {
            if (c->running && c->activeSeq == seq) {
                emit chipTaskAborted(m_deviceId, c.key(),
                                     static_cast<int>(c->reqType), 2);
                m_chips.erase(c);
                break;
            }
        }
    }
}
