#include "taskmanager.h"
#include "tasks.h"
#include "loradebug.h"

#include <QDateTime>

// 调度诊断：[TASK] 任务创建/结束/资源快照，受 LORA_TASK_DEBUG 总开关控制
#define TM_DBG(...) LORA_DBG("[TASK] " << __VA_ARGS__)

TaskManager::TaskManager(ITaskCommandPort *port, QObject *parent)
    : QObject(parent)
    , m_port(port)
    , m_dispatcher(new TaskDispatcher(port, this, this))
{
    Q_ASSERT(m_port);

    connect(m_dispatcher, &TaskDispatcher::taskDispatched,
            this, [this](qint64 taskId, int taskType) {
                AbstractTask *task = taskById(taskId);
                if (!task) {
                    return;
                }
                m_running.insert(taskChipKey(task->deviceId(), task->chip()), taskId);
                emit taskStarted(taskId, taskType);
            });

    connect(m_dispatcher, &TaskDispatcher::taskDeferred,
            this, [this](qint64 taskId, int) {
                AbstractTask *task = taskById(taskId);
                if (!task) {
                    return;
                }
                m_running.remove(taskChipKey(task->deviceId(), task->chip()));
                emit taskQueued(taskId, static_cast<int>(task->type()));
            });

    connect(m_dispatcher, &TaskDispatcher::taskFailed,
            this, [this](qint64 taskId, int errorCode) {
                finishTask(taskId, TaskState::Aborted, errorCode, 0);
            });

    connect(m_dispatcher, &TaskDispatcher::queueChanged,
            this, [this]() { endSessionIfIdle(); });

    m_timeoutTimer = new QTimer(this);
    m_timeoutTimer->setInterval(1000);
    connect(m_timeoutTimer, &QTimer::timeout, this, &TaskManager::checkTimeouts);
    m_timeoutTimer->start();
}

qint64 TaskManager::nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

AbstractTask *TaskManager::taskById(qint64 taskId) const
{
    const auto it = m_tasks.find(taskId);
    return it == m_tasks.end() ? nullptr : it->second.get();
}

void TaskManager::setChipTaskPolicies(const QList<ChipTaskPolicy> &policies)
{
    m_chipPolicies = policies;
}

void TaskManager::clearChipTaskPolicies()
{
    m_chipPolicies.clear();
}

bool TaskManager::isChipTaskAllowed(quint8 deviceId, quint8 chip, int taskType) const
{
    // 驻守芯片禁重点任务（对齐 New Scheduler:1085-1088 的资格关闭）。
    if (m_garrison.isGarrisoned(deviceId, chip)
            && GarrisonManager::garrisonForbids(taskType)) {
        return false;
    }
    // 整体禁止任务策略里匹配到该设备该芯片，即按禁止列表过滤。
    for (const ChipTaskPolicy &policy : m_chipPolicies) {
        if (policy.deviceId == deviceId && policy.chip == chip) {
            return chipAllowsTask(policy, static_cast<TaskType>(taskType));
        }
    }
    return true;   // 没有配置 = 允许
}

qint64 TaskManager::addTask(std::unique_ptr<AbstractTask> task)
{
    if (!task) {
        return 0;
    }

    const qint64 id = m_nextTaskId++;
    task->setId(id);
    task->setBasePriority(taskTypePriority(task->type()));   // 按类型设初始优先级（Guard 高）
    task->markEnqueued(nowMs());
    task->setState(TaskState::Queued);

    m_tasks.emplace(id, std::move(task));
    m_session.taskCount++;

    // 下发任务：id/类型/候选芯片/优先级/队列与占用快照
    TM_DBG("新建 id=" << id << " type=" << taskTypeName(taskById(id)->type())
           << " 候选=" << loraChipsText(taskById(id)->candidates())
           << " 优先级=" << taskById(id)->basePriority()
           << " | 当前任务总数=" << static_cast<int>(m_tasks.size())
           << " 队列=" << m_dispatcher->queuedCount()
           << " 运行=" << m_running.size());
    return id;
}

void TaskManager::beginSessionIfNeeded()
{
    if (m_session.active) {
        return;
    }

    m_session = TaskSession{};
    m_session.id = ++m_nextSessionId;
    m_session.startedMs = nowMs();
    m_session.active = true;

    emit sessionChanged(m_session.id, true);
}

void TaskManager::beginSession(const TaskTemplate &tpl)
{
    m_session = TaskSession{};
    m_session.id = ++m_nextSessionId;
    m_session.templateId = tpl.id;
    m_session.templateName = tpl.name;
    m_session.templateType = tpl.type;
    m_session.startedMs = nowMs();
    m_session.active = true;

    emit sessionChanged(m_session.id, true);
}

