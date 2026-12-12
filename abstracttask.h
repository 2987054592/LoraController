#ifndef ABSTRACTTASK_H
#define ABSTRACTTASK_H

#include <QString>
#include <QList>
#include <functional>
#include <algorithm>
#include "tasktypes.h"
#include "loracommonstruct.h"

class ITaskCommandPort;

// 任务基类：只管自身参数、状态与下发动作，不负责排队。
// 候选集是 ChipRef（设备+芯片），一个任务可跨多台设备挑芯片；
// 最终下发目标由调度器 assignChip 回填到 m_target。
class AbstractTask
{
public:
    AbstractTask(TaskType type, const QList<ChipRef> &candidates)
        : m_type(type)
        , m_candidates(candidates)
        , m_target(candidates.isEmpty() ? ChipRef{} : candidates.first())
    {
    }

    virtual ~AbstractTask() = default;

    qint64 id() const { return m_id; }
    void setId(qint64 id) { m_id = id; }

    TaskType type() const { return m_type; }

    // 调度器选定的最终下发目标（设备+芯片）；dispatch 时用 assignChip 回填。
    // 排队期间 m_target 取候选首项仅为占位，不代表已派发。
    DeviceId deviceId() const { return m_target.deviceId; }
    quint8 chip() const { return m_target.chip; }
    ChipRef target() const { return m_target; }
    void assignChip(const ChipRef &ref) { m_target = ref; }

    const QList<ChipRef> &candidates() const { return m_candidates; }
    void setCandidates(const QList<ChipRef> &refs) {
        m_candidates = refs;
        if (refs.isEmpty()) {
            m_target = ChipRef{};
        } else if (std::none_of(refs.cbegin(), refs.cend(),
                                [this](const ChipRef &r) { return r == m_target; })) {
            m_target = refs.first();
        }
    }

    TaskState state() const { return m_state; }
    void setState(TaskState state) { m_state = state; }

    int basePriority() const { return m_basePriority; }
    void setBasePriority(int priority) { m_basePriority = priority; }

    qint64 enqueueMs() const { return m_enqueueMs; }
    void markEnqueued(qint64 nowMs) {
        if (m_enqueueMs == 0) m_enqueueMs = nowMs;
    }

    qint64 notBeforeMs() const { return m_notBeforeMs; }
    void deferTo(qint64 ms) { m_notBeforeMs = ms; }

    int retryCount() const { return m_retryCount; }
    void incRetry() { ++m_retryCount; }
    int maxRetry() const { return m_maxRetry; }
    void setMaxRetry(int retry) { m_maxRetry = retry; }

    qint64 startedMs() const { return m_startedMs; }
    void markStarted(qint64 nowMs) { m_startedMs = nowMs; }

    int timeoutMs() const { return m_timeoutMs; }
    void setTimeoutMs(int ms) { m_timeoutMs = ms; }

    // 老化：基础优先级 + 等待时长奖励，不按任务类型区分。
    int effectivePriority(qint64 nowMs) const {
        if (m_enqueueMs <= 0) return m_basePriority;
        const qint64 waited = nowMs - m_enqueueMs;
        int bonus = static_cast<int>(waited / kTaskAgingStepMs);
        if (bonus < 0) bonus = 0;
        if (bonus > kTaskMaxAging) bonus = kTaskMaxAging;
        return m_basePriority + bonus;
    }

    virtual QString name() const = 0;
    virtual bool send(ITaskCommandPort *port,
                      std::function<void(bool ok, int errorCode)> cb) = 0;
    virtual bool stop(ITaskCommandPort *port) const = 0;

protected:
    qint64 m_id = 0;
    TaskType m_type = TaskType::Unknown;
    QList<ChipRef> m_candidates; // 候选集：只能从这里面挑芯片
    ChipRef m_target;            // assignChip 回填的最终下发目标

    TaskState m_state = TaskState::Queued;
    int m_basePriority = kTaskBasePriority;

    qint64 m_enqueueMs = 0;
    qint64 m_notBeforeMs = 0;
    int m_retryCount = 0;
    int m_maxRetry = 2;

    qint64 m_startedMs = 0;
    int m_timeoutMs = 0;
};

#endif // ABSTRACTTASK_H
