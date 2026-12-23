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
// 遍历范围由 MonitorScanPlan 组合表给出（size×CR×IQ×CRC 笛卡尔积，syncHeads 唯一不变）。
// 每组合一次 MONITOR_REQ → 等下位机 lora_ap_stat_t 回报 → finishTask 里 advance 续跑下一组合；
// kStepTimeoutMs 仅为异常兜底（下位机该回报而未回报时防死等），正常推进由回报驱动。
class MonitorScanTask : public AbstractTask
{
public:
    static constexpr int kStepTimeoutMs = 10000;   // 异常兜底窗口，不计正常组合耗时

    // 兜底构造：无组合表时由 buildLaunchPlan 按条目 crMask 展开 CR 序列。
    // 开局 CAD-only 已改走双参构造（参数源 monitorScanLaunches 注入 pollParam 组合表）。
    explicit MonitorScanTask(const RxLaunch &launch)
        : MonitorScanTask(launch, buildLaunchPlan(launch)) {}

    // 升级路径：组合表由参数源 monitorScanPlan 按 hit 收缩展开后注入。
    explicit MonitorScanTask(const RxLaunch &launch, const MonitorScanPlan &plan)
        : AbstractTask(TaskType::MonitorScan, launch.candidates)
        , m_req(launch.req)
        , m_plan(plan)
    {
        if (m_plan.steps.isEmpty()) {
            m_plan.steps.append(MonitorScanStep{1, 0, 0, 255});  // 防脏数据兜底
        }
        m_req.cr     = m_plan.steps.first().cr;
        m_req.iq     = m_plan.steps.first().iq;
        m_req.crc    = m_plan.steps.first().crc;
        m_req.pktLen = m_plan.steps.first().pktLen;
        setTimeoutMs(kStepTimeoutMs);
    }

    QString name() const override { return taskTypeName(TaskType::MonitorScan); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        m_req.chip = m_target.chip;
        const MonitorScanStep &st = m_plan.steps.at(m_cursor);
        m_req.cr       = st.cr;
        m_req.iq       = st.iq;
        m_req.crc      = st.crc;
        m_req.pktLen   = st.pktLen;
        m_req.syncWord = m_plan.syncWord;
        m_req.header   = m_plan.header;
        m_req.execTimes = m_plan.execTimes;
        return port && port->sendMonitor(m_target.deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_target.deviceId, m_target.chip);
    }

    // 多步推进：游标 +1；组合表试完返回 false → 任务收尾。
    // 由 TaskManager 经 dynamic_cast<MonitorScanTask*> 能力查询调用（非基类虚方法）。
    bool advance()
    {
        if (m_cursor + 1 >= m_plan.steps.size()) {
            return false;
        }
        ++m_cursor;
        return true;
    }

    int stepCount() const { return m_plan.steps.size(); }
    int stepIndex() const { return m_cursor; }
    bool isCrProbe() const { return m_plan.isCrProbe; }

    const RxTaskRequest &request() const { return m_req; }

private:
    // 兜底组合表：crMask → 待试 CR 序列（空时兜底 4 个防脏数据）；
    // iq/crc/pktLen/header/syncWord/execTimes 均为条目单值，不遍历。
    static MonitorScanPlan buildLaunchPlan(const RxLaunch &launch)
    {
        MonitorScanPlan plan;
        const RxTaskRequest &r = launch.req;
        plan.syncWord  = r.syncWord;
        plan.header    = r.header;
        plan.execTimes = r.execTimes ? r.execTimes : 1;

        QList<quint8> crList;
        for (int i = 0; i < 4; ++i) {
            if (r.crMask & (1u << i)) {
                crList.append(static_cast<quint8>(i + 1));
            }
        }
        if (crList.isEmpty()) {
            crList = QList<quint8>{1, 2, 3, 4};
        }
        for (quint8 cr : crList) {
            plan.steps.append(MonitorScanStep{cr, r.iq, r.crc, r.pktLen});
        }
        return plan;
    }

    RxTaskRequest m_req;        // freq/sf/bw/ldro/syncWord 固定取 base+applyHit；组合字段每步覆盖
    MonitorScanPlan m_plan;     // 组合表（构造时注入）
    int m_cursor = 0;           // 当前步索引（0..m_plan.steps.size()-1）
};

