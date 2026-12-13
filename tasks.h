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

// 重点扫描任务：已知频点/SF/BW（扫描命中已确认），多步遍历确认缺失的 RX 参数。
// 对齐 New（APQLoraTask.h:261-264"通过扫描来获取除了带宽，频点，sf，以外的其它参数"）：
//   发 MONITOR_REQ（单点固定 freq/sf/bw），逐组合试收——收到的组合即为实际 CR 等参数。
// 精简遍历对齐 New CRRecvMission（nextCrScanMonConfig, APQLoraScheduler.cpp:3944-3971）：
//   4 个 CR 轮换，CRC 关闭、pktLen 255、syncWord 0x34 固定。
// 每组合一次 send → 等 chipTaskFinished / 单步超时 → finishTask 里 advance 续跑下一组合；
// 4 组合全部试完 advance 返回 false，任务正常收尾（确认结果由升级链 SignalTaskTracker 使用）。
class MonitorScanTask : public AbstractTask
{
public:
    // 精简 CR 快试常量（对齐 New nextCrScanMonConfig 的固定值）
    static constexpr int     kCrProbeCount  = 4;    // CR 1..4 逐个尝试
    static constexpr quint8  kProbePktLen   = 255;  // 最大长度收包
    static constexpr quint8  kProbeCrc      = 0;    // CRC 关闭（未知对端配置）
    static constexpr quint16 kProbeSyncWord = 0x34;  // New 同款同步头

    explicit MonitorScanTask(const RxLaunch &launch)
        : AbstractTask(TaskType::MonitorScan, launch.candidates), m_req(launch.req)
    {
        setTimeoutMs(10000);   // 单组合等待窗口：超时视为该 CR 无果，跳下一组合
    }

    QString name() const override { return taskTypeName(TaskType::MonitorScan); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        m_req.chip = m_target.chip;    // 下发通道与调度目标保持一致
        // freq/sf/bw 固定取命中/模板确认值（m_req 构造时已带）；以下为遍历组合：
        m_req.cr = static_cast<quint8>(m_crCursor + 1);  // CR 1..4 逐个尝试
        m_req.crc = kProbeCrc;
        m_req.pktLen = kProbePktLen;
        m_req.syncWord = kProbeSyncWord;
        m_req.execTimes = m_req.execTimes ? m_req.execTimes : 1;  // 每组合收 1 包即可判型
        return port && port->sendMonitor(m_target.deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_target.deviceId, m_target.chip);
    }

    // 多步推进：游标 +1；4 个 CR 全试完返回 false → 任务收尾。
    // 由 TaskManager 经 dynamic_cast<MonitorScanTask*> 能力查询调用（非基类虚方法）。
    bool advance()
    {
        if (m_crCursor + 1 >= kCrProbeCount) {
            return false;
        }
        ++m_crCursor;
        return true;
    }

    const RxTaskRequest &request() const { return m_req; }

private:
    RxTaskRequest m_req;   // freq/sf/bw 固定；cr/crc/pktLen/syncWord 每步按游标覆盖
    int m_crCursor = 0;    // 当前尝试的 CR 组合（0..kCrProbeCount-1）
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
