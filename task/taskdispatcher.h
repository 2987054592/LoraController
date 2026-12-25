#ifndef TASKDISPATCHER_H
#define TASKDISPATCHER_H

#include <QObject>
#include <QList>
#include <QSet>
#include <QHash>
#include <array>
#include <bitset>
#include "itaskcommandport.h"
#include "itaskcontext.h"

class QTimer;

// 只做调度：入队、老化、选芯片、下发、重试；不创建任务、不持有任务。
// #18 调度增强（2026-12-23）：
//   ① 单队列 → 256 优先级桶 + 非空位掩码（替代线性扫描 pickBestIndex）；
//   ② 退避语义对齐 New processNextScheduleTime：随机窗口随重试放大、
//      按优先级反向收缩；时间窗未到/候选全忙的任务在弹桶时跳过不弹
//      （全忙不算失败，只留在桶内等老化/资源空出）；
//   ③ 派发失败回队 + 单任务 continue 不再打断本轮派发预算（止血修复）。
//   仍保留 200ms 定时器驱动 + 老化由 effectivePriority 现算（不引 worker 线程/最小堆）。
class TaskDispatcher : public QObject
{
    Q_OBJECT
public:
    TaskDispatcher(ITaskCommandPort *port, ITaskContext *context,
                   QObject *parent = nullptr);

    void enqueue(qint64 taskId);
    bool cancel(qint64 taskId);
    QList<qint64> cancelDevice(quint8 deviceId);
    void clear();

    void markChipIdle(quint8 deviceId, quint8 chip);
    bool isChipBusy(quint8 deviceId, quint8 chip) const;
    int queuedCount() const { return m_queueCount; }

public slots:
    void dispatch();

signals:
    void taskDispatched(qint64 taskId, int taskType);
    void taskDeferred(qint64 taskId, int errorCode);
    void taskFailed(qint64 taskId, int errorCode);
    void queueChanged();

private:
    static constexpr int kPriorityBucketCount = 256;   // 有效优先级桶数量（0..255）
    static constexpr qint64 kScheduleIntervalMs = 300;    // 退避随机窗口步进（对齐 New SCHEDULE_INTERVAL_MS）

    // 从候选集里挑一颗：设备在线 + 芯片空闲 + 未被禁止。
    // 找到写入 out 并返回 true；全忙/全禁/全离线返回 false。
    bool firstFreeChip(const AbstractTask *task, ChipRef *out) const;
    // 入桶：按有效优先级归入对应桶尾，维护非空掩码与计数（幂等：已在桶中不作重复入队）。
    void placeIntoBucket(qint64 taskId, int priority);
    // 从最高非空桶向下扫描，桶内从头找到第一个"时间窗已到 + 候选可用"的任务弹出。
    // 时间窗未到 / 候选全忙 / 任务失效的任务跳过不弹（全忙不算失败）；
    // 所有桶都无可派发任务返回 0（对应 New popHighestPriorityNodeLocked 扫桶语义）。
    qint64 popNext(qint64 nowMs);
    // 老化体检：清出失效任务；有效优先级因老化上移的任务移入新桶。
    void rebalanceBuckets(qint64 nowMs);
    void scheduleRetry(qint64 taskId);
    void handleSendFailure(qint64 taskId, int errorCode);
    static qint64 nowMs();

    ITaskCommandPort *m_port = nullptr;
    ITaskContext *m_context = nullptr;
    std::array<QList<qint64>, kPriorityBucketCount> m_buckets;  // 索引 = 有效优先级
    std::bitset<kPriorityBucketCount> m_nonEmptyMask;           // 非空桶位掩码
    QHash<qint64, int> m_taskBucket;                            // taskId -> 所在桶索引（O(1) 移桶/删除）
    int m_queueCount = 0;                                       // queuedCount 缓存
    QSet<quint64> m_busyChips;
    quint8 m_chipCursor = 0;        // 挑选起点游标：轮询/随机起点避免偏载
    QTimer *m_timer = nullptr;
    bool m_dispatching = false;
};

#endif // TASKDISPATCHER_H