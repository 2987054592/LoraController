#include "appservice.h"
#include "devicemanager.h"
#include "loradevice.h"
#include "taskmanager.h"
#include "tcpmanager.h"

AppService::AppService(DeviceManager *devices, TcpManager *tcp,
                       TaskManager *tasks, QObject *parent)
    : QObject(parent)
    , m_devices(devices)
    , m_tcp(tcp)
    , m_tasks(tasks)
{
    Q_ASSERT(m_devices);
    Q_ASSERT(m_tcp);
    Q_ASSERT(m_tasks);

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
                m_tasks->onChipTaskAborted(id, chip, errorCode);
            });

    // 设备结束/异常回灌任务层，由 TaskManager 收尾运行任务。
    connect(m_devices, &DeviceManager::chipTaskFinished,
            m_tasks, [this](DeviceId id, quint8 chip, const lora_ap_stat_t &stat) {
                m_tasks->onChipTaskFinished(id, chip, stat);
            });
    connect(m_devices, &DeviceManager::deviceRemoved,
            m_tasks, &TaskManager::onDeviceRemoved);

    // 任务层事件直接转发给 UI。
    connect(m_tasks, &TaskManager::taskQueued,
            this, &AppService::taskQueued);
    connect(m_tasks, &TaskManager::taskStarted,
            this, &AppService::taskStarted);
    connect(m_tasks, &TaskManager::taskDone,
            this, &AppService::taskDone);
    connect(m_tasks, &TaskManager::taskFailed,
            this, &AppService::taskFailed);
    connect(m_tasks, &TaskManager::sessionChanged,
            this, &AppService::sessionChanged);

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

qint64 AppService::submitScan(DeviceId id, const ScanRequest &req)
{
    return m_tasks ? m_tasks->submitScan(id, req) : 0;
}

qint64 AppService::submitMonitor(DeviceId id, const RxTaskRequest &req)
{
    return m_tasks ? m_tasks->submitMonitor(id, req) : 0;
}

qint64 AppService::submitGuard(DeviceId id, const RxTaskRequest &req)
{
    return m_tasks ? m_tasks->submitGuard(id, req) : 0;
}

qint64 AppService::submitTx(DeviceId id, const TxRequest &req)
{
    return m_tasks ? m_tasks->submitTx(id, req) : 0;
}

bool AppService::cancelTask(qint64 taskId)
{
    return m_tasks && m_tasks->cancelTask(taskId);
}

bool AppService::stopTask(qint64 taskId)
{
    return m_tasks && m_tasks->stopTask(taskId);
}

void AppService::stopAllTasks()
{
    if (m_tasks) {
        m_tasks->stopAll();
    }
}

bool AppService::startScan(DeviceId id, const ScanRequest &req,
                           std::function<void(bool, int)> cb)
{
    Q_UNUSED(cb);
    return m_tasks && m_tasks->submitScan(id, req) != 0;
}

bool AppService::stopTask(DeviceId id, quint8 chip)
{
    if (!m_tasks) {
        return false;
    }
    const qint64 taskId = m_tasks->runningTaskId(id, chip);
    return taskId != 0 && m_tasks->stopTask(taskId);
}
