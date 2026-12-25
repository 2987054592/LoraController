#include "taskdispatcher.h"
#include "abstracttask.h"
#include "loradebug.h"

#include <QDateTime>
#include <QRandomGenerator>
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

    placeIntoBucket(taskId, task->effectivePriority(nowMs()));

    SD_DBG("入队 id=" << taskId << " type=" << taskTypeName(task->type())
           << " 候选=" << loraChipsText(task->candidates())
           << " | 队列=" << m_queueCount << " 忙芯片=" << m_busyChips.size());
    emit queueChanged();
    dispatch();
}

bool TaskDispatcher::cancel(qint64 taskId)
{
    const int pri = m_taskBucket.value(taskId, -1);
    if (pri < 0) {
        return false;
    }
    m_buckets[pri].removeAll(taskId);
    m_taskBucket.remove(taskId);
    --m_queueCount;
    if (m_buckets[pri].isEmpty()) {
        m_nonEmptyMask.reset(pri);
    }
    emit queueChanged();
    return true;
}

QList<qint64> TaskDispatcher::cancelDevice(quint8 deviceId)
{
    QList<qint64> ids;
    for (int pri = 0; pri < kPriorityBucketCount; ++pri) {
        QList<qint64> &bucket = m_buckets[pri];
        for (int i = bucket.size() - 1; i >= 0; --i) {
            const qint64 taskId = bucket.at(i);
            AbstractTask *task = m_context->taskById(taskId);
            if (!task) {
                bucket.removeAt(i);   // 任务已失效，一并清出队列
                m_taskBucket.remove(taskId);
                --m_queueCount;
                ids.append(taskId);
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
                bucket.removeAt(i);
                m_taskBucket.remove(taskId);
                --m_queueCount;
                ids.append(taskId);
            } else {
                task->setCandidates(pruned);
            }
        }
        if (bucket.isEmpty()) {
            m_nonEmptyMask.reset(pri);
        }
    }
    if (!ids.isEmpty()) {
        emit queueChanged();
    }
    return ids;
}

void TaskDispatcher::clear()
{
    for (auto &bucket : m_buckets) {
        bucket.clear();
    }
    m_nonEmptyMask.reset();
    m_taskBucket.clear();
    m_queueCount = 0;
    m_busyChips.clear();
    emit queueChanged();
}

void TaskDispatcher::markChipIdle(quint8 deviceId, quint8 chip)
{
    m_busyChips.remove(taskChipKey(deviceId, chip));
    SD_DBG("芯片空闲 d" << static_cast<int>(deviceId) << "/c" << static_cast<int>(chip)
           << " | 忙芯片剩=" << m_busyChips.size() << " 队列=" << m_queueCount);
    dispatch();
}

