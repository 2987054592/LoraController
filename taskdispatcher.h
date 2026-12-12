#ifndef TASKDISPATCHER_H
#define TASKDISPATCHER_H

#include <QObject>
#include <QList>
#include <QSet>
#include "itaskcommandport.h"
#include "itaskregistry.h"

class QTimer;

// 只做调度：入队、老化、选芯片、下发、重试；不创建任务、不持有任务。
class TaskDispatcher : public QObject
{
    Q_OBJECT
public:
    TaskDispatcher(ITaskCommandPort *port, ITaskRegistry *registry,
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
    int pickBestIndex(qint64 nowMs) const;
    void pruneInvalid();
    void scheduleRetry(qint64 taskId);
    void handleSendFailure(qint64 taskId, int errorCode);
    static qint64 nowMs();

    ITaskCommandPort *m_port = nullptr;
    ITaskRegistry *m_registry = nullptr;
    QList<qint64> m_queue;          // 只存 taskId
    QSet<quint64> m_busyChips;
    QTimer *m_timer = nullptr;
    bool m_dispatching = false;
};

#endif // TASKDISPATCHER_H
