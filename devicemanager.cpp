#include "devicemanager.h"
#include "loradevice.h"
#include "deviceservice.h"
#include "tcpservice.h"

#include <cstring>
#include <QDateTime>
#include <QDebug>
#include <QTimer>

namespace {

constexpr qint64 kPendingAckTimeoutMs = 3000;   // ACK 等待窗口：3s 无应答即视为不响应

} // namespace

DeviceManager::DeviceManager(TcpService *service, QObject *parent)
    : QObject(parent)
    , m_service(service)
    , m_deviceService(new DeviceService(service, this))
{
    Q_ASSERT(m_service);

    connect(m_service, &TcpService::clientConnected,
            this, &DeviceManager::onClientConnected);
    connect(m_service, &TcpService::clientDisconnected,
            this, &DeviceManager::onClientDisconnected);
    connect(m_service, &TcpService::messageReceived,
            this, &DeviceManager::onMessageReceived);

    // 解码/拆帧失败此前无人监听，命中帧尺寸对不上时会静默丢弃，无法定位。
    connect(m_service, &TcpService::protocolError, this,
            [](ConnectionId id, int type, int payloadLen) {
                qDebug() << "[PROTO-ERR] conn=" << id << "type=" << type
                         << "payload=" << payloadLen
                         << "（帧长或 payload 尺寸与协议结构不符）";
            });

    // ACK 超时兜底：pending 只靠 onAck 一次性匹配清理，设备"在线但不响应"
    // 时 seq 会被永久占用（queryDeviceInfo 回调永不触发、seq 逐渐耗尽）。
    m_ackTimer = new QTimer(this);
    m_ackTimer->setInterval(1000);
    connect(m_ackTimer, &QTimer::timeout, this, &DeviceManager::onAckTimeoutSweep);
    m_ackTimer->start();
}

QList<LoraDevice *> DeviceManager::devices() const
{
    return m_byDeviceId.values();
}

LoraDevice *DeviceManager::device(DeviceId id) const
{
    return m_byDeviceId.value(id, nullptr);
}

LoraDevice *DeviceManager::deviceByConnection(ConnectionId id) const
{
    return m_byConnection.value(id, nullptr);
}

/* ============================ 连接 / 断开 ============================ */

void DeviceManager::onClientConnected(ConnectionId id, const QString &peer)
{
    Q_UNUSED(peer);

    // 握手前先按 ConnectionId 建设备；拿到 mcuId 后补上 DeviceId
    auto *dev = new LoraDevice(id, this);
    m_byConnection.insert(id, dev);

    connect(dev, &LoraDevice::bound, this, [this, dev](DeviceId) {
        onDeviceBound(dev);
    });
    connect(dev, &LoraDevice::infoChanged, this, [this, dev] {
        if (dev->isBound()) {
            emit deviceInfoChanged(dev->deviceId());
        }
    });
    connect(dev, &LoraDevice::chipHit,
            this, &DeviceManager::chipHit);
    connect(dev, &LoraDevice::chipTaskFinished,
            this, &DeviceManager::chipTaskFinished);
    connect(dev, &LoraDevice::chipTaskAborted,
            this, &DeviceManager::chipTaskAborted);

    // 连接后自动握手
    m_deviceService->queryDeviceInfo(dev, nullptr);
}

void DeviceManager::onClientDisconnected(ConnectionId id)
{
    LoraDevice *dev = m_byConnection.take(id);
    if (!dev) {
        return;
    }

    const DeviceId deviceId = dev->deviceId();
    for (auto it = m_byDeviceId.begin(); it != m_byDeviceId.end();) {
        if (it.value() == dev) {
            it = m_byDeviceId.erase(it);
        } else {
            ++it;
        }
    }

    dev->abortAll(QStringLiteral("连接断开"));

    if (deviceId != 0) {
        emit deviceRemoved(deviceId);
    }
    dev->deleteLater();
}

/* ============================ 收包路由 ============================ */

void DeviceManager::onMessageReceived(ConnectionId id, const LoraMessage &msg)
{
    LoraDevice *dev = m_byConnection.value(id, nullptr);
    if (!dev) {
        return;
    }

    if (auto *hit = std::get_if<lora_ap_hit_t>(&msg.payload)) {
        dev->onHit(msg.seq, *hit);
        return;
    }

    if (msg.type == AP_PACKET_TASK_FINISHED) {
        if (auto *stat = std::get_if<lora_ap_stat_t>(&msg.payload)) {
            dev->onTaskFinished(msg.seq, *stat);
        }
        return;
    }

    if (msg.type == AP_PACKET_TX_STOP_RSP) {
        if (auto *st = std::get_if<lora_ap_tx_stat_t>(&msg.payload)) {
            if (!dev->onAck(msg)) {
                dev->onTxTimeout(msg.seq, *st);
            }
        }
        return;
    }

    dev->onAck(msg);
}

void DeviceManager::onAckTimeoutSweep()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = m_byConnection.constBegin(); it != m_byConnection.constEnd(); ++it) {
        if (LoraDevice *dev = it.value()) {
            dev->sweepPendingTimeouts(now, kPendingAckTimeoutMs);
        }
    }
}

/* ============================ 绑定 / 换绑 ============================ */

