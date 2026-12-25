#include "appservice.h"
#include "dataservice.h"
#include "devicemanager.h"
#include "itaskparamsource.h"
#include "loradebug.h"
#include "loradevice.h"
#include "taskmanager.h"
#include "tcpmanager.h"

#include <QApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QMetaObject>

namespace {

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
    , m_paramSource(data ? data->paramSource() : nullptr)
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

    // 设备绑定即自动拉取 CH_STATUS：回填芯片号清单（chipIds），
    // 扫描页在线表 / 调度候选不依赖静态枚举、也不需要用户先开一次设备状态页。
    connect(m_devices, &DeviceManager::deviceBound,
            this, [this](DeviceId id) { queryChStatus(id, {}); });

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
    // 会话中设备上线 → 任务层动态 replan（登记范围内新芯片自动进候选扩核/换核）。
    // UI 的 deviceAdded 状态呈现另行连接，不冲突。
    connect(m_devices, &DeviceManager::deviceAdded,
            m_tasks, &TaskManager::onDeviceAdded);

    // 任务层事件直接转发给 UI。sessionChanged 顺手刷新模板 id 原子快照：
    // 本对象已在 T4，此刻读写 TaskManager 仍是直连；快照供主线程 UI 随时原子读。
    connect(m_tasks, &TaskManager::taskQueued,
            this, &AppService::taskQueued);
    connect(m_tasks, &TaskManager::taskStarted,
            this, &AppService::taskStarted);
    connect(m_tasks, &TaskManager::taskDone,
            this, &AppService::taskDone);
    connect(m_tasks, &TaskManager::taskFailed,
            this, &AppService::taskFailed);
    connect(m_tasks, &TaskManager::sessionChanged,
            this, [this](qint64 sessionId, bool active, qint64 templateId,
                         int templateType, const QString &templateName) {
                m_currentTemplateId.store(templateId);
                emit sessionChanged(sessionId, active, templateId, templateType, templateName);
            });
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
        // 芯片号清单来自 CH_STATUS 实时回填（固件 huang 编号：0=LR1121、1~3=SX1262_0~2），
        // 不再用 logicalChipId{1,5} 静态表——静态表是 MCU0 dev 分支的约定，
        // 与 4 芯片固件编号不匹配（chip=5 不存在、LR1121(0) 永远不会被枚举）。
        // 设备上线瞬间清单为空，deviceBound 自动拉取 CH_STATUS 补齐（见构造函数）。
        const QList<quint8> &ids = dev->chipIds();
        for (quint8 chip : ids) {
            out.append(ChipRef{dev->deviceId(), chip});
        }
    }
    return out;
}

void AppService::onlineChipsAsync(const std::function<void(const QList<ChipRef> &)> &done)
{
    // 异步门面：立即返回，真实读取投递到 T4（this 线程）执行，
    // 结果再回投主线程（qApp）执行回调——UI 不等待、不感知线程。
    // 与 devicesAsync/queryChStatusAsync/startTemplateByIdAsync 同一套两层
    // queued 投递模式；数据读取方为 T4 内 DeviceManager（m_devices）。
    QMetaObject::invokeMethod(this,
        [this, done]() {
            const QList<ChipRef> chips = allOnlineChips();
            if (done) {
                QMetaObject::invokeMethod(qApp,
                    [done, chips]() { done(chips); },
                    Qt::QueuedConnection);
            }
        },
        Qt::QueuedConnection);
}

void AppService::devicesAsync(const std::function<void(const QList<DeviceSummary> &devs)> &done)
{
    // 异步门面：立即返回，真实读取投递到 T4（this 线程）执行，
    // 结果再回投主线程（qApp）执行回调——UI 不等待、不感知线程。
    // 与 queryChStatusAsync/startTemplateByIdAsync 同一套两层 queued 投递模式。
    QMetaObject::invokeMethod(this,
        [this, done]() {
            QList<DeviceSummary> out;
            if (m_devices) {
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
            }
            if (done) {
                QMetaObject::invokeMethod(qApp,
                    [done, out]() { done(out); },
                    Qt::QueuedConnection);
            }
        },
        Qt::QueuedConnection);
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
                                                  const QList<ChipStatusSummary> &chips)> cb,
                               std::function<void(bool)> sentDone)
{
    if (!m_devices || !m_devices->device(id)) {
        return false;
    }

    return m_devices->queryChStatus(
        id,
        [this, id, cb](bool ok, int errorCode, const lora_ap_ch_status_t &res) {
            QList<ChipStatusSummary> chips;
            if (ok) {
                // 固件只回填 ready 芯片：槽位连续、channel_count 即有效槽数。
                // chip 字段是固件逻辑芯片号（0=LR1121，1~3=SX1262_0~2），
                // 0 是合法芯片号，不能按 chip==0 过滤——那是 MCU0 dev 分支
                // "芯片号 1/5、空槽为 0"时代的约定，会把 LR1121 误判成空槽。
                const int count = qMin<int>(res.channel_count, 4);
                QList<quint8> chipIds;
                for (int i = 0; i < count; ++i) {
                    const lora_ap_stat_t &st = res.ch[i];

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
                    chipIds.append(st.chip);
                }

                // 芯片清单实时回填设备：allOnlineChips（扫描页在线表/调度候选）
                // 与本页面共用同一份数据源，两条链路不再各自为政。
                if (LoraDevice *dev = m_devices->device(id)) {
                    dev->setChipIds(chipIds);
                }
            }

            if (cb) {
                cb(ok, errorCode, chips);
            }
        },
        std::move(sentDone));
}