// 控守任务：单点 RX 配置；execTimes=0 表示无限常驻。
// plan.steps（crMask 全部位 × iq/crc × size 展开）→ 任务内逐组合遍历确认（与重点扫描同构）：
// 每组合一次 GUARD_REQ → 等下位机 chipTaskFinished 回报 → finishTask 里 advance 续跑下一组合；
// kStepTimeoutMs 仅为异常兜底（下位机该回报而未回报时防死等），正常推进由回报驱动。
class GuardTask : public AbstractTask
{
public:
    static constexpr int kStepTimeoutMs = 10000;   // 异常兜底窗口

    // 兜底构造：升级链 dispatchGuard 单条 launch（无 plan）时由 buildLaunchPlan 展开 CR 序列。
    explicit GuardTask(const RxLaunch &launch)
        : GuardTask(launch, buildLaunchPlan(launch)) {}

    // 开局构造：组合表由参数源 guardLaunches 按测点归并后注入。
    explicit GuardTask(const RxLaunch &launch, const MonitorScanPlan &plan)
        : AbstractTask(TaskType::Guard, launch.candidates)
        , m_req(launch.req)
        , m_plan(plan)
    {
        if (m_plan.steps.isEmpty()) {
            m_plan.steps.append(MonitorScanStep{1, m_req.iq, m_req.crc,
                                                m_req.pktLen ? m_req.pktLen
                                                             : quint8(255)});
        }
        m_req.cr       = m_plan.steps.first().cr;
        m_req.iq       = m_plan.steps.first().iq;
        m_req.crc      = m_plan.steps.first().crc;
        m_req.pktLen   = m_plan.steps.first().pktLen;
        // 多步 = 遍历：挂遍历窗口（每步该回报而未回报时超时推进）；
        // 单位且 execTimes=0 = 常驻守无限，不设超时；有限轮（>0）也挂窗口兜底
        const bool stepwise = m_plan.steps.size() > 1;
        setTimeoutMs(stepwise ? kStepTimeoutMs
                              : (m_plan.execTimes <= 0 ? 0 : kStepTimeoutMs));
    }

    QString name() const override { return taskTypeName(TaskType::Guard); }

    bool send(ITaskCommandPort *port,
              std::function<void(bool, int)> cb) override
    {
        m_req.chip = m_target.chip;
        const MonitorScanStep &st = m_plan.steps.at(m_cursor);
        m_req.cr       = st.cr;
        m_req.iq       = st.iq;
        m_req.crc      = st.crc;
        m_req.pktLen   = st.pktLen;
        m_req.syncWord = m_plan.syncWord;
        m_req.header   = m_plan.header;
        m_req.execTimes = m_plan.execTimes;
        return port && port->sendGuard(m_target.deviceId, m_req, std::move(cb));
    }

    bool stop(ITaskCommandPort *port) const override
    {
        return port && port->stop(m_target.deviceId, m_target.chip);
    }

    // 多步推进：游标 +1；组合试完返回 false → 任务收尾。
    // 由 TaskManager 经 dynamic_cast<GuardTask*> 能力查询调用（非基类虚方法）。
    bool advance()
    {
        if (m_cursor + 1 >= m_plan.steps.size()) {
            return false;
        }
        ++m_cursor;
        return true;
    }

    int stepCount() const { return m_plan.steps.size(); }
    int stepIndex() const { return m_cursor; }

    const RxTaskRequest &request() const { return m_req; }

private:
    // 兜底组合表：crMask → 待试 CR 序列（空时兜底 4 个防脏数据）；
    // iq/crc/pktLen/header/syncWord 取条目单值，execTimes=0（无限）原样保留。
    static MonitorScanPlan buildLaunchPlan(const RxLaunch &launch)
    {
        MonitorScanPlan plan;
        const RxTaskRequest &r = launch.req;
        plan.syncWord  = r.syncWord;
        plan.header    = r.header;
        plan.execTimes = r.execTimes;           // 控守 0=无限 保持原义

        QList<quint8> crList;
        for (int i = 0; i < 4; ++i) {
            if (r.crMask & (1u << i)) {
                crList.append(static_cast<quint8>(i + 1));
            }
        }
        if (crList.isEmpty()) {
            crList = QList<quint8>{1, 2, 3, 4};
        }
        const quint8 len = r.pktLen ? r.pktLen : 255;
        for (quint8 cr : crList) {
            plan.steps.append(MonitorScanStep{cr, r.iq, r.crc, len});
        }
        return plan;
    }

    RxTaskRequest m_req;        // freq/sf/bw/ldro/syncWord 固定取条目+applyHit；组合字段每步覆盖
    MonitorScanPlan m_plan;     // 组合表（构造时注入）
    int m_cursor = 0;           // 当前步索引（0..m_plan.steps.size()-1）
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