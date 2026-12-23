#ifndef DBPARAMSOURCE_H
#define DBPARAMSOURCE_H

#include <QList>
#include <QMap>
#include <QSet>

#include "itaskparamsource.h"
#include "scancoverage.h"
#include "templateservice.h"

// 参数源的唯一实现：全部参数从 db（配置库 loraSystem.db）读。
// 数据流为"UI 录入 → DB → 启动/升级时从 DB 读"，不存在 UI 侧参数。
// 短生命期/无状态：所有方法带 templateId；由 DataService / SignalTaskTracker 持有。
//
// 芯片来源：
//   - 扫描条目表自带 (device_id, chip)，故 scanLaunches 直接回填 candidates；
//   - 重点扫描/控守条目不带芯片，candidates 由调用方（AppService）回填。
class DbParamSource : public ITaskParamSource
{
public:
    explicit DbParamSource(TemplateService *ts) : m_ts(ts) {}

    // ---- 开局 ----
    TaskTemplate loadTemplate(qint64 templateId) override
    {
        TaskTemplate t;
        TemplateInfo info;
        t.id = -1;
        if (m_ts && m_ts->loadIdentity(templateId, info)) {
            t = TemplateService::toTaskTemplate(info);
        }
        return t;
    }

    // 场景 1：is_enable=1 的扫描条目 → 每条目（一行=一颗芯片）一个 ScanLaunch。
    // 一条 CAD_REQ 可带多个 BW 组：把该行里所有开启的 BW 组都装进去（4 组同时扫）。
    // 每组带自己的步进（固件按组取）；遍历轮数取自 template_scan_profile。
    // 固件 lora_bw_t 没有 62.5K，故 62.5K 组跳过（仅存库）。
    // P2.14 少扫：每个勾选点 → 查静态组表 → 组头(root)（受 isCoverageAssoc 开关控制，
    // 关闭时 root=自身，勾什么扫什么）；同组多点映射到同一 root 天然去重；
    // root 落在未启用 BW 组时补开该组（步进取该组步进列/默认 100k）。
    QList<ScanLaunch> scanLaunches(qint64 templateId) override
    {
        QList<ScanLaunch> out;
        if (!m_ts)
            return out;
        const TemplateScanProfile prof = m_ts->loadScanProfile(templateId);
        for (const TemplateScanChannel &it : m_ts->loadScanChannels(templateId, false)) {
            ScanLaunch launch;
            launch.req.freqStartHz = it.freqStartHz;
            launch.req.freqStopHz  = it.freqStopHz;
            launch.minCadScanChannels = prof.minCadScanChannels > 0 ? prof.minCadScanChannels : 1;
            launch.req.execTimes   = prof.execTimes > 0 ? prof.execTimes : 1;
            launch.req.freqStepHz  = 100000;
            bool stepTaken = false;

            // 源位图（组表坐标：0=62.5K 1=125K 2=250K 3=500K；只填启用组）
            quint8 srcMask[SCAN_COVERAGE_BW_COUNT] = {0, 0, 0, 0};
            if (it.ch625kEnable)  srcMask[SCAN_BW_IDX_62_5] = quint8(it.ch625kSfBit);  // 仅存库，固件无枚举
            if (it.ch125kEnable)  srcMask[SCAN_BW_IDX_125]  = quint8(it.ch125kSfBit);
            if (it.ch250kEnable)  srcMask[SCAN_BW_IDX_250]  = quint8(it.ch250kSfBit);
            if (it.ch500kEnable)  srcMask[SCAN_BW_IDX_500]  = quint8(it.ch500kSfBit);

            // 勾选点逐点归组：开启关联 → 组头；关闭关联 → 自身（勾什么扫什么）
            quint8 sendMask[SCAN_COVERAGE_BW_COUNT] = {0, 0, 0, 0};
            for (int i = SCAN_BW_IDX_125; i <= SCAN_BW_IDX_500; ++i) {
                for (quint8 sf = SCAN_COVERAGE_SF_MIN; sf <= SCAN_COVERAGE_SF_MAX; ++sf) {
                    if (!(srcMask[i] & ScanSfCoverageRule::sfMask(sf)))
                        continue;
                    const ScanSfPoint r = prof.isCoverageAssoc
                        ? ScanSfCoverageRule::rootOf(i, sf)   // 开启关联：归到组头
                        : ScanSfPoint{i, sf};                 // 关闭关联：自身
                    sendMask[r.bwIdx] |= ScanSfCoverageRule::sfMask(r.sf);
                }
            }

            // 按非零组重建下发（root 组未启用也在 sendMask 里，等价补开）
            for (int idx = SCAN_BW_IDX_125; idx <= SCAN_BW_IDX_500; ++idx) {
                if (sendMask[idx] == 0)
                    continue;
                ScanBwGroup g;
                g.bw = ScanSfCoverageRule::bwByteOf(idx);
                g.stepHz = stepOrDefault(idx == SCAN_BW_IDX_125 ? it.ch125kStep
                                         : idx == SCAN_BW_IDX_250 ? it.ch250kStep
                                         : it.ch500kStep);
                g.sf = sfBitToList(sendMask[idx]);
                if (g.sf.isEmpty())
                    continue;
                launch.req.groups.append(g);
                if (!stepTaken) { launch.req.freqStepHz = g.stepHz; stepTaken = true; }
            }

            if (launch.req.groups.isEmpty())
                continue;                       // 该芯片没有任何可用 BW 组，跳过

            launch.candidates.append(ChipRef{it.deviceId, it.chip});
            out.append(launch);
        }
        return out;
    }