void AppService::queryChStatusAsync(DeviceId id,
                                    std::function<void(bool ok, int errorCode,
                                                       const QList<ChipStatusSummary> &chips)> cb,
                                    std::function<void(bool)> sentDone)
{
    // 异步门面：立即返回，真实查询投 T4（this 线程）执行；
    // ACK 结果与发送结果（sentDone）都再回投主线程（UI）执行。
    // sentDone(false) 包两种失败：设备不在线/入队失败 与 帧没写进 TCP。
    QMetaObject::invokeMethod(this,
        [this, id, cb = std::move(cb), sentDone = std::move(sentDone)]() {
            const bool accepted = queryChStatus(
                id,
                [cb](bool ok, int errorCode, const QList<ChipStatusSummary> &res) {
                    if (cb) {
                        QMetaObject::invokeMethod(qApp,
                            [cb, ok, errorCode, res]() {
                                cb(ok, errorCode, res);
                            },
                            Qt::QueuedConnection);
                    }
                },
                [sentDone](bool sent) {
                    if (sentDone) {
                        QMetaObject::invokeMethod(qApp,
                            [sentDone, sent]() {
                                sentDone(sent);
                            },
                            Qt::QueuedConnection);
                    }
                });

            // 入队失败（设备不在线/seq 用尽）时上面两个回调都不会被触发，
            // 这里补一次 sentDone(false)，让 UI 的"查询下发失败"提示成立。
            if (!accepted && sentDone) {
                QMetaObject::invokeMethod(qApp,
                    [sentDone]() { sentDone(false); },
                    Qt::QueuedConnection);
            }
        },
        Qt::QueuedConnection);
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
                               const QList<GuardLaunch> &guardItems)
{
    return m_tasks && m_tasks->startTemplate(tpl, guardItems);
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
        // 重点检测全部条目统一 → MonitorScanTask（参数源已按 historyType 分流 + 测点归并 plan）
        QList<MonitorScanLaunch> scanItems = src->monitorScanLaunches(templateId);
        if (scanItems.isEmpty()) {
            return fail(QStringLiteral("模板没有启用的重点扫描/监测条目"));
        }
        QList<ChipRef> all;
        for (MonitorScanLaunch &item : scanItems) {
            if (item.launch.candidates.isEmpty()) {
                item.launch.candidates = candidates;
            }
            all.append(item.launch.candidates);
        }
        if (const QString err = checkCandidatesOnline(all, m_devices); !err.isEmpty()) {
            return fail(err);
        }
        if (!m_tasks->startTemplate(tpl, scanItems)) {
            return fail(QStringLiteral("启动失败：已有会话在运行或无有效任务"));
        }
        return true;
    }
    case TemplateType::DMRx: {
        // 控守全部条目统一 → GuardTask（参数源按测点键归并 plan，一测点一任务遍历）
        QList<GuardLaunch> guardItems = src->guardLaunches(templateId);
        if (guardItems.isEmpty()) {
            return fail(QStringLiteral("模板没有启用的控守条目"));
        }
        QList<ChipRef> all;
        for (GuardLaunch &item : guardItems) {
            if (item.launch.candidates.isEmpty()) {
                item.launch.candidates = candidates;
            }
            all.append(item.launch.candidates);
        }
        if (const QString err = checkCandidatesOnline(all, m_devices); !err.isEmpty()) {
            return fail(err);
        }
        if (!m_tasks->startTemplate(tpl, guardItems)) {
            return fail(QStringLiteral("启动失败：已有会话在运行或无有效任务"));
        }
        return true;
    }
    default:
        return fail(QStringLiteral("未知的模板类型"));
    }
}

