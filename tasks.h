#ifndef TASKS_H
#define TASKS_H

#include <utility>
#include "abstracttask.h"
#include "itaskcommandport.h"

// scan 任务：参数是 ScanRequest，内部映射到 CAD_REQ。
class ScanTask : public AbstractTask
{
public:
    ScanTask(quint8 deviceId, const ScanRequest &req)
        : AbstractTask(TaskType::Scan, deviceId, req.chip), m_req(req)
    {
        setTimeoutMs(600000);
    }

    QString name() const override { return taskTypeName(TaskType::Scan); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        return port && port->sendScan(m_deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_deviceId, m_chip);
    }

    const ScanRequest &request() const { return m_req; }

private:
    ScanRequest m_req;
};

// 控守任务：参数是单点 RX 配置。
class MonitorTask : public AbstractTask
{
public:
    MonitorTask(quint8 deviceId, const RxTaskRequest &req)
        : AbstractTask(TaskType::Monitor, deviceId, req.chip), m_req(req)
    {
        setTimeoutMs(600000);
    }

    QString name() const override { return taskTypeName(TaskType::Monitor); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        return port && port->sendMonitor(m_deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_deviceId, m_chip);
    }

private:
    RxTaskRequest m_req;
};

// 坚守任务：单点 RX 配置；execTimes=0 表示无限。
class GuardTask : public AbstractTask
{
public:
    GuardTask(quint8 deviceId, const RxTaskRequest &req)
        : AbstractTask(TaskType::Guard, deviceId, req.chip), m_req(req)
    {
        setTimeoutMs(0);
    }

    QString name() const override { return taskTypeName(TaskType::Guard); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        return port && port->sendGuard(m_deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_deviceId, m_chip);
    }

private:
    RxTaskRequest m_req;
};

// 发射任务：持续发送，直到 stop。
class TxTask : public AbstractTask
{
public:
    TxTask(quint8 deviceId, const TxRequest &req)
        : AbstractTask(TaskType::Tx, deviceId, req.chip), m_req(req)
    {
        setTimeoutMs(0);
    }

    QString name() const override { return taskTypeName(TaskType::Tx); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        return port && port->sendTx(m_deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stopTx(m_deviceId, m_chip);
    }

private:
    TxRequest m_req;
};

#endif // TASKS_H