void TaskManager::endSessionIfIdle()
{
    if (!m_session.active) {
        return;
    }
    if (!m_running.isEmpty()) {
        return;
    }
    if (m_dispatcher->queuedCount() > 0) {
        return;
    }

    endSession(static_cast<int>(TaskState::Finished));
}

void TaskManager::endSession(int status)
{
    m_garrison.leave();   // 会话结束，恢复芯片的重点任务资格（决策点 2/3：自动弹性）
    m_sessionScanPool.clear();   // 会话级候选池快照随驻守清账
    m_sessionMinCad = 1;

    m_session.active = false;
    m_session.endedMs = nowMs();
    TM_DBG("会话结束 session=" << m_session.id << " status=" << status
           << " 模板=" << m_session.templateId
           << " 累计任务=" << m_session.taskCount
           << " 剩余任务=" << static_cast<int>(m_tasks.size())
           << " 驻守已清账");
    emit sessionChanged(m_session.id, false);
    emit sessionEnded(m_session.id, status);
}

qint64 TaskManager::submitScan(const ScanLaunch &launch)
{
    if (launch.candidates.isEmpty()) {
        return 0;   // 候选是目标的唯一来源
    }
    // 设备在线判断交给 Dispatcher 逐候选做（firstFreeChip）。

    const qint64 id = addTask(std::make_unique<ScanTask>(launch));
    beginSessionIfNeeded();
    emit taskQueued(id, static_cast<int>(TaskType::Scan));
    m_dispatcher->enqueue(id);
    return id;
}

qint64 TaskManager::submitMonitor(const RxLaunch &launch)
{
    if (launch.candidates.isEmpty()) {
        return 0;
    }
    if (launch.req.execTimes == 0) {
        return 0;   // 控守必须 >0
    }

    const qint64 id = addTask(std::make_unique<MonitorTask>(launch));
    beginSessionIfNeeded();
    emit taskQueued(id, static_cast<int>(TaskType::Monitor));
    m_dispatcher->enqueue(id);
    return id;
}

qint64 TaskManager::submitMonitorScan(const RxLaunch &launch, const MonitorScanPlan &plan)
{
    if (launch.candidates.isEmpty()) {
        return 0;
    }

    const qint64 id = addTask(std::make_unique<MonitorScanTask>(launch, plan));
    beginSessionIfNeeded();
    emit taskQueued(id, static_cast<int>(TaskType::MonitorScan));
    m_dispatcher->enqueue(id);
    return id;
}

qint64 TaskManager::submitGuard(const RxLaunch &launch)
{
    if (launch.candidates.isEmpty()) {
        return 0;
    }

    const qint64 id = addTask(std::make_unique<GuardTask>(launch));
    beginSessionIfNeeded();
    emit taskQueued(id, static_cast<int>(TaskType::Guard));
    m_dispatcher->enqueue(id);
    return id;
}

qint64 TaskManager::submitTx(const TxLaunch &launch)
{
    if (launch.candidates.isEmpty()) {
        return 0;
    }
    if (launch.req.payload.size() > LORA_TX_PAYLOAD_MAX) {
        return 0;
    }

    const qint64 id = addTask(std::make_unique<TxTask>(launch));
    beginSessionIfNeeded();
    emit taskQueued(id, static_cast<int>(TaskType::Tx));
    m_dispatcher->enqueue(id);
    return id;
}