bool TaskDispatcher::isChipBusy(quint8 deviceId, quint8 chip) const
{
    return m_busyChips.contains(taskChipKey(deviceId, chip));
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

void TaskDispatcher::placeIntoBucket(qint64 taskId, int priority)
{
    // 幂等：已在桶中不作重复入队（enqueue/scheduleRetry 可能撞上已在桶里的任务）。
    if (m_taskBucket.contains(taskId)) {
        return;
    }
    const int pri = qBound(0, priority, kPriorityBucketCount - 1);
    m_buckets[pri].append(taskId);
    m_taskBucket.insert(taskId, pri);
    ++m_queueCount;
    m_nonEmptyMask.set(pri);
}

qint64 TaskDispatcher::popNext(qint64 nowMs)
{
    for (int pri = kPriorityBucketCount - 1; pri >= 0; --pri) {
        if (!m_nonEmptyMask.test(pri)) {
            continue;
        }
        QList<qint64> &bucket = m_buckets[pri];
        for (int i = 0; i < bucket.size(); ++i) {
            const qint64 taskId = bucket.at(i);
            AbstractTask *task = m_context->taskById(taskId);
            if (!task || task->state() != TaskState::Queued) {
                // 任务已失效/不在排队态：顺手清出桶。
                bucket.removeAt(i);
                m_taskBucket.remove(taskId);
                --m_queueCount;
                --i;
                continue;
            }
            // 退避时间窗未到：跳过不弹，留在桶内经老化/时间推移后重试。
            if (task->notBeforeMs() > nowMs) {
                continue;
            }
            // 候选全忙/全禁/全离线：跳过不弹，全忙不算失败（对齐 New
            // popHighestPriorityNodeLocked 的 hasCompatibleAvailableWorker 语义）。
            if (!firstFreeChip(task, nullptr)) {
                continue;
            }
            // 弹桶：区内按入队序（桶尾追加、桶头先弹）天然满足 FIFO。
            bucket.removeAt(i);
            m_taskBucket.remove(taskId);
            --m_queueCount;
            if (bucket.isEmpty()) {
                m_nonEmptyMask.reset(pri);
            }
            return taskId;
        }
        if (bucket.isEmpty()) {
            m_nonEmptyMask.reset(pri);
        }
    }
    return 0;
}

void TaskDispatcher::rebalanceBuckets(qint64 nowMs)
{
    for (int pri = 0; pri < kPriorityBucketCount; ++pri) {
        if (!m_nonEmptyMask.test(pri)) {
            continue;
        }
        QList<qint64> &bucket = m_buckets[pri];
        for (int i = bucket.size() - 1; i >= 0; --i) {
            const qint64 taskId = bucket.at(i);
            AbstractTask *task = m_context->taskById(taskId);
            if (!task || task->state() != TaskState::Queued) {
                bucket.removeAt(i);
                m_taskBucket.remove(taskId);
                --m_queueCount;
                continue;
            }
            const int eff = task->effectivePriority(nowMs);
            if (eff != pri) {
                // 老化让有效优先级上移：摘出再入新桶；placeIntoBucket 会补回计数。
                bucket.removeAt(i);
                m_taskBucket.remove(taskId);
                --m_queueCount;
                placeIntoBucket(taskId, eff);
            }
        }
        if (bucket.isEmpty()) {
            m_nonEmptyMask.reset(pri);
        }
    }
}

void TaskDispatcher::dispatch()
{
    if (m_dispatching) {
        return;
    }
    m_dispatching = true;

    const qint64 now = nowMs();
    rebalanceBuckets(now);

    int budget = 16;
    while (budget-- > 0) {
        const qint64 taskId = popNext(now);
        if (taskId == 0) {
            break;
        }

        AbstractTask *task = m_context->taskById(taskId);
        if (!task) {
            continue;   // popNext 已顺手清失效，此处仅防御
        }

        ChipRef chosen;
        if (!firstFreeChip(task, &chosen)) {
            // 出桶后状态突变（弹桶校验通过、到真实下发间资源被占）：原优先级回队，
            // 不降级不退避（全忙不算失败）；此处原为 break，会终止本轮剩余派发预算，
            // 后续任务要等下一个 200ms tick 才被调度——改 continue 只回队当前任务，
            // 本轮继续派发其它有资源任务（budget=16 兜底，不会死循环）。
            SD_DBG("等待 id=" << taskId << " type=" << taskTypeName(task->type())
                   << " 候选全忙/禁/离线=" << loraChipsText(task->candidates())
                   << " 有效优先级=" << task->effectivePriority(now)
                   << " | 队列=" << m_queueCount << " 忙芯片=" << m_busyChips.size());
            placeIntoBucket(taskId, task->effectivePriority(now));
            continue;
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
                   << " 优先级=" << task->effectivePriority(now)
                   << " | 队列剩=" << m_queueCount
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

    // 对齐 New processNextScheduleTime 退避窗口：
    //   retryWindow = max(1, retryCount × ((255-effPri)/32 + 1))
    //   即重试窗口随重试次数线性放大、按优先级反向收缩（高优先级任务窗口更窄）。
    constexpr quint32 kPriorityWindowStep = 32;
    const quint32 maxPriority = kPriorityBucketCount - 1;
    const int eff = task->effectivePriority(nowMs());
    const quint32 inversePriority = maxPriority
            - static_cast<quint32>(qBound(0, eff, kPriorityBucketCount - 1));
    const quint32 priorityWindowFactor = inversePriority / kPriorityWindowStep + 1;
    const quint32 retryWindow = qMax<quint32>(
                1, static_cast<quint32>(task->retryCount()) * priorityWindowFactor);
    const quint32 nextBoost = QRandomGenerator::global()->bounded(retryWindow);
    task->deferTo(nowMs() + static_cast<qint64>(nextBoost) * kScheduleIntervalMs);

    // 有兼容通道但下发失败：降 1 级回队（对齐 New 派发失败分岔的 newPriority-1），
    // 老化仍会在后续 rebalance 中把优先级往上抬，防饿死语义不变。
    const int downgraded = qMax(0, eff - 1);
    placeIntoBucket(taskId, downgraded);

    SD_DBG("重试 id=" << taskId << " 第" << task->retryCount() << "次"
           << " 退避≤+" << static_cast<qint64>(retryWindow) * kScheduleIntervalMs << "ms"
           << " 优先级=" << eff
           << " | 队列=" << m_queueCount);
    emit taskDeferred(taskId, TaskErrSendFailed);
    emit queueChanged();
}