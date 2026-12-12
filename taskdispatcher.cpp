#include "taskdispatcher.h"
#include "abstracttask.h"

#include <QDateTime>
#include <QTimer>

TaskDispatcher::TaskDispatcher(ITaskCommandPort *port, ITaskRegistry *registry,
                               QObject *parent)
    : QObject(parent)
    , m_port(port)
    , m_registry(registry)
{
    Q_ASSERT(m_port);
    Q_ASSERT(m_registry);

    m_timer = new QTimer(this);
    m_timer->setInterval(200);
    connect(m_timer, &QTimer::timeout, this, &TaskDispatcher::dispatch);
    m_timer->start();
}

qint64 TaskDispatcher::nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

void TaskDispatcher::enqueue(qint64 taskId)
{
    if (taskId == 0) {
        return;
    }
    AbstractTask *task = m_registry->taskById(taskId);
    if (!task) {
        return;
    }

    task->setState(TaskState::Queued);
    task->markEnqueued(nowMs());

    if (!m_queue.contains(taskId)) {
        m_queue.append(taskId);
    }

    emit queueChanged();
    dispatch();
}

bool TaskDispatcher::cancel(qint64 taskId)
{
    const int index = m_queue.indexOf(taskId);
    if (index < 0) {
        return false;
    }
    m_queue.removeAt(index);
    emit queueChanged();
    return true;
}

QList<qint64> TaskDispatcher::cancelDevice(quint8 deviceId)
{
    QList<qint64> ids;
    for (int i = m_queue.size() - 1; i >= 0; --i) {
        AbstractTask *task = m_registry->taskById(m_queue.at(i));
        if (!task || task->deviceId() == deviceId) {
            ids.append(m_queue.takeAt(i));
        }
    }
    if (!ids.isEmpty()) {
        emit queueChanged();
    }
    return ids;
}

void TaskDispatcher::clear()
{
    m_queue.clear();
    m_busyChips.clear();
    emit queueChanged();
}

void TaskDispatcher::markChipIdle(quint8 deviceId, quint8 chip)
{
    m_busyChips.remove(taskChipKey(deviceId, chip));
    dispatch();
}

bool TaskDispatcher::isChipBusy(quint8 deviceId, quint8 chip) const
{
    return m_busyChips.contains(taskChipKey(deviceId, chip));
}

void TaskDispatcher::pruneInvalid()
{
    for (int i = m_queue.size() - 1; i >= 0; --i) {
        AbstractTask *task = m_registry->taskById(m_queue.at(i));
        if (!task || task->state() != TaskState::Queued) {
            m_queue.removeAt(i);
        }
    }
}

int TaskDispatcher::pickBestIndex(qint64 now) const
{
    int best = -1;
    int bestPriority = -1;
    qint64 bestEnqueue = 0;
    qint64 bestId = 0;

    for (int i = 0; i < m_queue.size(); ++i) {
        AbstractTask *task = m_registry->taskById(m_queue.at(i));
        if (!task) {
            continue;
        }
        if (task->notBeforeMs() > now) {
            continue;
        }
        if (!m_port->isDeviceOnline(task->deviceId())) {
            continue;
        }
        if (isChipBusy(task->deviceId(), task->chip())) {
            continue;
        }

        const int priority = task->effectivePriority(now);
        const bool better = (best < 0)
                || (priority > bestPriority)
                || (priority == bestPriority && task->enqueueMs() < bestEnqueue)
                || (priority == bestPriority && task->enqueueMs() == bestEnqueue
                    && task->id() < bestId);
        if (better) {
            best = i;
            bestPriority = priority;
            bestEnqueue = task->enqueueMs();
            bestId = task->id();
        }
    }
    return best;
}

void TaskDispatcher::dispatch()
{
    if (m_dispatching) {
        return;
    }
    m_dispatching = true;

    pruneInvalid();

    int budget = 16;
    while (budget-- > 0) {
        const int index = pickBestIndex(nowMs());
        if (index < 0) {
            break;
        }

        const qint64 taskId = m_queue.takeAt(index);
        AbstractTask *task = m_registry->taskById(taskId);
        if (!task) {
            continue;
        }

        m_busyChips.insert(taskChipKey(task->deviceId(), task->chip()));

        const bool sent = task->send(m_port,
            [this, taskId](bool ok, int errorCode) {
                if (ok) {
                    return;   // 成功：等设备结束/异常信号
                }

                AbstractTask *cbTask = m_registry->taskById(taskId);
                if (!cbTask || cbTask->state() != TaskState::Running) {
                    return;   // 任务已结束/取消，迟到回调直接丢弃
                }

                m_busyChips.remove(taskChipKey(cbTask->deviceId(), cbTask->chip()));
                if (cbTask->retryCount() < cbTask->maxRetry()) {
                    scheduleRetry(taskId);
                } else {
                    cbTask->setState(TaskState::Aborted);
                    emit taskFailed(taskId, errorCode);
                }
                dispatch();
            });

        if (!sent) {
            m_busyChips.remove(taskChipKey(task->deviceId(), task->chip()));
            handleSendFailure(taskId, TaskErrSendFailed);
        } else {
            task->setState(TaskState::Running);
            task->markStarted(nowMs());
            emit taskDispatched(taskId, static_cast<int>(task->type()));
        }
    }

    m_dispatching = false;
    emit queueChanged();
}

void TaskDispatcher::handleSendFailure(qint64 taskId, int errorCode)
{
    AbstractTask *task = m_registry->taskById(taskId);
    if (!task) {
        return;
    }

    if (task->retryCount() < task->maxRetry()) {
        scheduleRetry(taskId);
    } else {
        task->setState(TaskState::Aborted);
        emit taskFailed(taskId, errorCode);
    }
}

void TaskDispatcher::scheduleRetry(qint64 taskId)
{
    AbstractTask *task = m_registry->taskById(taskId);
    if (!task) {
        return;
    }

    task->incRetry();
    task->setState(TaskState::Queued);
    task->deferTo(nowMs() + 1000LL * task->retryCount());

    if (!m_queue.contains(taskId)) {
        m_queue.append(taskId);
    }

    emit taskDeferred(taskId, TaskErrSendFailed);
    emit queueChanged();
}
