#ifndef TASKDISPATCHER_H
#define TASKDISPATCHER_H

#include <QObject>
#include <QList>
#include <QSet>
#include "itaskcommandport.h"
#include "itaskcontext.h"

class QTimer;

// 只做调度：入队、老化、选芯片、下发、重试；不创建任务、不持有任务。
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
    int queuedCount() const { return m_queue.size(); }

public slots:
    void dispatch();

signals:
    void taskDispatched(qint64 taskId, int taskType);
    void taskDeferred(qint64 taskId, int errorCode);
    void taskFailed(qint64 taskId, int errorCode);
    void queueChanged();

private:
    // 从候选集里挑一颗：设备在线 + 芯片空闲 + 未被禁止。
    // 找到写入 out 并返回 true；全忙/全禁/全离线返回 false。
    bool firstFreeChip(const AbstractTask *task, ChipRef *out) const;
    int pickBestIndex(qint64 nowMs) const;
    void pruneInvalid();
    void scheduleRetry(qint64 taskId);
    void handleSendFailure(qint64 taskId, int errorCode);
    static qint64 nowMs();

    ITaskCommandPort *m_port = nullptr;
    ITaskContext *m_context = nullptr;
    QList<qint64> m_queue;          // 只存 taskId
    QSet<quint64> m_busyChips;
    quint8 m_chipCursor = 0;        // 挑选起点游标：轮询/随机起点避免偏载
    QTimer *m_timer = nullptr;
    bool m_dispatching = false;
};

#endif // TASKDISPATCHER_H