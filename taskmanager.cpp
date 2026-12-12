#include "taskmanager.h"
#include "tasks.h"

#include <QDateTime>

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
    task->markEnqueued(nowMs());
    task->setState(TaskState::Queued);

    m_tasks.emplace(id, std::move(task));
    m_session.taskCount++;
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

    m_session.active = false;
    m_session.endedMs = nowMs();
    emit sessionChanged(m_session.id, false);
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
        return false;   // Scan 模板只能配 ScanLaunch
    }
    for (const ScanLaunch &launch : launches) {
        if (launch.candidates.isEmpty()) {
            return false;   // 候选是目标的唯一来源
        }
    }

    beginSession(tpl);   // 显式开场并按模板透传建任务，模板不持有数据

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
    if (tpl.type != TemplateType::Primary && tpl.type != TemplateType::DMRx) {
        return false;   // RxLaunch 只配重点监测/控守模板
    }
    for (const RxLaunch &launch : launches) {
        if (launch.candidates.isEmpty()) {
            return false;
        }
    }

    beginSession(tpl);

    // Primary → 控守（MonitorTask），DMRx → 坚守（GuardTask），类型由模板决定。
    const bool asMonitor = (tpl.type == TemplateType::Primary);

    for (const RxLaunch &launch : launches) {
        if (asMonitor && launch.req.execTimes == 0) {
            continue;   // 控守必须 >0
        }
        const qint64 id = asMonitor
                ? addTask(std::make_unique<MonitorTask>(launch))
                : addTask(std::make_unique<GuardTask>(launch));
        emit taskQueued(id, asMonitor
                                ? static_cast<int>(TaskType::Monitor)
                                : static_cast<int>(TaskType::Guard));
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

    m_session.active = false;
    m_session.endedMs = nowMs();
    emit sessionChanged(m_session.id, false);
}

qint64 TaskManager::currentTemplateId() const
{
    return m_session.active ? m_session.templateId : -1;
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

    task->setState(state);
    m_running.remove(taskChipKey(deviceId, chip));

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