#ifndef ABSTRACTTASK_H
#define ABSTRACTTASK_H

#include <QString>
#include <functional>
#include "tasktypes.h"

class ITaskCommandPort;

// 任务基类：只管自身参数、状态与下发动作，不负责排队。
class AbstractTask
{
public:
    AbstractTask(TaskType type, quint8 deviceId, quint8 chip)
        : m_type(type), m_deviceId(deviceId), m_chip(chip) {}

    virtual ~AbstractTask() = default;

    qint64 id() const { return m_id; }
    void setId(qint64 id) { m_id = id; }

    TaskType type() const { return m_type; }
    quint8 deviceId() const { return m_deviceId; }
    quint8 chip() const { return m_chip; }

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
    quint8 m_deviceId = 0;
    quint8 m_chip = 1;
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