void DeviceManager::onDeviceBound(LoraDevice *dev)
{
    const DeviceId id = dev->deviceId();
    if (id == 0) {
        return;
    }

    for (auto it = m_byDeviceId.begin(); it != m_byDeviceId.end();) {
        if (it.value() == dev) {
            it = m_byDeviceId.erase(it);
        } else {
            ++it;
        }
    }

    const bool isNew = !m_byDeviceId.contains(id);
    m_byDeviceId.insert(id, dev);

    if (isNew) {
        emit deviceAdded(id);
    }
    emit deviceBound(id);
    emit deviceInfoChanged(id);
}

/* ============================ 用例门面 ============================ */

bool DeviceManager::queryDeviceInfo(DeviceId id,
                                    std::function<void(bool, int,
                                                       const loraDeviceInfo &)> cb)
{
    LoraDevice *dev = device(id);
    return dev && m_deviceService->queryDeviceInfo(dev, std::move(cb));
}

bool DeviceManager::queryChStatus(DeviceId id,
                                  std::function<void(bool, int,
                                                     const lora_ap_ch_status_t &)> cb,
                                  std::function<void(bool)> sentDone)
{
    LoraDevice *dev = device(id);
    return dev && m_deviceService->queryChStatus(dev, std::move(cb), std::move(sentDone));
}

bool DeviceManager::startScan(DeviceId id, const ScanRequest &req,
                              std::function<void(bool, int)> cb)
{
    LoraDevice *dev = device(id);
    return dev && m_deviceService->startScan(dev, req, std::move(cb));
}

bool DeviceManager::startMonitor(DeviceId id, quint8 chip,
                                 const lora_ap_mg_req_t &req,
                                 std::function<void(bool, int)> cb)
{
    LoraDevice *dev = device(id);
    return dev && m_deviceService->startMonitor(dev, chip, req, std::move(cb));
}

bool DeviceManager::startGuard(DeviceId id, quint8 chip,
                               const lora_ap_mg_req_t &req,
                               std::function<void(bool, int)> cb)
{
    LoraDevice *dev = device(id);
    return dev && m_deviceService->startGuard(dev, chip, req, std::move(cb));
}

bool DeviceManager::startTx(DeviceId id, quint8 chip,
                            const lora_ap_tx_req_t &req,
                            std::function<void(bool, int)> cb)
{
    LoraDevice *dev = device(id);
    return dev && m_deviceService->startTx(dev, chip, req, std::move(cb));
}

bool DeviceManager::stopChip(DeviceId id, quint8 chip)
{
    LoraDevice *dev = device(id);
    return dev && m_deviceService->stopChip(dev, chip);
}

bool DeviceManager::stopTx(DeviceId id, quint8 chip)
{
    LoraDevice *dev = device(id);
    return dev && m_deviceService->stopTx(dev, chip);
}

/* ============================ ITaskCommandPort ============================ */

namespace {

lora_ap_mg_req_t toWire(const RxTaskRequest &r)
{
    lora_ap_mg_req_t w {};
    w.chip = r.chip;
    w.freq_hz = r.freqHz;
    w.sf = r.sf;
    w.bw = r.bw;
    w.cr = r.cr;
    w.ldro = r.ldro;
    w.header = r.header;
    w.iq = r.iq;
    w.sync_word = r.syncWord;
    w.crc = r.crc;
    w.pkt_len = r.pktLen;
    w.exec_times = r.execTimes;
    return w;
}

lora_ap_tx_req_t toWire(const TxRequest &r)
{
    lora_ap_tx_req_t w {};
    w.chip = r.chip;
    w.freq_hz = r.freqHz;
    w.sf = r.sf;
    w.bw = r.bw;
    w.cr = r.cr;
    w.ldro = r.ldro;
    w.crc = r.crc;
    w.header = r.header;
    w.iq = r.iq;
    w.tx_dbm = r.txDbm;
    w.interval_ms = r.intervalMs;
    w.payload_len = static_cast<quint8>(
                qMin(r.payload.size(), static_cast<int>(LORA_TX_PAYLOAD_MAX)));
    if (w.payload_len > 0) {
        memcpy(w.payload, r.payload.constData(), w.payload_len);
    }
    return w;
}

} // namespace

bool DeviceManager::isDeviceOnline(DeviceId id) const
{
    LoraDevice *dev = device(id);
    return dev && dev->isBound();
}

bool DeviceManager::sendScan(DeviceId id, const ScanRequest &req,
                             std::function<void(bool, int)> cb)
{
    return startScan(id, req, std::move(cb));
}

bool DeviceManager::sendMonitor(DeviceId id, const RxTaskRequest &req,
                                std::function<void(bool, int)> cb)
{
    return startMonitor(id, req.chip, toWire(req), std::move(cb));
}

bool DeviceManager::sendGuard(DeviceId id, const RxTaskRequest &req,
                              std::function<void(bool, int)> cb)
{
    return startGuard(id, req.chip, toWire(req), std::move(cb));
}

bool DeviceManager::sendTx(DeviceId id, const TxRequest &req,
                           std::function<void(bool, int)> cb)
{
    return startTx(id, req.chip, toWire(req), std::move(cb));
}

bool DeviceManager::stop(DeviceId id, quint8 chip)
{
    return stopChip(id, chip);
}