bool TaskManager::startTemplate(const TaskTemplate &tpl,
                                const QList<ScanLaunch> &launches)
{
    if (m_session.active) {
        return false;   // A 方案：同一时间只运行一个模板会话
    }
    if (tpl.type != TemplateType::Scan) {
        return false;   // 本重载只承载扫描模板；重点检测走 RxLaunch 重载
    }
    for (const ScanLaunch &launch : launches) {
        if (launch.candidates.isEmpty()) {
            return false;   // 候选是目标的唯一来源
        }
    }

    beginSession(tpl);   // 显式开场并按模板透传建任务，模板不持有数据

    // 通道资源模型（P2.10 §5.5）：从扫描候选集中精选 minCadScanChannels 颗核心驻守
    // （只跑扫描禁重点，保证扫描覆盖），其余候选保持弹性供升级链派发重点任务。
    // 候选池 = 全部启用扫描条目的芯片并集；minCad 取各 launch 携带值（参数源已从
    // template_scan_profile 填充；手工构造的 launch 默认 1）。
    {
        QList<ChipRef> pool;
        quint8 minCad = 0;
        for (const ScanLaunch &launch : launches) {
            if (launch.minCadScanChannels > minCad) {
                minCad = launch.minCadScanChannels;
            }
            for (const ChipRef &ref : launch.candidates) {
                if (!pool.contains(ref)) {
                    pool.append(ref);
                }
            }
        }
        m_garrison.selectCore(pool, minCad > 0 ? minCad : 1);
        // 快照会话候选池：设备离线 replan 需在此池上剔除离线设备后重排
        m_sessionScanPool = pool;
        m_sessionMinCad   = minCad > 0 ? minCad : 1;

        // 芯片资源快照：总候选 / 核心驻守（禁重点）/ 弹性（升级链可选）
        LORA_DBG("[CHIPS] 扫描会话芯片池=" << loraChipsText(pool)
                 << " minCad=" << static_cast<int>(minCad > 0 ? minCad : 1)
                 << " 核心驻守=" << loraKeysText(m_garrison.garrisonedKeys())
                 << " 弹性候选=" << loraChipsText(m_garrison.elasticChips(pool))
                 << " 会话任务数=" << m_session.taskCount);
    }

    for (const ScanLaunch &launch : launches) {
        const qint64 id = addTask(std::make_unique<ScanTask>(launch));
        emit taskQueued(id, static_cast<int>(TaskType::Scan));
        m_dispatcher->enqueue(id);
    }

    if (m_session.taskCount == 0) {
        endSessionIfIdle();   // 没有任务建立起来，直接收场
        return false;
    }
    return true;
}

bool TaskManager::startTemplate(const TaskTemplate &tpl,
                                const QList<RxLaunch> &launches)
{
    if (m_session.active) {
        return false;   // A 方案：同一时间只运行一个模板会话
    }
    if (tpl.type != TemplateType::DMRx) {
        return false;   // 本重载只承载控守模板（固定完整参数 → GuardTask）
    }
    for (const RxLaunch &launch : launches) {
        if (launch.candidates.isEmpty()) {
            return false;
        }
    }

    beginSession(tpl);

    for (const RxLaunch &launch : launches) {
        const qint64 id = addTask(std::make_unique<GuardTask>(launch));
        emit taskQueued(id, static_cast<int>(TaskType::Guard));
        m_dispatcher->enqueue(id);
    }

    if (m_session.taskCount == 0) {
        endSessionIfIdle();
        return false;
    }
    return true;
}

bool TaskManager::startTemplate(const TaskTemplate &tpl,
                                const QList<MonitorScanLaunch> &scanItems,
                                const QList<RxLaunch> &monitorItems)
{
    if (m_session.active) {
        return false;   // A 方案：同一时间只运行一个模板会话
    }
    if (tpl.type != TemplateType::Primary) {
        return false;   // 本重载只承载重点检测模板（条目化混合下发）
    }
    const int total = scanItems.size() + monitorItems.size();
    Q_UNUSED(total);
    for (const MonitorScanLaunch &item : scanItems) {
        if (item.launch.candidates.isEmpty()) {
            return false;
        }
    }
    for (const RxLaunch &launch : monitorItems) {
        if (launch.candidates.isEmpty()) {
            return false;
        }
    }

    beginSession(tpl);

    // 条目按 cr 位图分流（模板表 cr 列）：
    //   scanItems    → MonitorScanTask（CAD-only，launch 身份参数 + pollParam 组合表逐组合确认）
    //   monitorItems → MonitorTask（cr 位图单位，参数完整固定监测）
    for (const MonitorScanLaunch &item : scanItems) {
        const qint64 id = addTask(std::make_unique<MonitorScanTask>(item.launch, item.plan));
        emit taskQueued(id, static_cast<int>(TaskType::MonitorScan));
        m_dispatcher->enqueue(id);
    }
    for (const RxLaunch &launch : monitorItems) {
        const qint64 id = addTask(std::make_unique<MonitorTask>(launch));
        emit taskQueued(id, static_cast<int>(TaskType::Monitor));
        m_dispatcher->enqueue(id);
    }

    if (m_session.taskCount == 0) {
        endSessionIfIdle();
        return false;
    }
    return true;
}

void TaskManager::stopSession()
{
    if (!m_session.active) {
        return;
    }
    stopAll();
    endSession(static_cast<int>(TaskState::Cancelled));
}

qint64 TaskManager::currentTemplateId() const
{
    return m_session.active ? m_session.templateId : -1;
}

