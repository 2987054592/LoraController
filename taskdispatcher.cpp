#include "taskdispatcher.h"
#include "abstracttask.h"
#include "loradebug.h"

#include <QDateTime>
#include <QTimer>

// 调度诊断：[SCHED] 派发/回队/重试/芯片占用，受 LORA_TASK_DEBUG 总开关控制
#define SD_DBG(...) LORA_DBG("[SCHED] " << __VA_ARGS__)

TaskDispatcher::TaskDispatcher(ITaskCommandPort *port, ITaskContext *context,
                               QObject *parent)
    : QObject(parent)
    , m_port(port)
    , m_context(context)
{
    Q_ASSERT(m_port);
    Q_ASSERT(m_context);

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
    AbstractTask *task = m_context->taskById(taskId);
    if (!task) {
        return;
    }

    task->setState(TaskState::Queued);
    task->markEnqueued(nowMs());

    if (!m_queue.contains(taskId)) {
        m_queue.append(taskId);
    }

    SD_DBG("入队 id=" << taskId << " type=" << taskTypeName(task->type())
           << " 候选=" << loraChipsText(task->candidates())
           << " | 队列=" << m_queue.size() << " 忙芯片=" << m_busyChips.size());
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
        AbstractTask *task = m_context->taskById(m_queue.at(i));
        if (!task) {
            ids.append(m_queue.takeAt(i));   // 任务已失效，一并清出队列
            continue;
        }
        // 候选可跨设备：掉线设备的芯片本来就会被 firstFreeChip 跳过，
        // 所以掉线时只把它从候选里剔除，任务继续留在队列等待；
        // 候选被剔光、任务已无目标可选时，才真正取消。
        QList<ChipRef> pruned;
        for (const ChipRef &ref : task->candidates()) {
            if (ref.deviceId != deviceId) {
                pruned.append(ref);
            }
        }
        if (pruned.isEmpty()) {
            ids.append(m_queue.takeAt(i));
        } else {
            task->setCandidates(pruned);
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
    SD_DBG("芯片空闲 d" << static_cast<int>(deviceId) << "/c" << static_cast<int>(chip)
           << " | 忙芯片剩=" << m_busyChips.size() << " 队列=" << m_queue.size());
    dispatch();
}

bool TaskDispatcher::isChipBusy(quint8 deviceId, quint8 chip) const
{
    return m_busyChips.contains(taskChipKey(deviceId, chip));
}

void TaskDispatcher::pruneInvalid()
{
    for (int i = m_queue.size() - 1; i >= 0; --i) {
        AbstractTask *task = m_context->taskById(m_queue.at(i));
        if (!task || task->state() != TaskState::Queued) {
            m_queue.removeAt(i);
        }
    }
}

bool TaskDispatcher::firstFreeChip(const AbstractTask *task, ChipRef *out) const
{
    if (!task) {
        return false;
    }

    const QList<ChipRef> &refs = task->candidates();
    const int count = refs.size();
    if (count <= 0) {
        return false;
    }

    const int start = static_cast<int>(m_chipCursor) % count;
    for (int i = 0; i < count; ++i) {
        const ChipRef &ref = refs.at((start + i) % count);
        // 排队期 m_target 未定：设备在线必须按候选逐个判断，不能用 task->deviceId()。
        if (!m_port->isDeviceOnline(ref.deviceId)) {
            continue;
        }
        // 整体禁止任务策略：该芯片被禁止跑本类任务就跳过。
        if (!m_context->isChipTaskAllowed(ref.deviceId, ref.chip,
                                           static_cast<int>(task->type()))) {
            continue;
        }
        if (isChipBusy(ref.deviceId, ref.chip)) {
            continue;
        }
        if (out) {
            *out = ref;
        }
        return true;
    }
    return false;
}

int TaskDispatcher::pickBestIndex(qint64 now) const
{
    int best = -1;
    int bestPriority = -1;
    qint64 bestEnqueue = 0;
    qint64 bestId = 0;

    for (int i = 0; i < m_queue.size(); ++i) {
        AbstractTask *task = m_context->taskById(m_queue.at(i));
        if (!task) {
            continue;
        }
        if (task->notBeforeMs() > now) {
            continue;
        }
        // 设备在线已在 firstFreeChip 内按候选逐个判断，这里不重复检查。
        if (!firstFreeChip(task, nullptr)) {
            continue;   // 候选全忙/全禁/全离线：留在队列等后续机会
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
        AbstractTask *task = m_context->taskById(taskId);
        if (!task) {
            continue;
        }

        ChipRef chosen;
        if (!firstFreeChip(task, &chosen)) {
            // 候选全忙/全禁/全离线：原优先级回队，等资源空出来再试。
            SD_DBG("等待 id=" << taskId << " type=" << taskTypeName(task->type())
                   << " 候选全忙/禁/离线=" << loraChipsText(task->candidates())
                   << " 有效优先级=" << task->effectivePriority(nowMs())
                   << " | 队列=" << m_queue.size() << " 忙芯片=" << m_busyChips.size());
            m_queue.insert(qMin(index, m_queue.size()), taskId);
            break;
        }

        task->assignChip(chosen);   // 回填设备+芯片，send/stop/m_running 都用它
        ++m_chipCursor;             // 轮询起点前进，避免总压在第一颗候选

        const quint64 busyKey = chipKey(chosen);
        m_busyChips.insert(busyKey);

        const bool sent = task->send(m_port,
            [this, taskId, busyKey](bool ok, int errorCode) {
                if (ok) {
                    return;   // 成功：等设备结束/异常信号
                }

                AbstractTask *cbTask = m_context->taskById(taskId);
                if (!cbTask || cbTask->state() != TaskState::Running) {
                    return;   // 任务已结束/取消，迟到回调直接丢弃
                }

                m_busyChips.remove(busyKey);
                if (cbTask->retryCount() < cbTask->maxRetry()) {
                    scheduleRetry(taskId);
                } else {
                    SD_DBG("放弃 id=" << taskId << " ACK失败 err=" << errorCode
                           << " 重试耗尽=" << cbTask->retryCount() << "/" << cbTask->maxRetry());
                    cbTask->setState(TaskState::Aborted);
                    emit taskFailed(taskId, errorCode);
                }
                dispatch();
            });

        if (!sent) {
            m_busyChips.remove(busyKey);
            handleSendFailure(taskId, TaskErrSendFailed);
        } else {
            task->deferTo(0);   // 已真正下发：清掉重试退避，后续多步推进不再被旧时间窗卡住
            task->setState(TaskState::Running);
            task->markStarted(nowMs());
            SD_DBG("下发 id=" << taskId << " type=" << taskTypeName(task->type())
                   << " → d" << static_cast<int>(chosen.deviceId)
                   << "/c" << static_cast<int>(chosen.chip)
                   << " 优先级=" << task->effectivePriority(nowMs())
                   << " | 队列剩=" << m_queue.size()
                   << " 忙芯片=" << m_busyChips.size()
                   << " 占用=" << loraKeysText(m_busyChips));
            emit taskDispatched(taskId, static_cast<int>(task->type()));
        }
    }

    m_dispatching = false;
    emit queueChanged();
}

void TaskDispatcher::handleSendFailure(qint64 taskId, int errorCode)
{
    AbstractTask *task = m_context->taskById(taskId);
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
    AbstractTask *task = m_context->taskById(taskId);
    if (!task) {
        return;
    }

    task->incRetry();
    task->setState(TaskState::Queued);
    task->deferTo(nowMs() + 1000LL * task->retryCount());

    if (!m_queue.contains(taskId)) {
        m_queue.append(taskId);
    }

    SD_DBG("重试 id=" << taskId << " 第" << task->retryCount() << "次"
           << " 延迟至+" << task->retryCount() << "s"
           << " | 队列=" << m_queue.size());
    emit taskDeferred(taskId, TaskErrSendFailed);
    emit queueChanged();
}