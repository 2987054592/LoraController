#include "appservice.h"
#include "dataservice.h"
#include "devicemanager.h"
#include "itaskparamsource.h"
#include "loradebug.h"
#include "loradevice.h"
#include "taskmanager.h"
#include "tcpmanager.h"

#include <QDebug>
#include <QElapsedTimer>

namespace {

/* 固件逻辑芯片号（cmd.chip）：1=SX1262，5=LLCC68，见 LoraStruct.h 的芯片号约定。
 * 芯片号不是连续下标，候选集/下发/回灌都按逻辑号对齐，
 * 若拿槽位下标当芯片号，5 号芯片的任务收尾时会对不上运行记录。 */
quint8 logicalChipId(int slot)
{
    static const quint8 kIds[LORA_CHIP_COUNT] = { 1, 5 };
    if (slot < 0 || slot >= LORA_CHIP_COUNT) {
        return 0;
    }
    return kIds[slot];
}

/* 候选集校验：目标未绑定设备 / 设备不在线都直接拒绝。
 * 条目只来自 is_enable=1 的记录（loadScanChannels/Items(all=false) 已过滤），
 * 这里只补"设备在线"这一维度——候选全离线时任务会永久排队，会话永不收场
 * （叠加此前"UI 无停止入口"缺陷，用户只能重启进程自救）。 */
QString checkCandidatesOnline(const QList<ChipRef> &chips, DeviceManager *devices)
{
    for (const ChipRef &ref : chips) {
        if (ref.deviceId == 0) {
            return QStringLiteral("存在未绑定设备的目标芯片（device_id=0），请先在模板条目里填写设备");
        }
        if (!devices || !devices->isDeviceOnline(ref.deviceId)) {
            return QStringLiteral("设备 %1 不在线，无法启动模板").arg(ref.deviceId);
        }
    }
    return QString();
}

} // namespace

AppService::AppService(DeviceManager *devices, TcpManager *tcp,
                       TaskManager *tasks, DataService *data, QObject *parent)
    : QObject(parent)
    , m_devices(devices)
    , m_tcp(tcp)
    , m_tasks(tasks)
    , m_data(data)
{
    Q_ASSERT(m_devices);
    Q_ASSERT(m_tcp);
    Q_ASSERT(m_tasks);
    Q_ASSERT(m_data);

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
                 s.cr = hit.cr;           // RX 解调参数（遗留 #29 补齐，升级确认结果）
                s.ldro = hit.ldro;
                s.crc = hit.crc;
                s.header = hit.header;
                s.iq = hit.iq;
                s.rssi = hit.rssi;
                s.snr = hit.snr;
                // 电平直接取下位机上报的 RSSI，不做换算。
                s.level = hit.rssi;
                s.tag = hit.tag;
                s.lastSeenMs = hit.last_seen_ms;
                s.frameCnt = hit.frame_cnt;
                s.kind = hit.kind;       // 1=真命中 2=疑似（升级链据此决定固定任务/遍历任务）
                s.phase = hit.phase;     // 来源阶段：1=SCAN 2=MONITOR 3=GUARD（落库路由按它分流）
                s.dataLen = hit.data_len; // 实际负载长度（=发送方包长确认值，落库进 size 列）
                // 原始负载：data 是定长缓冲，只取前 data_len 字节；
                // kind=2（CAD 命中但 RX 超时）没解出帧，data_len=0，负载留空。
                if (hit.data_len > 0) {
                    const int len = qMin(int(hit.data_len), int(LORA_TX_PAYLOAD_MAX));
                    s.payload = QByteArray(reinterpret_cast<const char *>(hit.data), len);
                }
                // CR 探测标记（上位机侧）：当前芯片跑的是探测子任务 → 该命中不参与升级计数/参数确认。
                s.taskId = m_tasks->runningTaskId(id, chip);
                s.isCrProbe = m_tasks->runningMonitorScanIsCrProbe(id, chip);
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
    connect(m_tasks, &TaskManager::sessionEnded,
            this, &AppService::sessionEnded);

    connect(m_tcp, &TcpManager::listenError,
            this, &AppService::listenError);
}

