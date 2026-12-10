#include "appservice.h"
#include "devicemanager.h"
#include "loradevice.h"
#include "tcpmanager.h"

AppService::AppService(DeviceManager *devices, TcpManager *tcp, QObject *parent)
    : QObject(parent)
    , m_devices(devices)
    , m_tcp(tcp)
{
    Q_ASSERT(m_devices);
    Q_ASSERT(m_tcp);

    connect(m_devices, &DeviceManager::deviceAdded,
            this, &AppService::deviceAdded);
    connect(m_devices, &DeviceManager::deviceRemoved,
            this, &AppService::deviceRemoved);
    connect(m_devices, &DeviceManager::deviceBound,
            this, &AppService::deviceBound);
    connect(m_devices, &DeviceManager::deviceInfoChanged,
            this, &AppService::deviceInfoChanged);

    // 协议结构 → UI DTO
    connect(m_devices, &DeviceManager::chipHit,
            this, [this](DeviceId id, quint8 chip, const lora_ap_hit_t &hit) {
                HitSummary s;
                s.id = id;
                s.chip = chip;
                s.freqHz = hit.freq_hz;
                s.sf = hit.sf;
                s.bw = hit.bw;
                s.rssi = hit.rssi;
                s.snr = hit.snr;
                s.tag = hit.tag;
                s.lastSeenMs = hit.last_seen_ms;
                s.frameCnt = hit.frame_cnt;
                emit hitReceived(s);
            });

    connect(m_devices, &DeviceManager::chipTaskFinished,
            this, [this](DeviceId id, quint8 chip, const lora_ap_stat_t &stat) {
                TaskSummary s;
                s.id = id;
                s.chip = chip;
                s.phase = stat.phase;
                s.result = stat.result;
                s.hits = stat.hits;
                s.roundCnt = stat.round_cnt;
                s.roundLimit = stat.round_limit;
                s.errCode = stat.err_code;
                emit taskFinished(s);
            });

    connect(m_devices, &DeviceManager::chipTaskAborted,
            this, [this](DeviceId id, quint8 chip, int, int errorCode) {
                emit taskAborted(id, chip, errorCode);
            });

    connect(m_tcp, &TcpManager::listenError,
            this, &AppService::listenError);
}

bool AppService::isRunning() const
{
    return m_tcp && m_tcp->isRunning();
}

int AppService::deviceCount() const
{
    return m_devices ? m_devices->devices().size() : 0;
}

QList<DeviceSummary> AppService::devices() const
{
    QList<DeviceSummary> out;
    if (!m_devices) {
        return out;
    }

    const QList<LoraDevice *> list = m_devices->devices();
    for (LoraDevice *dev : list) {
        if (!dev) {
            continue;
        }

        DeviceSummary s;
        s.id = dev->deviceId();
        s.online = dev->isBound();
        s.mcuId = dev->info().mcuId;
        s.chipCount = static_cast<quint8>(dev->chipCount());

        const loraDeviceInfo &info = dev->info();
        const int len = qstrnlen(info.fwVersion, sizeof(info.fwVersion));
        s.fwVersion = QString::fromLocal8Bit(info.fwVersion, len);

        out.append(s);
    }
    return out;
}

bool AppService::queryDeviceInfo(DeviceId id,
                                 std::function<void(bool ok, int errorCode,
                                                    const DeviceSummary &info)> cb)
{
    if (!m_devices || !m_devices->device(id)) {
        return false;
    }

    return m_devices->queryDeviceInfo(
        id,
        [this, id, cb](bool ok, int errorCode, const loraDeviceInfo &res) {
            DeviceSummary s;
            s.id = id;
            s.online = ok;
            s.mcuId = res.mcuId;

            const int len = qstrnlen(res.fwVersion, sizeof(res.fwVersion));
            s.fwVersion = QString::fromLocal8Bit(res.fwVersion, len);

            if (LoraDevice *dev = m_devices->device(id)) {
                s.chipCount = static_cast<quint8>(dev->chipCount());
            }

            if (cb) {
                cb(ok, errorCode, s);
            }
        });
}

bool AppService::startScan(DeviceId id, const ScanRequest &req,
                           std::function<void(bool, int)> cb)
{
    if (!m_devices || !m_devices->device(id)) {
        return false;
    }
    return m_devices->startScan(id, req, std::move(cb));
}

bool AppService::stopTask(DeviceId id, quint8 chip)
{
    if (!m_devices || !m_devices->device(id)) {
        return false;
    }
    return m_devices->stopChip(id, chip);
}
