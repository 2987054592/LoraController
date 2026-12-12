#ifndef APPSERVICE_H
#define APPSERVICE_H

#include <QObject>
#include <QString>
#include <QList>
#include <functional>

#include "loracommonstruct.h"

class DeviceManager;
class TcpManager;
class TaskManager;

// UI 展示用的设备摘要：只读，不作为命令句柄。
struct DeviceSummary {
    DeviceId id = 0;
    bool online = false;
    quint8 mcuId = 0;
    QString fwVersion;
    quint8 chipCount = 0;
};

// UI 用例入口：只暴露“查设备 / 开任务 / 停任务”等用例。
class AppService : public QObject
{
    Q_OBJECT
public:
    explicit AppService(DeviceManager *devices, TcpManager *tcp,
                        TaskManager *tasks, QObject *parent = nullptr);

    bool isRunning() const;
    int  deviceCount() const;
    QList<DeviceSummary> devices() const;

    bool queryDeviceInfo(DeviceId id,
                         std::function<void(bool ok, int errorCode,
                                            const DeviceSummary &info)> cb);

    // 任务用例：创建任务并返回 taskId；0 表示失败。
    qint64 submitScan(DeviceId id, const ScanRequest &req);
    qint64 submitMonitor(DeviceId id, const RxTaskRequest &req);
    qint64 submitGuard(DeviceId id, const RxTaskRequest &req);
    qint64 submitTx(DeviceId id, const TxRequest &req);
    bool cancelTask(qint64 taskId);
    bool stopTask(qint64 taskId);
    void stopAllTasks();

    // 兼容旧入口：内部统一走 TaskManager。
    bool startScan(DeviceId id, const ScanRequest &req,
                   std::function<void(bool ok, int errorCode)> cb = nullptr);
    bool stopTask(DeviceId id, quint8 chip);

signals:
    void deviceAdded(DeviceId id);
    void deviceRemoved(DeviceId id);
    void deviceBound(DeviceId id);
    void deviceInfoChanged(DeviceId id);
    void hitReceived(const HitSummary &hit);
    void taskFinished(const TaskSummary &task);
    void taskAborted(DeviceId id, quint8 chip, int errorCode);
    void taskQueued(qint64 taskId, int taskType);
    void taskStarted(qint64 taskId, int taskType);
    void taskDone(qint64 taskId, DeviceId id, quint8 chip, quint32 hits);
    void taskFailed(qint64 taskId, DeviceId id, quint8 chip, int errorCode);
    void sessionChanged(qint64 sessionId, bool active);
    void listenError(const QString &errorString);

private:
    DeviceManager *m_devices = nullptr;   // 使用，不拥有
    TcpManager *m_tcp = nullptr;          // 使用，不拥有
    TaskManager *m_tasks = nullptr;       // 使用，不拥有
};

#endif // APPSERVICE_H