TemplateType TaskManager::currentTemplateType() const
{
    return m_session.templateType;
}

bool TaskManager::cancelTask(qint64 taskId)
{
    AbstractTask *task = taskById(taskId);
    if (!task || task->state() != TaskState::Queued) {
        return false;
    }
    if (!m_dispatcher->cancel(taskId)) {
        return false;
    }

    finishTask(taskId, TaskState::Cancelled, TaskErrCancelled, 0);
    return true;
}

bool TaskManager::stopTask(qint64 taskId)
{
    AbstractTask *task = taskById(taskId);
    if (!task) {
        return false;
    }

    if (task->state() == TaskState::Queued) {
        return cancelTask(taskId);
    }
    if (task->state() != TaskState::Running) {
        return false;
    }

    if (!task->stop(m_port)) {
        return false;
    }

    // 发射停止当前固件不回 chipTaskFinished，发出即视为结束。
    if (task->type() == TaskType::Tx) {
        finishTask(taskId, TaskState::Finished, 0, 0);
    } else {
        task->setState(TaskState::Stopping);
    }
    return true;
}

void TaskManager::stopAll()
{
    QList<qint64> ids;
    for (const auto &entry : m_tasks) {
        ids.append(entry.first);
    }

    for (qint64 taskId : ids) {
        AbstractTask *task = taskById(taskId);
        if (!task) {
            continue;
        }

        if (task->state() == TaskState::Queued) {
            if (m_dispatcher->cancel(taskId)) {
                finishTask(taskId, TaskState::Cancelled, TaskErrCancelled, 0);
            }
        } else if (task->state() == TaskState::Running) {
            if (!task->stop(m_port)) {
                continue;
            }
            if (task->type() == TaskType::Tx) {
                finishTask(taskId, TaskState::Finished, 0, 0);
            } else {
                task->setState(TaskState::Stopping);
            }
        }
    }
}

int TaskManager::queuedCount() const
{
    return m_dispatcher ? m_dispatcher->queuedCount() : 0;
}

int TaskManager::runningCount() const
{
    return m_running.size();
}

qint64 TaskManager::runningTaskId(DeviceId deviceId, quint8 chip) const
{
    return m_running.value(taskChipKey(deviceId, chip), 0);
}

bool TaskManager::runningMonitorScanIsCrProbe(DeviceId deviceId, quint8 chip) const
{
    AbstractTask *task = taskById(runningTaskId(deviceId, chip));
    auto *scan = dynamic_cast<MonitorScanTask *>(task);
    return scan && scan->isCrProbe();
}

qint64 TaskManager::takeRunning(DeviceId deviceId, quint8 chip)
{
    return m_running.take(taskChipKey(deviceId, chip));
}

void TaskManager::onChipTaskFinished(DeviceId deviceId, quint8 chip,
                                     const lora_ap_stat_t &stat)
{
    const qint64 taskId = takeRunning(deviceId, chip);
    if (taskId == 0) {
        return;
    }

    finishTask(taskId, TaskState::Finished, 0, stat.hits);
}

void TaskManager::onChipTaskAborted(DeviceId deviceId, quint8 chip, int errorCode)
{
    const qint64 taskId = takeRunning(deviceId, chip);
    if (taskId == 0) {
        return;
    }

    finishTask(taskId, TaskState::Aborted, errorCode, 0);
}

void TaskManager::onDeviceRemoved(DeviceId deviceId)
{
    const QList<qint64> queuedIds = m_dispatcher->cancelDevice(deviceId);
    for (qint64 taskId : queuedIds) {
        finishTask(taskId, TaskState::Aborted, TaskErrDeviceRemoved, 0);
    }

    QList<qint64> runningIds;
    for (auto it = m_running.constBegin(); it != m_running.constEnd(); ++it) {
        AbstractTask *task = taskById(it.value());
        if (task && task->deviceId() == deviceId) {
            runningIds.append(it.value());
        }
    }
    for (qint64 taskId : runningIds) {
        finishTask(taskId, TaskState::Aborted, TaskErrDeviceRemoved, 0);
    }

    // 通道资源动态 replan（遗留 #18 精简落地）：会话中设备离线时重排核心驻守。
    // 先区分：离线设备是否承载核心驻守芯片 —— deviceHasCore 为真才重排，
    // 普通弹性芯片离线不动驻守方案（稳定化在 selectCore 内兜底，含横跳抑制）。
    if (m_session.active && m_garrison.deviceHasCore(deviceId)) {
        QList<ChipRef> pool;
        for (const ChipRef &ref : m_sessionScanPool) {
            if (ref.deviceId != deviceId) {
                pool.append(ref);
            }
        }
        m_garrison.selectCore(pool, m_sessionMinCad);
        m_sessionScanPool = pool;   // 剔后的池成为新快照
    }
}