qint64 AppService::startTemplateByIdCore(qint64 templateId,
                                         const QList<ChipRef> &dbCandidates,
                                         QString *error)
{
    // 启动核心（候选已备好）：参数源装载 + 建任务 + 下发只在 T4 执行，
    // 内部只碰 T4 亲和对象（m_tasks/m_devices）与线程安全的 m_paramSource，
    // 不触碰主线程 DataService，构成 T4 可安全同步执行的完整业务链。
    QElapsedTimer stage;
    stage.start();

    const auto fail = [error](const QString &msg) {
        if (error) {
            *error = msg;
        }
        return 0;
    };
    if (!m_paramSource) {
        return fail(QStringLiteral("内部错误：参数源为空"));
    }

    // 候选来源：扫描模板取 db 条目登记的芯片；为空（重点/控守）用在线全集补齐。
    QList<ChipRef> chips = dbCandidates;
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
    const bool ok = startTemplate(m_paramSource, templateId, chips, error);
    const qint64 tStart = stage.elapsed();
    qDebug() << "[START-COST] tpl=" << templateId << "候选查询(ms)=" << tChips
             << "装载+建任务+下发(ms)=" << (tStart - tChips)
             << "总计(ms)=" << tStart << "ok=" << ok;
    return ok ? templateId : 0;
}

void AppService::startTemplateByIdAsync(qint64 templateId, SessionStartDone done)
{
    // 三层 queued 投递（跨线程铁律，UI 页面只做单层回调）：
    //  ① 以 this 为上下文投到 T4——本对象亲和线程，业务链从此处起；
    //  ② 候选查询以 m_data（亲和主线程）为上下文投到主线程读 db；
    //     结果以 this 为上下文回投 T4；
    //  ③ T4 续接启动核心（装载+建任务+下发），完成结果以 qApp 为上下文
    //     回投主线程（UI）执行 done。
    QMetaObject::invokeMethod(this,
        [this, templateId, done = std::move(done)]() {
            if (!m_data) {
                if (done) {
                    QMetaObject::invokeMethod(qApp,
                        [done]() { done(0, QStringLiteral("内部错误：数据门面为空")); },
                        Qt::QueuedConnection);
                }
                return;
            }
            QMetaObject::invokeMethod(m_data,
                [this, templateId, done = std::move(done)]() {
                    const QList<ChipRef> chips = m_data->candidateChips(templateId);
                    QMetaObject::invokeMethod(this,
                        [this, templateId, chips = std::move(chips),
                         done = std::move(done)]() {
                            QString error;
                            const qint64 tplId =
                                startTemplateByIdCore(templateId, chips, &error);
                            if (done) {
                                QMetaObject::invokeMethod(qApp,
                                    [done, tplId, error = std::move(error)]() {
                                        done(tplId, error);
                                    },
                                    Qt::QueuedConnection);
                            }
                        },
                        Qt::QueuedConnection);
                },
                Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
}

void AppService::setChipTaskPolicies(const QList<ChipTaskPolicy> &policies)
{
    // fire-and-forget 门面：静默投递到 T4 执行，UI 不等待、不取返回值。
    QMetaObject::invokeMethod(this,
        [this, policies]() {
            if (m_tasks) {
                m_tasks->setChipTaskPolicies(policies);
            }
        },
        Qt::QueuedConnection);
}

void AppService::clearChipTaskPolicies()
{
    QMetaObject::invokeMethod(this,
        [this]() {
            if (m_tasks) {
                m_tasks->clearChipTaskPolicies();
            }
        },
        Qt::QueuedConnection);
}

void AppService::chipTaskPoliciesAsync(
    const std::function<void(const QList<ChipTaskPolicy> &policies)> &done)
{
    // 异步门面：T4 读策略 + 回投主线程回调（与 devicesAsync 同一模式）。
    QMetaObject::invokeMethod(this,
        [this, done]() {
            const QList<ChipTaskPolicy> policies = m_tasks
                ? m_tasks->chipTaskPolicies()
                : QList<ChipTaskPolicy>();
            if (done) {
                QMetaObject::invokeMethod(qApp,
                    [done, policies]() { done(policies); },
                    Qt::QueuedConnection);
            }
        },
        Qt::QueuedConnection);
}

void AppService::stopSessionAsync()
{
    // 异步门面：停止逻辑投递到 T4（本对象线程）执行，UI 不等待、不感知线程。
    QMetaObject::invokeMethod(this, [this]() {
        if (m_tasks) {
            m_tasks->stopSession();
        }
    }, Qt::QueuedConnection);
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