    // 场景 2：重点检测模板全部启用条目 → MonitorScanTask（一测点一任务，任务内 plan 遍历）。
    // 按 historyType 分流（对齐 New startPrimaryTemplate 的 historyType==0 判据）：
    //   historyType==0（扫描导入，RX 未确认）→ CAD-only 未知参数，按模板 pollParam 四维矩阵全遍历
    //     （kind=2 展开规则，与升级链（扫描命中→重点扫描）遍历规则一致，复用 monitorScanPlan()；
    //      忽略条目自带 cr/iq/crc/size）；
    //   historyType!=0（-1 手工添加 / 1 重点导入 / 2 控守导入 / 3 扫描命中导入，参数由条目自带）
    //     → 同测点条目归并成一张 plan：steps = 各条目 cr 位图全部位 × size 区间逐长度展开（去重），
    //       iq/crc/header/ldro 取条目，一个任务按 steps 遍历完成
    //       ——替代原 C 差分展开（itemToLaunches 按长度拆成 N 个 MonitorTask）。
    QList<MonitorScanLaunch> monitorScanLaunches(qint64 templateId) override
    {
        QList<MonitorScanLaunch> out;
        if (!m_ts)
            return out;
        const quint16 sw = templateSyncWord(templateId);
        const QList<TemplateMonitorItem> items = m_ts->loadMonitorItems(templateId, false);

        // ---- 扫描导入（historyType==0）：CAD-only 全遍历（pollParam kind=2）----
        QSet<QString> probedKeys;   // 已派过 CR 探测的测点（freqHz|sf|bw），差异 #B 首探记忆化
        for (const TemplateMonitorItem &it : items) {
            if (it.historyType != 0)
                continue;   // 参数已知条目走下方归并分支（固定参数监测）
            // CAD-only（historyType==0 扫描导入，RX 未确认）：未知参数（CR/数据长度/IQ翻转/CRC开关）
            // 按模板 pollParam 四维矩阵全遍历——复用 monitorScanPlan(kind=2) 展开规则，
            // 与升级链（扫描命中→重点扫描）遍历规则完全一致。
            HitSummary hit;                 // kind=2：CAD 检出但 RX 超时 → 位图全展开
            hit.kind   = 2;
            hit.freqHz = it.freqHz;
            hit.sf     = it.sf;
            hit.bw     = it.bw;

            // 首探记忆化（对齐 New monitorScanCnt==0，差异 #B）：同 (freqHz,sf,bw)
            // 只在第一次进入时先派一次 CR 探测（复用 crProbePlan，isCrProbe=true），
            // 探测结果不收缩正式遍历矩阵，仅增诊断记录；后续同测点条目不再重复探测。
            const QString probeKey = QStringLiteral("%1|%2|%3")
                .arg(it.freqHz).arg(it.sf).arg(it.bw);
            if (!probedKeys.contains(probeKey)) {
                probedKeys.insert(probeKey);
                MonitorScanLaunch probe;
                probe.launch = itemToLaunch(it, sw);          // 身份参数 freq/sf/bw/ldro 取条目
                probe.plan   = crProbePlan(templateId, hit);  // CR1..CR4 各试一次（isCrProbe=true）
                out.append(probe);
            }

            MonitorScanLaunch item;
            item.launch = itemToLaunch(it, sw);          // 身份参数 freq/sf/bw/ldro 取条目
            item.plan   = monitorScanPlan(templateId, hit);  // 组合表：CR×IQ×CRC×size 笛卡尔积
            out.append(item);
        }

        // ---- 参数已知（historyType!=0）：同测点条目归并成一张 plan，一个 MonitorScanTask 遍历 ----
        QMap<QString, MonitorScanLaunch> merged;   // 测点键 → launch + 累积 plan（组有序）
        for (const TemplateMonitorItem &it : items) {
            if (it.historyType == 0)
                continue;
            const QList<quint8> crList =
                maskToValues(it.crMask, QList<quint8>{1, 2, 3, 4});
            if (crList.isEmpty())
                continue;                       // 脏数据（无 CR 位）：丢弃
            // 测点键：同频点/SF/BW/ldro/头 → 同一任务（同步字恒为模板级）
            const QString key = QStringLiteral("%1|%2|%3|%4|%5")
                .arg(it.freqHz).arg(it.sf).arg(it.bw).arg(it.ldro).arg(it.header ? 1 : 0);
            if (!merged.contains(key)) {
                merged.insert(key, MonitorScanLaunch{});
            }
            MonitorScanLaunch &m = merged[key];
            if (m.plan.steps.isEmpty()) {           // 首建：身份参数 + plan 基底
                m.launch         = itemToLaunch(it, sw);
                m.plan.syncWord  = sw;
                m.plan.header    = it.header ? 1 : 0;  // 与固件口径一致（0=显式 1=隐式）
                m.plan.execTimes = 3;                   // 对齐 New exec_cnt_max=3（每组合收包数）
            }
            const quint8 iq  = it.iqReverse ? 1 : 0;
            const quint8 crc = it.crcEnable ? 1 : 0;
            for (quint8 cr : crList)
                for (quint8 size : sizeRangeToList(it.size, it.sizeMax)) {
                    const MonitorScanStep st{cr, iq, crc, size};
                    bool dup = false;
                    for (const MonitorScanStep &x : m.plan.steps) {
                        if (x.cr == st.cr && x.iq == st.iq
                         && x.crc == st.crc && x.pktLen == st.pktLen) {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup)
                        m.plan.steps.append(st);
                }
        }
        for (const MonitorScanLaunch &m : merged)
            out.append(m);

        return out;
    }

    // 场景 3：is_enable=1 控守条目 → GuardTask。
    // 同测点条目归并成单 plan（键 freqHz|sf|bw|ldro|header，同步字恒为模板级），
    // steps = crMask 全部位 ×（iq/crc 取条目）× size（单值，0 按 255 最大包长）逐组展开；
    // 一测点一 GuardTask 任务内遍历。收包轮数取自 template_guard_profile（0=无限常驻）。
    QList<GuardLaunch> guardLaunches(qint64 templateId) override
    {
        QList<GuardLaunch> out;
        if (!m_ts)
            return out;

        const TemplateGuardProfile prof = m_ts->loadGuardProfile(templateId);
        const quint16 sw = templateSyncWord(templateId);

        QMap<QString, GuardLaunch> merged;              // 测点键 → launch + 累积 steps
        for (const TemplateGuardItem &it : m_ts->loadGuardItems(templateId, false)) {
            const QList<quint8> crList =
                maskToValues(it.crMask, QList<quint8>{1, 2, 3, 4});
            if (crList.isEmpty())
                continue;                               // 脏数据（无 CR 位）：丢弃

            // 测点键：同频点/SF/BW/ldro/头 → 同一任务（同步字恒为模板级）
            const QString key = QStringLiteral("%1|%2|%3|%4|%5")
                .arg(it.freqHz).arg(it.sf).arg(it.bw)
                .arg(it.ldro).arg(it.header ? 1 : 0);
            if (!merged.contains(key)) {
                merged.insert(key, GuardLaunch{});
            }
            GuardLaunch &m = merged[key];
            if (m.plan.steps.isEmpty()) {               // 首建：身份参数 + plan 基底
                m.launch.req    = itemToRequest(it, prof.execTimes, sw);
                m.plan.syncWord  = sw;
                m.plan.header    = it.header ? 1 : 0;   // 与固件口径一致（0=显式 1=隐式）
                m.plan.execTimes = prof.execTimes;      // 0=无限（常驻守）
            }
            const quint8 iq   = it.iqReverse ? 1 : 0;
            const quint8 crc  = it.crcEnable ? 1 : 0;
            const quint8 size = it.size > 0 ? quint8(qMin<int>(it.size, 255)) : quint8(255);
            for (quint8 cr : crList) {
                const MonitorScanStep st{cr, iq, crc, size};
                bool dup = false;                       // 四元组去重（多条目标参数重叠时合并）
                for (const MonitorScanStep &x : m.plan.steps) {
                    if (x.cr == st.cr && x.iq == st.iq
                     && x.crc == st.crc && x.pktLen == st.pktLen) {
                        dup = true;
                        break;
                    }
                }
                if (!dup)
                    m.plan.steps.append(st);
            }
        }
        for (const GuardLaunch &m : merged)
            out.append(m);
        return out;
    }

    QList<TxLaunch> txLaunches(qint64 templateId) override { Q_UNUSED(templateId); return {}; }

    // ---- 升级基底 ----
    // 升级不查条目表：命中帧已带 freq/sf/bw/cr/ldro/crc/header/iq 与 data_len，
    // 基底只负责补"命中帧没有"的模板级字段（sync_word）与安全默认值，
    // 其余由调用方 applyHit 用命中值覆盖。
    // 场景 4：扫描命中 → 重点扫描（疑似信号需要遍历确认）
    RxTaskRequest monitorScanBase(qint64 templateId) override
    {
        RxTaskRequest req;                       // 默认 crMask=0x0F 遍历
        req.pktLen = 255;                        // 命中未解析出长度时按最大包长收
        req.crc = 0;                             // 确认阶段关 CRC：兼容对端开/关两种帧
        req.execTimes = 1;                       // 确认任务跑一轮
        req.syncWord = templateSyncWord(templateId);
        return req;
    }

    // 场景 4'：pollParam 全量展开 → 组合表（MonitorScanTask 用它逐组合下发）。
    // 矩阵只由模板 pollParam 决定：size（最内）× CR × IQ × CRC 笛卡尔积，恒隐性头，
    // execTimes=5（对齐 New nextMonitorScanPollConfig）。
    // 不锁 CR（2026-12-21 修订）：命中/探测参数不收缩本矩阵——参数确认后的精确遍历
    // 由控守链（guardBase+applyHit）承接。hit 仅保留为接口兼容，不再参与展开。
    MonitorScanPlan monitorScanPlan(qint64 templateId, const HitSummary &hit) override
    {
        Q_UNUSED(hit);                    // 接口兼容保留；全量展开策略下参数不参与计算
        MonitorScanPlan plan;
        const TemplateMonitorScanParam p =
            m_ts ? m_ts->loadMonitorScanParam(templateId) : TemplateMonitorScanParam{};

        plan.syncWord  = syncWordFromHeads(p.syncHeads, templateSyncWord(templateId));
        plan.execTimes = 5;                                // exec_cnt_max
        plan.header    = 1;                                // 恒隐性头（optionalHead=true，对齐 New）

        const QList<quint8> sizeList = sizeRangeToList(p.startSize, p.stopSize);
        const QList<quint8> crList   = maskToValues(p.crMask, QList<quint8>{1, 2, 3, 4});
        const QList<quint8> iqList   = maskToValues(p.iqReverseMask, QList<quint8>{0, 1});
        const QList<quint8> crcList  = maskToValues(p.crcEnableMask, QList<quint8>{0, 1});

        for (quint8 crc : crcList)
            for (quint8 iq : iqList)
                for (quint8 cr : crList)
                    for (quint8 size : sizeList)
                        plan.steps.append(MonitorScanStep{cr, iq, crc, size});

        if (plan.steps.isEmpty()) {
            plan.steps.append(MonitorScanStep{1, 0, 0, 255});         // 防脏数据兜底
        }
        return plan;
    }

    // 场景 4''：CR 探测子任务——正式组合遍历前先 CR1..CR4 各试一次。
    // 探测结果不参与升级计数/参数确认（HitSummary.isCrProbe 标记者 tracker 不消费、
    // SessionRecordBridge 降格 kind=2 落库），也不收缩正式遍历矩阵——
    // 不锁 CR（2026-12-21 修订，对齐 New nextMonitorScanPollConfig 只读 pollParam.crMask）。
    // 安全默认：隐式头、iq/crc 关闭、pktLen=255 最大包长、每 CR execTimes=1。
    MonitorScanPlan crProbePlan(qint64 templateId, const HitSummary &scanHit) override
    {
        Q_UNUSED(scanHit);
        MonitorScanPlan plan;
        const TemplateMonitorScanParam p =
            m_ts ? m_ts->loadMonitorScanParam(templateId) : TemplateMonitorScanParam{};

        plan.syncWord  = syncWordFromHeads(p.syncHeads, templateSyncWord(templateId));
        plan.header    = 1;                 // 默认隐式头（optionalHead=true），与正式遍历一致
        plan.execTimes = 1;                 // 每个 CR 只试一次
        plan.isCrProbe = true;

        for (quint8 cr = 1; cr <= 4; ++cr) {
            plan.steps.append(MonitorScanStep{cr, 0, 0, 255});
        }
        return plan;
    }

    // 场景 5：命中确认 → 控守（固定参数，默认无限轮次）
    RxTaskRequest guardBase(qint64 templateId) override
    {
        RxTaskRequest req;
        req.pktLen = 255;
        req.execTimes = 0;                       // 0=无限轮次，直到用户停止
        req.syncWord = templateSyncWord(templateId);
        return req;
    }

    // ---- 策略查询（升级链 SignalTaskTracker 用；UI 也可直接取）----
    TemplateScanProfile scanProfile(qint64 templateId)
    {
        return m_ts ? m_ts->loadScanProfile(templateId) : TemplateScanProfile{};
    }
    TemplateMonitorProfile monitorProfile(qint64 templateId)
    {
        return m_ts ? m_ts->loadMonitorProfile(templateId) : TemplateMonitorProfile{};
    }
    TemplateGuardProfile guardProfile(qint64 templateId)
    {
        return m_ts ? m_ts->loadGuardProfile(templateId) : TemplateGuardProfile{};
    }

private:
    // 位图 → 值列表（位 i 置位 → values[i]）
    static QList<quint8> maskToValues(quint8 mask, const QList<quint8> &values)
    {
        QList<quint8> out;
        for (int i = 0; i < values.size(); ++i) {
            if (mask & (1u << i)) {
                out.append(values.at(i));
            }
        }
        return out;
    }
    // size 区间 → 列表（stop <= start 视为单值）；quint16 截断到 quint8 上限
    static QList<quint8> sizeRangeToList(quint16 start, quint16 stop)
    {
        QList<quint8> out;
        const int s = qMin<int>(start, 255);
        const int e = qMin<int>(stop > start ? stop : start, 255);
        for (int v = s; v <= e; ++v) {
            out.append(static_cast<quint8>(v));
        }
        return out;
    }
    // syncHeads "0x34"/"0x3444"/"3444" → 16 位；解析失败回退模板同步字
    static quint16 syncWordFromHeads(const QString &heads, quint16 fallback)
    {
        QString s = heads.trimmed();
        bool ok = false;
        const quint16 v = static_cast<quint16>(s.toUInt(&ok, 16));
        return (ok && v != 0) ? v : fallback;
    }

    // 步进为 0 时兜底，避免固件按 0 步进死循环
    static quint32 stepOrDefault(quint32 step) { return step == 0 ? 100000u : step; }

    // SF 位图 → SF 列表（位图定义：bit0=SF6 … bit6=SF12）
    static QVector<quint8> sfBitToList(quint16 sfBit)
    {
        QVector<quint8> out;
        for (int n = 0; n < 7; ++n) {
            if (sfBit & (1u << n))
                out.append(quint8(n + 6));
        }
        return out;
    }

    // CR 位图 → 单值 CR（取最低位的 CR 序号 1..4）
    static quint8 firstCr(quint8 crMask)
    {
        for (int i = 0; i < 4; ++i) {
            if (crMask & (1u << i))
                return quint8(i + 1);
        }
        return 1;
    }

    static RxTaskRequest itemToRequest(const TemplateMonitorItem &it, quint16 syncWord)
    {
        RxTaskRequest req;
        req.freqHz    = it.freqHz;
        req.sf        = it.sf;
        req.bw        = it.bw;
        req.cr        = firstCr(it.crMask);
        req.crMask    = it.crMask;             // 任务层按位图逐 CR 遍历（位图单位时为固定参数）
        req.ldro      = it.ldro;
        req.crc       = it.crcEnable ? 1 : 0;
        req.pktLen    = quint8(it.size);
        req.syncWord  = syncWord;              // 同步字为模板级（条目表不再存）
        req.header    = it.header ? 1 : 0;    // 0=显式 1=隐式（与固件一致）
        req.iq        = it.iqReverse ? 1 : 0;
        req.execTimes = 1;
        return req;
    }

    static RxTaskRequest itemToRequest(const TemplateGuardItem &it, quint16 execTimes,
                                       quint16 syncWord)
    {
        RxTaskRequest req;
        req.freqHz    = it.freqHz;
        req.sf        = it.sf;
        req.bw        = it.bw;
        req.cr        = firstCr(it.crMask);
        req.crMask    = it.crMask;             // 多位 → 任务内逐 CR 遍历确认
        req.ldro      = it.ldro;
        req.crc       = it.crcEnable ? 1 : 0;
        req.pktLen    = it.size > 0 ? quint8(it.size) : quint8(255);  // 0=未知按最大包长收
        req.syncWord  = syncWord;              // 同步字为模板级（条目表不再存）
        req.header    = it.header ? 1 : 0;    // 0=显式 1=隐式（与固件一致）
        req.iq        = it.iqReverse ? 1 : 0;
        req.execTimes = execTimes;             // 0=无限轮（常驻守）；>0=有限轮，跑满自报结束方可续跑
        return req;
    }

    static RxLaunch itemToLaunch(const TemplateMonitorItem &it, quint16 syncWord)
    {
        RxLaunch launch;
        launch.req = itemToRequest(it, syncWord);
        return launch;   // candidates 由调用方回填
    }

    // 模板级同步字：从身份表取（缺行时退回固件默认 0x3444）
    quint16 templateSyncWord(qint64 templateId)
    {
        TemplateInfo info;
        if (m_ts && m_ts->loadIdentity(templateId, info)) {
            return info.syncWord;
        }
        return 0x3444;
    }

    TemplateService *m_ts = nullptr;   // 使用，不拥有
};

#endif // DBPARAMSOURCE_H