void TaskManager::checkTimeouts()
{
    const qint64 now = nowMs();
    QList<qint64> expired;

    for (auto it = m_running.constBegin(); it != m_running.constEnd(); ++it) {
        AbstractTask *task = taskById(it.value());
        if (!task || task->state() != TaskState::Running) {
            continue;   // 已在停止中，等设备结束信号
        }
        if (task->timeoutMs() <= 0 || task->startedMs() <= 0) {
            continue;
        }
        if (now - task->startedMs() > task->timeoutMs()) {
            expired.append(it.value());
        }
    }

    for (qint64 taskId : expired) {
        AbstractTask *task = taskById(taskId);
        if (!task) {
            continue;
        }
        task->stop(m_port);
        finishTask(taskId, TaskState::Aborted, TaskErrTimeout, 0);
    }
}

void TaskManager::finishTask(qint64 taskId, TaskState state,
                             int errorCode, quint32 hits)
{
    AbstractTask *task = taskById(taskId);
    if (!task) {
        return;
    }

    const DeviceId deviceId = task->deviceId();
    const quint8 chip = task->chip();
    const bool wasRunning = (task->state() == TaskState::Running
                             || task->state() == TaskState::Stopping ||
                             task->state() == TaskState::Aborted);
    // 用户停止（取消/已发 STOP）与设备移除必须终止，不允许多步续跑。
    const bool userStopped = (state == TaskState::Cancelled
                              || task->state() == TaskState::Stopping);

    task->setState(state);
    m_running.remove(taskChipKey(deviceId, chip));

    // 多步任务未走完：推进游标后重新入队续跑——不发结束信号、不删任务。
    // 重点扫描按频率段续跑，控守按 CR 序列续跑：dynamic_cast 能力查询，
    // 单步任务 cast 为空直接收尾（与 New 的任务特判风格一致，APQLoraScheduler.cpp:1643/2691）。
    // 单步超时/固件错误视为"该组合无果"，跳过继续（CRRecvMission 试错语义）；
    // 整体耗时 = 组合数 × 单步窗口，天然有界。
    if (!userStopped && errorCode != TaskErrDeviceRemoved) {
        auto *monitorScan = dynamic_cast<MonitorScanTask *>(task);
        if (monitorScan && monitorScan->advance()) {
            TM_DBG("多步续跑 id=" << taskId << " type=" << taskTypeName(task->type())
                   << " 步=" << monitorScan->stepIndex() + 1 << "/" << monitorScan->stepCount()
                   << " d" << static_cast<int>(deviceId) << "/c" << static_cast<int>(chip));
            task->setState(TaskState::Queued);
            // 顺序关键：先回队（queueChanged 时任务已在队列，endSessionIfIdle 不会
            // 因 running 刚清空而误收会话），再释放芯片触发重新派发。
            m_dispatcher->enqueue(taskId);
            m_dispatcher->markChipIdle(deviceId, chip);
            return;
        }
        auto *guard = dynamic_cast<GuardTask *>(task);
        if (guard && guard->advance()) {
            TM_DBG("多步续跑 id=" << taskId << " type=" << taskTypeName(task->type())
                   << " 步=" << guard->stepIndex() + 1 << "/" << guard->stepCount()
                   << " d" << static_cast<int>(deviceId) << "/c" << static_cast<int>(chip));
            task->setState(TaskState::Queued);
            m_dispatcher->enqueue(taskId);
            m_dispatcher->markChipIdle(deviceId, chip);
            return;
        }
    }

    TM_DBG("任务收尾 id=" << taskId << " type=" << taskTypeName(task->type())
           << " 状态=" << static_cast<int>(state) << " err=" << errorCode
           << " 命中=" << hits
           << " d" << static_cast<int>(deviceId) << "/c" << static_cast<int>(chip)
           << " | 剩余任务=" << static_cast<int>(m_tasks.size())
           << " 队列=" << m_dispatcher->queuedCount()
           << " 运行=" << m_running.size());

    if (state == TaskState::Finished) {
        emit taskDone(taskId, deviceId, chip, hits);
    } else {
        emit taskFailed(taskId, deviceId, chip, errorCode);
    }

    if (wasRunning) {
        m_dispatcher->markChipIdle(deviceId, chip);
    }

    m_tasks.erase(taskId);
    endSessionIfIdle();
}