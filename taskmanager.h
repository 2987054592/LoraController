#ifndef TASKMANAGER_H
#define TASKMANAGER_H

#include <QObject>
#include <QHash>
#include <QTimer>
#include <memory>
#include <unordered_map>

#include "abstracttask.h"
#include "itaskregistry.h"
#include "taskdispatcher.h"
#include "loracommonstruct.h"

// 会话：当前只支持一个模板会话（A 方案）。
struct TaskSession {
    qint64 id = 0;
    qint64 startedMs = 0;
    qint64 endedMs = 0;
    bool active = false;
    int taskCount = 0;
};

// 任务管理器：任务唯一所有者，负责创建、调度、运行表、超时与收尾。
// 回调只传 taskId；任务移除后查不到，迟到回调自动失效。
class TaskManager : public QObject, public ITaskRegistry
{
    Q_OBJECT
public:
    explicit TaskManager(ITaskCommandPort *port, QObject *parent = nullptr);

    qint64 submitScan(DeviceId deviceId, const ScanRequest &req);
    qint64 submitMonitor(DeviceId deviceId, const RxTaskRequest &req);
    qint64 submitGuard(DeviceId deviceId, const RxTaskRequest &req);
    qint64 submitTx(DeviceId deviceId, const TxRequest &req);

    bool stopTask(qint64 taskId);
    bool cancelTask(qint64 taskId);
    void stopAll();

    int queuedCount() const;
    int runningCount() const;
    bool sessionActive() const { return m_session.active; }
    qint64 sessionId() const { return m_session.id; }
    qint64 runningTaskId(DeviceId deviceId, quint8 chip) const;

    // ITaskRegistry
    AbstractTask *taskById(qint64 taskId) const override;

    // 由 AppService 从 DeviceManager 信号转发进来
    void onChipTaskFinished(DeviceId deviceId, quint8 chip, const lora_ap_stat_t &stat);
    void onChipTaskAborted(DeviceId deviceId, quint8 chip, int errorCode);
    void onDeviceRemoved(DeviceId deviceId);

signals:
    void taskQueued(qint64 taskId, int taskType);
    void taskStarted(qint64 taskId, int taskType);
    void taskDone(qint64 taskId, DeviceId deviceId, quint8 chip, quint32 hits);
    void taskFailed(qint64 taskId, DeviceId deviceId, quint8 chip, int errorCode);
    void sessionChanged(qint64 sessionId, bool active);

private:
    qint64 addTask(std::unique_ptr<AbstractTask> task);
    void beginSessionIfNeeded();
    void endSessionIfIdle();
    void finishTask(qint64 taskId, TaskState state, int errorCode, quint32 hits);
    qint64 takeRunning(DeviceId deviceId, quint8 chip);
    void checkTimeouts();
    static qint64 nowMs();

    ITaskCommandPort *m_port = nullptr;
    TaskDispatcher *m_dispatcher = nullptr;
    TaskSession m_session;
    std::unordered_map<qint64, std::unique_ptr<AbstractTask>> m_tasks;
    QHash<quint64, qint64> m_running;   // chipKey -> taskId
    QTimer *m_timeoutTimer = nullptr;
    qint64 m_nextTaskId = 1;
    qint64 m_nextSessionId = 0;
};

#endif // TASKMANAGER_H
