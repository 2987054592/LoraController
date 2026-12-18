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
// 遍历范围由参数源给出的 crMask 决定（bit0=CR1 … bit3=CR4，模板表 cr 列）；
// 其余参数（crc/pktLen/syncWord/iq/header）一律用任务请求里的值（由模板/升级组装），不再硬编码。
// 每组合一次 send → 等 chipTaskFinished / 单步超时 → finishTask 里 advance 续跑下一组合；
// 全部组合试完 advance 返回 false，任务正常收尾（确认结果由升级链 SignalTaskTracker 使用）。
class MonitorScanTask : public AbstractTask
{
public:
    static constexpr int kStepTimeoutMs = 10000;   // 单组合等待窗口

    explicit MonitorScanTask(const RxLaunch &launch)
        : AbstractTask(TaskType::MonitorScan, launch.candidates), m_req(launch.req)
    {
        m_crList = buildCrList(m_req.crMask);   // 位图 → 待试 CR 序列
        m_req.cr = m_crList.first();
        setTimeoutMs(kStepTimeoutMs);           // 超时视为该 CR 无果，跳下一组合
    }

    QString name() const override { return taskTypeName(TaskType::MonitorScan); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        m_req.chip = m_target.chip;             // 下发通道与调度目标保持一致
        m_req.cr = m_crList.at(m_cursor);       // 当前步只试这一 CR
        m_req.execTimes = m_req.execTimes ? m_req.execTimes : 1;  // 每组合收 1 包即可判型
        return port && port->sendMonitor(m_target.deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_target.deviceId, m_target.chip);
    }

    // 多步推进：游标 +1；crMask 里的组合全试完返回 false → 任务收尾。
    // 由 TaskManager 经 dynamic_cast<MonitorScanTask*> 能力查询调用（非基类虚方法）。
    bool advance()
    {
        if (m_cursor + 1 >= m_crList.size()) {
            return false;
        }
        ++m_cursor;
        return true;
    }

    int stepCount() const { return m_crList.size(); }
    int stepIndex() const { return m_cursor; }

    const RxTaskRequest &request() const { return m_req; }

private:
    // CR 位图 → 待试 CR 列表；位图为空时兜底试 4 个（防脏数据）
    static QList<quint8> buildCrList(quint8 mask)
    {
        QList<quint8> list;
        for (int i = 0; i < 4; ++i) {
            if (mask & (1u << i)) {
                list.append(static_cast<quint8>(i + 1));
            }
        }
        if (list.isEmpty()) {
            list = QList<quint8>{1, 2, 3, 4};
        }
        return list;
    }

    RxTaskRequest m_req;        // freq/sf/bw/crc/pktLen/syncWord 固定取条目值
    QList<quint8> m_crList;     // 待试 CR 序列（由 crMask 展开）
    int m_cursor = 0;           // 当前步索引（0..m_crList.size()-1）
};

// 重点监测任务：参数是单点 RX 配置。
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

// 控守任务：单点 RX 配置；execTimes=0 表示无限。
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