// isRunning() 已删除：全项目无调用者（TcpManager::isRunning 门面读接口保留）。

int AppService::deviceCount() const
{
    return m_devices ? m_devices->devices().size() : 0;
}

QList<ChipRef> AppService::allOnlineChips() const
{
    QList<ChipRef> out;
    if (!m_devices) {
        return out;
    }
    const QList<LoraDevice *> list = m_devices->devices();
    for (LoraDevice *dev : list) {
        if (!dev || !dev->isBound())
            continue;
        // 按设备实际芯片数遍历槽位，再把槽位换成固件逻辑芯片号：
        // 之前用槽位下标当芯片号（chip 从 1 到 chipCount-1），
        // 2 芯片设备只会枚举出 1 号，LLCC68(5) 永远不出现。
        // 变量名不能叫 slots：Qt 的 slots 是宏（Q_SLOTS），预处理后会被抹成空
        const int slotCount = qMin(dev->chipCount(), LORA_CHIP_COUNT);
        for (int slot = 0; slot < slotCount; ++slot) {
            const quint8 chip = logicalChipId(slot);
            if (chip == 0)
                continue;
            out.append(ChipRef{dev->deviceId(), chip});
        }
    }
    return out;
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

bool AppService::queryChStatus(DeviceId id,
                               std::function<void(bool ok, int errorCode,
                                                  const QList<ChipStatusSummary> &chips)> cb)
{
    if (!m_devices || !m_devices->device(id)) {
        return false;
    }

    return m_devices->queryChStatus(
        id,
        [this, id, cb](bool ok, int errorCode, const lora_ap_ch_status_t &res) {
            QList<ChipStatusSummary> chips;
            if (ok) {
                if (LoraDevice *dev = m_devices->device(id)) {
                    dev->setChipCount(qBound(1, static_cast<int>(res.channel_count), 4));
                }

                // 固件约定：空槽/未挂载芯片的 chip 字段为 0，按 channel_count 与 chip 过滤
                const int count = qMin<int>(res.channel_count, 4);
                for (int i = 0; i < count; ++i) {
                    const lora_ap_stat_t &st = res.ch[i];
                    if (st.chip == 0) {
                        continue;
                    }

                    ChipStatusSummary s;
                    s.chip = st.chip;
                    s.kind = st.kind;
                    s.phase = st.phase;
                    s.result = st.result;
                    s.running = st.running != 0;
                    s.errCode = st.err_code;
                    s.tableLen = st.table_len;
                    s.roundCnt = st.round_cnt;
                    s.roundLimit = st.round_limit;
                    s.hits = st.hits;
                    s.curIdx = st.cur_idx;
                    s.tickMs = st.tick_ms;
                    chips.append(s);
                }
            }

            if (cb) {
                cb(ok, errorCode, chips);
            }
        });
}

qint64 AppService::submitScan(const ScanLaunch &launch)
{
    return m_tasks ? m_tasks->submitScan(launch) : 0;
}

qint64 AppService::submitMonitor(const RxLaunch &launch)
{
    return m_tasks ? m_tasks->submitMonitor(launch) : 0;
}

qint64 AppService::submitMonitorScan(const RxLaunch &launch, const MonitorScanPlan &plan)
{
    return m_tasks ? m_tasks->submitMonitorScan(launch, plan) : 0;
}

qint64 AppService::submitGuard(const RxLaunch &launch)
{
    return m_tasks ? m_tasks->submitGuard(launch) : 0;
}

qint64 AppService::submitTx(const TxLaunch &launch)
{
    return m_tasks ? m_tasks->submitTx(launch) : 0;
}

bool AppService::sendTxDirect(DeviceId id, const TxRequest &req,
                              std::function<void(bool, int)> cb)
{
    return m_devices && m_devices->sendTx(id, req, std::move(cb));
}

bool AppService::stopTxDirect(DeviceId id, quint8 chip)
{
    return m_devices && m_devices->stopTx(id, chip);
}

bool AppService::startTemplate(const TaskTemplate &tpl,
                               const QList<ScanLaunch> &launches)
{
    return m_tasks && m_tasks->startTemplate(tpl, launches);
}

bool AppService::startTemplate(const TaskTemplate &tpl,
                               const QList<RxLaunch> &launches)
{
    return m_tasks && m_tasks->startTemplate(tpl, launches);
}

bool AppService::startTemplate(ITaskParamSource *src, qint64 templateId,
                               const QList<ChipRef> &candidates, QString *error)
{
    const auto fail = [error](const QString &msg) {
        if (error) {
            *error = msg;
        }
        return false;
    };
    if (!m_tasks || !src) {
        return fail(QStringLiteral("内部错误：任务管理器或参数源为空"));
    }

    const TaskTemplate tpl = src->loadTemplate(templateId);
    if (tpl.id < 0) {
        return fail(QStringLiteral("模板不存在（id=%1）").arg(templateId));
    }

    // 按模板类型装载条目。候选回填规则：条目自己带了芯片（扫描条目表有 device_id/chip）
    // 就沿用，没带（重点扫描/控守条目）才用调用方给的全局候选集补齐——目标与来源分离。
    // 回填后统一做"任一目标设备不在线即拒绝"校验（只校验 is_enable=1 的条目，
    // TemplateService 装载时已过滤），防止任务永久排队卡死会话。
    switch (tpl.type) {
    case TemplateType::Scan: {
        QList<ScanLaunch> launches = src->scanLaunches(templateId);
        if (launches.isEmpty()) {
            return fail(QStringLiteral("模板没有启用的扫描条目"));
        }
        QList<ChipRef> all;
        for (ScanLaunch &l : launches) {
            if (l.candidates.isEmpty()) {
                l.candidates = candidates;
            }
            all.append(l.candidates);
        }
        if (const QString err = checkCandidatesOnline(all, m_devices); !err.isEmpty()) {
            return fail(err);
        }
        if (!m_tasks->startTemplate(tpl, launches)) {
            return fail(QStringLiteral("启动失败：已有会话在运行或无有效任务"));
        }
        return true;
    }
    case TemplateType::Primary: {
        // 重点扫描条目按 cr 位图分流：多位 → MonitorScanTask（CAD-only，pollParam 组合表遍历），单位 → MonitorTask（固定）
        QList<MonitorScanLaunch> scanItems = src->monitorScanLaunches(templateId);
        QList<RxLaunch> monitorItems = src->monitorLaunches(templateId);
        if (scanItems.isEmpty() && monitorItems.isEmpty()) {
            return fail(QStringLiteral("模板没有启用的重点扫描/监测条目"));
        }
        QList<ChipRef> all;
        for (MonitorScanLaunch &item : scanItems) {
            if (item.launch.candidates.isEmpty()) {
                item.launch.candidates = candidates;
            }
            all.append(item.launch.candidates);
        }
        for (RxLaunch &l : monitorItems) {
            if (l.candidates.isEmpty()) {
                l.candidates = candidates;
            }
            all.append(l.candidates);
        }
        if (const QString err = checkCandidatesOnline(all, m_devices); !err.isEmpty()) {
            return fail(err);
        }
        if (!m_tasks->startTemplate(tpl, scanItems, monitorItems)) {
            return fail(QStringLiteral("启动失败：已有会话在运行或无有效任务"));
        }
        return true;
    }
    case TemplateType::DMRx: {
        QList<RxLaunch> launches = src->guardLaunches(templateId);
        if (launches.isEmpty()) {
            return fail(QStringLiteral("模板没有启用的控守条目"));
        }
        QList<ChipRef> all;
        for (RxLaunch &l : launches) {
            if (l.candidates.isEmpty()) {
                l.candidates = candidates;
            }
            all.append(l.candidates);
        }
        if (const QString err = checkCandidatesOnline(all, m_devices); !err.isEmpty()) {
            return fail(err);
        }
        if (!m_tasks->startTemplate(tpl, launches)) {
            return fail(QStringLiteral("启动失败：已有会话在运行或无有效任务"));
        }
        return true;
    }
    default:
        return fail(QStringLiteral("未知的模板类型"));
    }
}

qint64 AppService::startTemplateById(qint64 templateId, QString *error)
{
    // 一键启动整条链路（查库 + 建任务 + 下发）都在 GUI 线程同步跑，
    // 这里按阶段打耗时，便于定位"点一下卡一下"的具体环节。
    QElapsedTimer stage;
    stage.start();

    const auto fail = [error](const QString &msg) {
        if (error) {
            *error = msg;
        }
        return 0;
    };
    if (!m_data) {
        return fail(QStringLiteral("内部错误：数据门面为空"));
    }

    // 候选来源：扫描模板取 db 条目登记的芯片；为空（重点/控守）用在线全集补齐。
    QList<ChipRef> chips = m_data->candidateChips(templateId);
    if (chips.isEmpty()) {
        chips = allOnlineChips();
    }
    if (chips.isEmpty()) {
        return fail(QStringLiteral("无可用候选芯片（扫描条目未登记芯片 / 设备全离线）"));
    }

    const qint64 tChips = stage.elapsed();
    LORA_DBG("[CHIPS] 启动模板=" << templateId
             << " 在线总芯片=" << loraChipsText(allOnlineChips())
             << " 本次候选=" << loraChipsText(chips));
    const bool ok = startTemplate(m_data->paramSource(), templateId, chips, error);
    const qint64 tStart = stage.elapsed();
    qDebug() << "[START-COST] tpl=" << templateId << "候选查询(ms)=" << tChips
             << "装载+建任务+下发(ms)=" << (tStart - tChips)
             << "总计(ms)=" << tStart << "ok=" << ok;
    return ok ? templateId : 0;
}

void AppService::setChipTaskPolicies(const QList<ChipTaskPolicy> &policies)
{
    if (m_tasks) {
        m_tasks->setChipTaskPolicies(policies);
    }
}

void AppService::clearChipTaskPolicies()
{
    if (m_tasks) {
        m_tasks->clearChipTaskPolicies();
    }
}

QList<ChipTaskPolicy> AppService::chipTaskPolicies() const
{
    return m_tasks ? m_tasks->chipTaskPolicies() : QList<ChipTaskPolicy>();
}

void AppService::stopSession()
{
    if (m_tasks) {
        m_tasks->stopSession();
    }
}

qint64 AppService::currentTemplateId() const
{
    return m_tasks ? m_tasks->currentTemplateId() : -1;
}

TemplateType AppService::currentTemplateType() const
{
    return m_tasks ? m_tasks->currentTemplateType() : TemplateType::Scan;
}

qint64 AppService::runningTaskId(DeviceId id, quint8 chip) const
{
    return m_tasks ? m_tasks->runningTaskId(id, chip) : 0;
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
    // 兼容旧入口：只有单设备 id + req.chip，打包成单元素 Launch。
    const ScanLaunch launch{req, QList<ChipRef>{ChipRef{id, req.chip}}};
    return m_tasks && m_tasks->submitScan(launch) != 0;
}

bool AppService::stopTask(DeviceId id, quint8 chip)
{
    if (!m_tasks) {
        return false;
    }
    const qint64 taskId = m_tasks->runningTaskId(id, chip);
    return taskId != 0 && m_tasks->stopTask(taskId);
}