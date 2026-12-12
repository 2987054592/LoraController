#ifndef TASKS_H
#define TASKS_H

#include <utility>
#include "abstracttask.h"
#include "itaskcommandport.h"
#include "loracommonstruct.h"

// 目标由 Launch 自带（req + candidates 一一对应）；TaskManager 保证候选非空。
// 每个 ChipRef 自带 deviceId，任务对象不单独持有设备号。

// scan 任务：参数是 ScanRequest，内部映射到 CAD_REQ。
class ScanTask : public AbstractTask
{
public:
    explicit ScanTask(const ScanLaunch &launch)
        : AbstractTask(TaskType::Scan, launch.candidates), m_req(launch.req)
    {
        setTimeoutMs(600000);
    }

    QString name() const override { return taskTypeName(TaskType::Scan); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        m_req.chip = m_target.chip;   // 下发通道与调度目标保持一致
        return port && port->sendScan(m_target.deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_target.deviceId, m_target.chip);
    }

    const ScanRequest &request() const { return m_req; }

private:
    ScanRequest m_req;
};

// 控守任务：参数是单点 RX 配置。
class MonitorTask : public AbstractTask
{
public:
    explicit MonitorTask(const RxLaunch &launch)
        : AbstractTask(TaskType::Monitor, launch.candidates), m_req(launch.req)
    {
        setTimeoutMs(600000);
    }

    QString name() const override { return taskTypeName(TaskType::Monitor); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        m_req.chip = m_target.chip;
        return port && port->sendMonitor(m_target.deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_target.deviceId, m_target.chip);
    }

private:
    RxTaskRequest m_req;
};

// 坚守任务：单点 RX 配置；execTimes=0 表示无限。
class GuardTask : public AbstractTask
{
public:
    explicit GuardTask(const RxLaunch &launch)
        : AbstractTask(TaskType::Guard, launch.candidates), m_req(launch.req)
    {
        setTimeoutMs(0);
    }

    QString name() const override { return taskTypeName(TaskType::Guard); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        m_req.chip = m_target.chip;
        return port && port->sendGuard(m_target.deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_target.deviceId, m_target.chip);
    }

private:
    RxTaskRequest m_req;
};

// 发射任务：持续发送，直到 stop。
class TxTask : public AbstractTask
{
public:
    explicit TxTask(const TxLaunch &launch)
        : AbstractTask(TaskType::Tx, launch.candidates), m_req(launch.req)
    {
        setTimeoutMs(0);
    }

    QString name() const override { return taskTypeName(TaskType::Tx); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        m_req.chip = m_target.chip;
        return port && port->sendTx(m_target.deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stopTx(m_target.deviceId, m_target.chip);
    }

private:
    TxRequest m_req;
};

#endif // TASKS_H
