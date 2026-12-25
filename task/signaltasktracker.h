#ifndef SIGNALTASKTRACKER_H
#define SIGNALTASKTRACKER_H

#include "utils.h"
#include "globalconfig.h"
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QMetaObject>
#include <QObject>

#include "appservice.h"
#include "dataservice.h"
#include "itaskparamsource.h"
#include "loradebug.h"
#include "loracommonstruct.h"
#include "scancoverage.h"
#include "taskmanager.h"
#include "tasktemplate.h"
#include "tasktypes.h"

/* ============ 分桶聚合滑动窗口（P2.12 §4 拍板） ============
 * key = 窗口内秒序号 quint16（0..windowSec-1；300 秒窗口需覆盖 0..299，quint8 不够）；
 * value = 该秒命中数；只存非零秒桶；hit 时懒淘汰（淘汰条件左闭 <=）；
 * 全空归零后清空重开窗（避免 slot 计算跳空）；每个测点一个窗口实例。
 * 桶内另记写入绝对秒：cyclic key 无法区分"本周期"与"恰好整周期前"，
 * 携带写入秒后，懒淘汰的 <= 左闭才有唯一语义（内存上限不变，仍 <= windowSec 个桶）。 */
class SlidingWindowCounter
{
public:
    void setWindowSec(quint32 sec) { m_windowSec = sec; m_buckets.clear(); m_total = 0; }
    quint32 windowSec() const { return m_windowSec; }
    bool enabled() const { return m_windowSec > 0; }

    void add(qint64 nowMs, quint32 n = 1)
    {
        if (!enabled() || n == 0) {
            return;
        }
        const quint32 nowSec = static_cast<quint32>(nowMs / 1000);
        evictExpired(nowSec);
        Bucket &b = m_buckets[static_cast<quint16>(nowSec % m_windowSec)];
        b.cnt += n;
        b.sec = nowSec;
        m_total += n;
    }

    // 当前窗口内计数（读时顺带懒淘汰，读到的恒为有效窗口内计数）
    quint32 count(qint64 nowMs)
    {
        if (!enabled()) {
            return 0;
        }
        evictExpired(static_cast<quint32>(nowMs / 1000));
        return m_total;
    }

private:
    struct Bucket {
        quint32 sec = 0;   // 写入绝对秒（跨周期判龄用）
        quint32 cnt = 0;
    };

    // 懒淘汰：sec <= now - windowSec 视为过期（左闭 <=，P2.12 §4）
    void evictExpired(quint32 nowSec)
    {
        if (m_buckets.isEmpty()) {
            return;
        }
        const qint64 edge = static_cast<qint64>(nowSec) - static_cast<qint64>(m_windowSec);
        for (auto it = m_buckets.begin(); it != m_buckets.end(); ) {
            if (static_cast<qint64>(it.value().sec) <= edge) {
                m_total -= it.value().cnt;
                it = m_buckets.erase(it);
            } else {
                ++it;
            }
        }
        // 全空归零：清空重开窗，避免 slot 计算跳空（P2.12 §4）
        if (m_total == 0) {
            m_buckets.clear();
        }
    }

    quint32 m_windowSec = 0;
    QHash<quint16, Bucket> m_buckets;
    quint32 m_total = 0;
};

/* 第二阈值键 = 测点级粗键（2026-12-23 差异 #6 修订）：
 * 只留 (freqHz, bw, sf, syncWord, header)——同测点不同 cr/crc/iq/pktLen 确认
 * 命中共用一张计数窗口与去重条目；CR 以累积位图核算（m_crMask OR 累积）。
 * cf. New monitor_param 粗口径（freq/bw/sf/synHead/network 归并）。 */
struct MonitorParamKey {
    quint32 freqHz = 0;
    quint16 syncWord = 0;
    quint8 bw = 0;
    quint8 sf = 0;
    quint8 header = 0;
    bool operator==(const MonitorParamKey &o) const {
        return freqHz == o.freqHz && syncWord == o.syncWord
                && bw == o.bw && sf == o.sf && header == o.header;
    }
};

inline uint qHash(const MonitorParamKey &k, uint seed = 0)
{
    const quint64 a = (static_cast<quint64>(k.freqHz) << 32)
                    | (static_cast<quint64>(k.syncWord) << 16);
    const quint64 b = (static_cast<quint64>(k.bw) << 40)
                    | (static_cast<quint64>(k.sf) << 32)
                    | (static_cast<quint64>(k.header) << 8);
    return static_cast<uint>((a * 0x9E3779B97F4A7C15ULL)
                             ^ ((b + 0x165667B19E3779F9ULL) * 0xC2B2AE3D27D4EB4FULL)
                             ^ seed);
}

/* ============ SignalTaskTracker：升级链（P2.12，唯一缺口） ============
 * 职责：命中聚合与阈值判定 → 防重复派发 → 升级任务派生。
 *   扫描 → MonitorScan（先 crProbePlan 探测，收尾后派正式 monitorScanPlan 全量遍历）
 *        → 确认达标直接 GuardTask（guardBase + applyHit；crMask 取测点累积 CR
 *          位图，2026-12-23 差异 #6 修订，见项目文档 §15.6；无 MonitorTask 中转）。
 *
 * 对齐 New 的三处拍板（2026-12-21 修订，覆盖 P2.12 原拍板）：
 *   1. 不锁 CR：正式遍历矩阵只由 pollParam 决定（nextMonitorScanPollConfig:3871
 *      只读 pollParam.crMask），探测结果仅落原始记录并被三处排除（utils:410/804/843）；
 *   2. 探测命中照落库（utils:537 注释"四次 CR 探测也需要保留在重点监测原始记录中"），
 *      降格 kind=2 由 SessionRecordBridge 处理，tracker 不消费探测命中；
 *   3. 收尾即重建：正式 MonitorScan 一轮跑完重建下一轮（APQLoraManager.cpp:831-833），
 *      Guard 收尾重建重派（:849-850，持续控守）；异常/用户停止不自动拉起（:931）。
 *
 * 阈值口径（P2.12 §3，不变）：
 *   第一阈值：adTimeMin 窗口内同 (freqHz, sf) 命中 >= adCount（kind=1/2 都计入）；
 *   第二阈值：acTimeMin 窗口内确认命中 >= acDetectCount（仅 kind=1 且非探测）；
 *   acCount = 下发固件的控守执行次数（透传 Guard.execTimes），不参与阈值判定。
 * 阈值归属：Scan 会话用 template_scan_profile；Primary 会话用 template_monitor_profile。
 * 组合根组装（与 SessionRecordBridge 同风格），依赖全部为已落盘接口（P2.12 §6）。 */
class SignalTaskTracker : public QObject
{
    Q_OBJECT
public:
    explicit SignalTaskTracker(AppService *apps, TaskManager *tasks,
                               ITaskParamSource *src, DataService *data,
                               QObject *parent = nullptr)
        : QObject(parent)
        , m_apps(apps)
        , m_tasks(tasks)
        , m_src(src)
        , m_data(data)
    {
        Q_ASSERT(m_apps);
        Q_ASSERT(m_tasks);
        Q_ASSERT(m_src);
        Q_ASSERT(m_data);

        connect(m_apps, &AppService::hitReceived,
                this, &SignalTaskTracker::onHitReceived);
        connect(m_apps, &AppService::sessionChanged,
                this, &SignalTaskTracker::onSessionChanged);
        connect(m_tasks, &TaskManager::taskDone,
                this, &SignalTaskTracker::onTaskDone);
        connect(m_tasks, &TaskManager::taskFailed,
                this, &SignalTaskTracker::onTaskFailed);
    }

public slots:
    // 温和断链（停止按钮温和语义，2026-12-23 §16.4 拍板 B）：
    // 全登记条目（探测/正式组/控守）打 CreateDown → 等在跑任务自然收尾转 Shutdown，
    // 收尾不再续派。不杀任务（对齐 New remove() 只打标记）。
    void requestGracefulStop()
    {
        for (auto &e : m_signals) {
            e.state = TrackState::CreateDown;
        }
        for (auto &g : m_guards) {
            g.state = TrackState::CreateDown;
        }
    }

private slots:
    void onHitReceived(const HitSummary &hit)
    {
        if (!m_policy.valid) {
            return;
        }
        const qint64 now = QDateTime::currentMSecsSinceEpoch();

        // —— CR 探测命中：tracker 不消费（对齐 New）——
        // 探测结果只落原始记录（SessionRecordBridge 降格处理），并被升级计数
        // （utils:410）/参数确认（:843）/param 池（:804）三处排除。
        if (hit.isCrProbe) {
            return;
        }

        // —— 第一阈值：扫描命中计数（phase=1，kind=1/2 都计入，P2.12 §3）——
        // P2.14：命中档位先归组到组内根点（rootOf 查静态组表），
        // 再按 (freq, rootBwIdx, rootSf) 三元键计数/去重。
        if (hit.phase == 1) {
            if (!m_policy.autoDetect || m_policy.adCount == 0) {
                return;   // 阈值关闭（未勾选或次数<=0）不触发
            }
            int rootBwIdx = 0;
            quint8 rootSf = hit.sf;
            const int hitBwIdx = ScanSfCoverageRule::bwIdxOfByte(hit.bw);
            if (hitBwIdx >= 0) {
                const ScanSfPoint r = ScanSfCoverageRule::rootOf(hitBwIdx, hit.sf);
                rootBwIdx = r.bwIdx;
                rootSf = r.sf;
            }
            const quint64 skey = scanSignalKey(hit.freqHz, rootBwIdx, rootSf);
            SlidingWindowCounter &w = windowFor(m_scanWindows, skey,
                                                m_policy.adTimeMin * 60);
            w.add(now, 1);
            LORA_DBG("[UPGRADE] 第一阈值计数 freq=" << hit.freqHz
                     << " sf=" << static_cast<int>(hit.sf)
                     << " 窗口=" << m_policy.adTimeMin << "min 计数=" << w.count(now)
                     << "/" << m_policy.adCount);
            if (w.count(now) < m_policy.adCount) {
                return;
            }
            if (m_signals.contains(skey)) {
                LORA_DBG("[UPGRADE] 第一阈值去重：该信号已在升级链，跳过派发");
                return;   // 该信号已在升级链路中：去重（cf. New onScanFurtherMon:888）
            }
            SignalEntry e;
            e.freqHz = hit.freqHz;
            e.bw = hit.bw;      // 触发命中快照：派发组装 req.bw 用（非身份）
            e.sf = hit.sf;
            const qint64 probeId = dispatchProbe(e);
            if (probeId == 0) {
                return;   // 无弹性芯片：不回写 m_signals（等同扫码命中只计数），后续命中重试。
                          // 派发成功才落表 → 表内条目唯一生命周期为 Created→CreateDown→Shutdown
            }
            e.state = TrackState::Created;
            e.probeTaskId = probeId;
            m_signals.insert(skey, e);
            m_taskOwner.insert(probeId, skey);
            return;
        }

        // —— 第二阈值：确认命中计数（phase=2 且 kind=1；探测已被上面的分支拦截，
        //    等效 New addMonitorData 的 CR_PROBE 排除 + RX_DONE 要求，utils:410-411）——
        if (hit.phase == 2 && hit.kind == 1) {
            if (!m_policy.autoGuard || m_policy.acDetectCount == 0) {
                return;
            }
            const MonitorParamKey mkey = monitorParamKeyOf(hit);
            // 累积 CR 位图（差异 #6）：每次确认命中 OR 入实测 cr 位（无效 cr 不入位，
            // 同测点多 CR 汇成一张位图，派控守时原样透传供任务内遍历）。
            if (hit.cr >= 1 && hit.cr <= 4) {
                m_crMask[mkey] |= Utils::crToBit(hit.cr);
            }
            SlidingWindowCounter &w = windowFor(m_confirmWindows, mkey,
                                                m_policy.acTimeMin * 60);
            w.add(now, 1);
            LORA_DBG("[UPGRADE] 第二阈值计数 freq=" << hit.freqHz
                     << " sf=" << static_cast<int>(hit.sf)
                     << " 窗口=" << m_policy.acTimeMin << "min 计数=" << w.count(now)
                     << "/" << m_policy.acDetectCount);
            if (w.count(now) < m_policy.acDetectCount) {
                return;
            }
            if (m_guards.contains(mkey)) {
                LORA_DBG("[UPGRADE] 第二阈值去重：同测点已派控守，跳过");
                return;   // 同测点已派控守：去重（cf. New contains TaskCreated 拒绝）
            }
            GuardContext ctx;
            ctx.taskId = dispatchGuard(hit, m_crMask.value(mkey), &ctx.req);
            if (ctx.taskId == 0) {
                return;   // 无弹性芯片：留在计数态，后续确认命中重试
            }
            m_guards.insert(mkey, ctx);
            return;
        }
    }

    void onSessionChanged(qint64 sessionId, bool active)
    {
        Q_UNUSED(sessionId);
        clearAll();                       // 开场清账 + 停止会话清空计数/去重表（P2.10 §5.4）
        // 代际递增（无论启停）：作废在途的异步策略装载——
        // 回投校验 gen 不一致即丢弃（防旧会话慢读结果装填/覆盖新状态）。
        ++m_policyGen;
        if (active) {
            loadPolicy();
        }
    }

    void onTaskDone(qint64 taskId, DeviceId deviceId, quint8 chip, quint32 hits)
    {
        Q_UNUSED(deviceId);
        Q_UNUSED(chip);
        Q_UNUSED(hits);
        // 重建放到下一事件循环（Queued）：stopSession 的 taskDone 是同步到达的，
        // 排队后 sessionChanged(false) → clearAll 先执行，重建自动作废——
        // 防"停会话又被重派开新任务"的泄漏。
        QMetaObject::invokeMethod(this, [this, taskId]() { rebuildAfterDone(taskId); },
                                  Qt::QueuedConnection);
    }

    void onTaskFailed(qint64 taskId, DeviceId deviceId, quint8 chip, int errorCode)
    {
        Q_UNUSED(deviceId);
        Q_UNUSED(chip);
        Q_UNUSED(errorCode);
        // 控守异常/停止：移除去重条目，不自动拉起（对齐 New onMonitorFurtherGuard:931
        // TaskShutdown/TaskCreateDown 直接 return）。
        for (auto it = m_guards.begin(); it != m_guards.end(); ++it) {
            if (it.value().taskId == taskId) {
                m_guards.erase(it);
                break;
            }
        }
        onTaskFinished(taskId, false);
    }

private:
    /* 信号键（计数与去重统一标准，P2.14 组化修订，本类私有）：
     * 身份 = 根点三元组 (freqHz, rootBwIdx, rootSf)：命中档位先归组到组内根点，
     * 同组多档 (bw,sf) 命中进同一计数桶（少扫只发 root，检出坐标即 root）。
     * 必须带 rootBwIdx：组表 9 个组头中 SF11 出现 3 次、SF12 出现 3 次，
     * 只带 rootSf 会把不同组的命中误并同桶（P2.14 关键修正）。
     * bw 不进根身份，仅作触发命中快照（SignalEntry.bw）供派发组装 req.bw。 */
    static quint64 scanSignalKey(quint32 freqHz, int rootBwIdx, quint8 rootSf);

    /* 单信号升级状态机（对齐 New Tracker：TaskAdded→Created→CreateDown→Shutdown，
     * 2026-12-23 §16.4 第一步落盘，覆盖 SignalPhase 隐式三态）：
     *   Created    任务运行中（探测单任务 / 正式组多实例 / 控守）
     *   CreateDown 温和停止已请求：等待自然收尾，收尾转 Shutdown（断链不续派）
     *   Shutdown   终态：收尾完成，永不续派
     * 运行阶段判别：probeTaskId!=0 ⇒ 探测运行；formalPending>0 ⇒ 正式组运行。 */
    enum class TrackState {
        Created = 0,
        CreateDown,
        Shutdown
    };

    struct SignalEntry {
        quint32 freqHz = 0;
        quint8 bw = 0;              // 触发命中快照（派发组装 req.bw 用；非身份）
        quint8 sf = 0;
        TrackState state = TrackState::Created;
        qint64 probeTaskId = 0;
        // A 方案（P2.10 差异#1 / §14.3-A，多芯片分摊）：正式重点扫描一轮拆成
        // 多个子任务，组记账只留"剩余未收尾数"（0=本轮已结束）；
        // 子任务 taskId 全部进 m_taskOwner（taskId → skey）。探测仍单任务。
        int formalPending = 0;
    };

    struct GuardContext {           // 控守去重条目：已组装的固定参数（重派时重取弹性芯片）
        qint64 taskId = 0;
        RxTaskRequest req;
        TrackState state = TrackState::Created;
    };

    // 会话级阈值快照（开场装载，停止即失效）
    struct UpgradePolicy {
        bool valid = false;
        qint64 templateId = -1;
        TemplateType sessionType = TemplateType::Unknown;
        quint16 syncWord = GlobalConfig::kDefaultSyncWord;
        bool autoDetect = false;          // 第一阈值（仅 Scan 会话）
        quint32 adTimeMin = 0;
        quint32 adCount = 0;
        bool autoGuard = false;           // 第二阈值
        quint32 acTimeMin = 0;
        quint32 acDetectCount = 0;
        quint32 acCount = 0;              // 控守执行次数（非阈值）
    };

    AppService *m_apps = nullptr;      // 使用，不拥有：命中/会话信号、在线全集
    TaskManager *m_tasks = nullptr;    // 使用，不拥有：submitMonitorScan/submitGuard/elasticChips
    ITaskParamSource *m_src = nullptr; // 使用，不拥有：crProbePlan/monitorScanPlan/guardBase
    DataService *m_data = nullptr;     // 使用，不拥有：阈值 profile + syncWord

    UpgradePolicy m_policy;
    // 策略装载代际：onSessionChanged 每次加一（启停都加），异步装载回投时
    // 校验 gen 一致性，不一致即丢弃（防旧会话慢读结果覆盖新会话，跨线程铁律配套）。
    quint64 m_policyGen = 0;
    QHash<quint64, SignalEntry> m_signals;                         // 第一阈值去重 (freq,sf)
    QHash<quint64, SlidingWindowCounter> m_scanWindows;            // 第一阈值窗口（同键）
    QHash<MonitorParamKey, SlidingWindowCounter> m_confirmWindows; // 第二阈值窗口（测点粗键）
    QHash<MonitorParamKey, quint8> m_crMask;                       // 测点累积 CR 位图（差异 #6）
    QHash<MonitorParamKey, GuardContext> m_guards;                 // 第二阈值去重 + 重派上下文
    QHash<qint64, quint64> m_taskOwner;                            // 探测/正式任务 taskId → 信号键

    MonitorParamKey monitorParamKeyOf(const HitSummary &hit) const
    {
        MonitorParamKey k;
        k.freqHz = hit.freqHz;
        k.syncWord = m_policy.syncWord;
        k.bw = hit.bw;
        k.sf = hit.sf;
        k.header = hit.header;
        return k;
    }

    QList<ChipRef> elasticChips() const
    {
        return m_tasks->elasticChips(m_apps->allOnlineChips());
    }

    // 第一派：CR 探测（isCrProbe=true，CR1..CR4 各试一次，P2.12 §2 已落盘链路）
    qint64 dispatchProbe(const SignalEntry &e)
    {
        const QList<ChipRef> candidates = elasticChips();
        if (candidates.isEmpty()) {
            return 0;
        }
        HitSummary h;
        h.kind = 2;                        // 探测按"参数未知"口径（探测表自带 4 步）
        h.freqHz = e.freqHz;
        h.bw = e.bw;
        h.sf = e.sf;
        const MonitorScanPlan plan = m_src->crProbePlan(m_policy.templateId, h);
        RxTaskRequest req = m_src->monitorScanBase(m_policy.templateId);
        req.freqHz = e.freqHz;
        req.sf = e.sf;
        req.bw = e.bw;
        RxLaunch launch;
        launch.req = req;
        launch.candidates = candidates;
        const qint64 taskId = m_tasks->submitMonitorScan(launch, plan);
        LORA_DBG("[UPGRADE] 派 CR 探测 freq=" << e.freqHz << " sf=" << static_cast<int>(e.sf)
                 << " bw=" << static_cast<int>(e.bw) << " 步数=" << plan.steps.size()
                 << " 候选=" << loraChipsText(candidates) << " task=" << taskId);
        return taskId;
    }

    // 第二派：正式重点扫描 —— 对齐 New（APQLoraScheduler.cpp:3871）：
    // 遍历矩阵只由模板 pollParam 决定（CR×IQ×CRC×size 全量），探测结果不收缩遍历。
    // A 方案（P2.10 差异#1 / §14.3-A，多芯片分摊）：全矩阵按 steps 均分成
    // K=min(弹性芯片数, 组合数) 段，各段同 launch 身份提交独立子任务；
    // dispatcher 的 firstFreeChip+busyChips 自动把它们分到不同空闲芯片
    // （调度器零改动）。失败语义（保守）：组内任一子任务失败 → 整组回退
    // ScanCounting，其余兄弟收尾时 m_signals 已无此键自动作废（见 onTaskFinished）。
    // 探测任务不切片：crProbePlan 仅 4 步，拆无并行收益；K<=1 退化为原单任务行为。
    QList<qint64> dispatchFormal(const SignalEntry &e)
    {
        const QList<ChipRef> candidates = elasticChips();
        if (candidates.isEmpty()) {
            return {};
        }
        HitSummary h;
        h.kind = 2;                        // 全量展开（不锁 CR，2026-12-21 修订）
        h.freqHz = e.freqHz;
        h.bw = e.bw;
        h.sf = e.sf;
        const MonitorScanPlan full = m_src->monitorScanPlan(m_policy.templateId, h);
        RxTaskRequest req = m_src->monitorScanBase(m_policy.templateId);
        req.freqHz = e.freqHz;
        req.sf = e.sf;
        req.bw = e.bw;

        const int total = full.steps.size();
        if (total <= 0) {
            return {};                     // 矩阵异常为空：整组失败（正常不会到，兜底）
        }
        const int K = qBound(1, candidates.size(), total);   // 切分数（≤ 弹性数 ≤ 组合数）

        QList<qint64> ids;
        if (K <= 1 || total == 1) {
            // 单芯片/组合数不足：不拆，保持原单任务行为（退化安全）
            RxLaunch launch;
            launch.req = req;
            launch.candidates = candidates;
            const qint64 taskId = m_tasks->submitMonitorScan(launch, full);
            if (taskId != 0) {
                ids.append(taskId);
            }
            LORA_DBG("[UPGRADE] 派正式重点扫描(单任务) freq=" << e.freqHz
                     << " sf=" << static_cast<int>(e.sf) << " bw=" << static_cast<int>(e.bw)
                     << " 组合数=" << total
                     << " 候选=" << loraChipsText(candidates) << " task=" << taskId);
            return ids;
        }

        // 多芯片分摊：steps 均分 K 段（余数均匀摊给前几段），逐段 submit；
        // 每段子任务带同一份 candidates，dispatcher 按忙芯片天然错开。
        const int base = total / K;
        int extra = total % K;
        int offset = 0;
        for (int i = 0; i < K; ++i) {
            const int len = base + (extra-- > 0 ? 1 : 0);
            MonitorScanPlan sub = full;            // 复制：syncWord/header/execTimes 同款
            sub.steps = full.steps.mid(offset, len);
            offset += len;
            RxLaunch launch;
            launch.req = req;
            launch.candidates = candidates;
            const qint64 taskId = m_tasks->submitMonitorScan(launch, sub);
            if (taskId != 0) {
                ids.append(taskId);
            }
        }
        LORA_DBG("[UPGRADE] 派正式重点扫描(组) freq=" << e.freqHz
                 << " sf=" << static_cast<int>(e.sf) << " bw=" << static_cast<int>(e.bw)
                 << " 组合总数=" << total << " 切片数=" << K
                 << " 提交成功=" << ids.size()
                 << " 候选=" << loraChipsText(candidates));
        return ids;
    }

    // 命中帧覆盖基底参数（升级组装的公共覆盖规则，实现类不做）：
    //   - freqHz 恒取命中；sf/bw 命中带（非 0）则覆盖；
    //   - kind=1（RX 成功）时，cr/ldro/crc/header/iq 取命中确认值（这些参数已被真实解调验证）；
    //   - kind=2（CAD 检出但 RX 超时）时保留基底默认，交由遍历任务去确认；
    //   - dataLen>0 时用实际负载长度作为 pktLen。
    // 升级路径不查条目表：命中帧缺的只有 sync_word（模板级）、pktLen（用 dataLen）、execTimes（默认值）。
    RxTaskRequest applyHit(RxTaskRequest base, const HitSummary &hit) const;

    // 第三派：控守（无 CR 探测、无 MonitorTask 中转，P2.12 §2）。
    // CR 口径（2026-12-23 差异 #6 修订）：crMask = 测点累积 CR 位图——
    // 同测点在监测期间确认出现过的所有 CR 位，控守任务内遍历，对齐 New
    // firstValidFlatCrIndex params × CR 位语义；位图为空（cr 均无效）时兜底
    // 0x0F 全遍历。
    // 开局路径不受影响：条目 crMask 由用户勾选决定（dbparamsource itemToRequest）。
    // 组装结果经 outReq 带出，写入 GuardContext 供收尾重派复用。
    qint64 dispatchGuard(const HitSummary &hit, quint8 crMaskAccum,
                         RxTaskRequest *outReq)
    {
        const QList<ChipRef> candidates = elasticChips();
        if (candidates.isEmpty()) {
            return 0;
        }
        RxTaskRequest req = m_src->guardBase(m_policy.templateId);
        req = applyHit(req, hit);          // freq/sf/bw/cr/ldro/crc/header/iq/pktLen 覆盖
        req.crMask = (crMaskAccum != 0)
                         ? static_cast<quint8>(crMaskAccum)
                         : quint8(0x0F);   // 累积 CR 位图；空则兜底全遍历
        req.execTimes = static_cast<quint16>(m_policy.acCount);   // acCount 透传（0=常驻）
        if (outReq) {
            *outReq = req;
        }
        RxLaunch launch;
        launch.req = req;
        launch.candidates = candidates;
        const qint64 taskId = m_tasks->submitGuard(launch);
        LORA_DBG("[UPGRADE] 派控守 freq=" << req.freqHz
                 << " sf=" << static_cast<int>(req.sf) << " bw=" << static_cast<int>(req.bw)
                 << " crMask=" << static_cast<int>(req.crMask)
                 << " execTimes=" << req.execTimes
                 << " 候选=" << loraChipsText(candidates) << " task=" << taskId);
        return taskId;
    }

    void onTaskFinished(qint64 taskId, bool ok)
    {
        const auto it = m_taskOwner.constFind(taskId);
        if (it == m_taskOwner.constEnd()) {
            return;   // 非升级链派生的任务（开局任务等）——忽略
        }
        const quint64 skey = it.value();
        const auto sit = m_signals.find(skey);
        if (sit == m_signals.end()) {
            m_taskOwner.erase(it);
            return;
        }
        SignalEntry &e = sit.value();

        // —— 温和停止 / 已断链：自然收尾 → 终态 Shutdown，不续派。
        //    （CreateDown 在 requestGracefulStop 已打；Shutdown 是同一信号
        //     其余兄弟子任务再次收尾时的幂等收敛）——
        if (e.state == TrackState::CreateDown
                || e.state == TrackState::Shutdown) {
            e.state = TrackState::Shutdown;
            m_taskOwner.erase(it);
            return;
        }

        // —— 探测任务收尾：无论命中与否都派正式（对齐 New：探测是 MonitorScan 的
        //    beforeSubMission，跑完接正式遍历；APQLoraManager.cpp:833 一轮建一轮）——
        if (e.probeTaskId != 0 && e.probeTaskId == taskId) {
            m_taskOwner.erase(it);
            e.probeTaskId = 0;
            if (!ok) {
                m_signals.erase(sit);      // 探测失败/超时 → 回退计数态（出口①）
                return;
            }
            const QList<qint64> formals = dispatchFormal(e);
            if (formals.isEmpty()) {
                m_signals.erase(sit);      // 无弹性芯片/矩阵异常 → 回退（出口②，后续命中重触发）
                return;
            }
            e.state = TrackState::Created;
            e.formalPending = formals.size();
            for (qint64 id : formals) {
                m_taskOwner.insert(id, skey);
            }
            return;
        }

        // —— 正式重点扫描收尾：组内任一子任务完成先减计数，只有最后一个
        //    才决定"重建下一轮"或"整组回退"（对齐 New APQLoraManager.cpp:831-833，
        //    不回退、不等下一次扫描命中）——
        if (e.formalPending > 0) {
            m_taskOwner.erase(it);
            if (!ok) {
                m_signals.erase(sit);      // 组内任一失败 → 整组回退（出口③）；
                                           // 其余兄弟收尾时 m_signals 已无此键，自动作废不重建
                return;
            }
            if (--e.formalPending > 0) {
                return;                    // 还有子任务在跑：等最后一个收尾
            }
            const QList<qint64> nextIds = dispatchFormal(e);
            if (nextIds.isEmpty()) {
                m_signals.erase(sit);      // 无弹性芯片 → 回退（出口④）
                return;
            }
            e.formalPending = nextIds.size();
            for (qint64 id : nextIds) {
                m_taskOwner.insert(id, skey);
            }
            return;
        }
    }

    void rebuildAfterDone(qint64 taskId)
    {
        // —— 控守收尾 → 重建重派（对齐 New APQLoraManager.cpp:849-850，持续控守）；
        //    温和停止（CreateDown/Shutdown）→ 断链不重派，收敛终态 ——
        for (auto it = m_guards.begin(); it != m_guards.end(); ++it) {
            if (it.value().taskId == taskId) {
                if (it.value().state != TrackState::Created) {
                    it.value().state = TrackState::Shutdown;   // 终态：不再续派
                    return;
                }
                RxLaunch launch;
                launch.req = it.value().req;
                launch.candidates = elasticChips();
                const qint64 newId = m_tasks->submitGuard(launch);
                if (newId != 0) {
                    it.value().taskId = newId;
                }   // 无弹性芯片：保留条目，等下一次确认命中重触发
                return;
            }
        }
        // 其余（探测/正式任务）走统一收尾
        onTaskFinished(taskId, true);
    }

    void loadPolicy()
    {
        m_policy = UpgradePolicy{};
        const qint64 tplId = m_apps->currentTemplateId();
        if (tplId <= 0) {
            return;
        }
        // 本次装载代际快照：onSessionChanged 已 ++m_policyGen，此处取器快照作为
        // 装载凭证；回投时 gen 不一致（期间又发生会话切换）即丢弃过期结果。
        const quint64 gen = m_policyGen;
        const TemplateType sessionType = m_apps->currentTemplateType();
        m_policy.templateId = tplId;
        m_policy.sessionType = sessionType;

        LORA_DBG("[UPGRADE] 策略装载(异步) tpl=" << tplId
                 << " type=" << static_cast<int>(sessionType) << " gen=" << gen);

        // 三层 queued 投递（与 AppService::startTemplateByIdAsync 同款，跨线程铁律）：
        //  ① 以 m_data（亲和主线程）为上下文投到主线程读模板/profile；
        //  ② 结果以 this（T4）为上下文回投本类续装 m_policy；
        //  ③ 装配后 m_policy.valid 置位，后续 onHitReceived 以 valid 门控即可用。
        // 核心线程安全边界：读取完全收敛到主线程 DataService 内执行，T4 只接收
        // 已拷出的标量/结构快照，绝不跨线程直调主线程对象。
        QMetaObject::invokeMethod(m_data,
            [this, tplId, sessionType, gen]() {
                // 只读需要的那一侧 profile，避免无谓双读：
                // Scan 会话才有一阈值(autoDetect/adTimeMin/adCount)+二阈值(autoGuard)；
                // Primary 会话只有二阈值（重点→控守）。syncWord 恒读。
                TemplateScanProfile scanProf;
                TemplateMonitorProfile monProf;
                const bool haveScan = (sessionType == TemplateType::Scan);
                if (haveScan) {
                    scanProf = m_data->loadScanProfile(tplId);
                } else if (sessionType == TemplateType::Primary) {
                    monProf = m_data->loadMonitorProfile(tplId);
                }
                TemplateInfo info;
                const bool haveTpl = m_data->loadTemplate(tplId, info);
                QMetaObject::invokeMethod(this,
                    [this, gen, haveTpl, syncWord = info.syncWord,
                     haveScan, scanProf, monProf]() {
                        // 代际校验：装载期间会话已切换/停止，丢弃过期结果
                        if (gen != m_policyGen) {
                            LORA_DBG("[UPGRADE] 策略装载作废：会话已切换 gen="
                                     << gen << " cur=" << m_policyGen);
                            return;
                        }
                        if (haveTpl) {
                            m_policy.syncWord = syncWord;
                        }
                        if (haveScan) {
                            m_policy.autoDetect = scanProf.isAutoDetect;
                            m_policy.adTimeMin = scanProf.adTimeMin;
                            m_policy.adCount = scanProf.adCount;
                            m_policy.autoGuard = scanProf.isAutoGuard;
                            m_policy.acTimeMin = scanProf.acTimeMin;
                            m_policy.acDetectCount = scanProf.acDetectCount;
                            m_policy.acCount = scanProf.acCount;
                        } else if (m_policy.sessionType == TemplateType::Primary) {
                            m_policy.autoGuard = monProf.isAutoGuard;
                            m_policy.acTimeMin = monProf.acTimeMin;
                            m_policy.acDetectCount = monProf.acDetectCount;
                            m_policy.acCount = monProf.acCount;
                        }
                        m_policy.valid = (m_policy.sessionType == TemplateType::Scan
                                          || m_policy.sessionType == TemplateType::Primary);
                        LORA_DBG("[UPGRADE] 策略装载完成 autoDetect="
                                 << m_policy.autoDetect << " autoGuard=" << m_policy.autoGuard
                                 << " valid=" << m_policy.valid);
                    },
                    Qt::QueuedConnection);
            },
            Qt::QueuedConnection);
    }

    void clearAll()
    {
        m_signals.clear();
        m_scanWindows.clear();
        m_confirmWindows.clear();
        m_crMask.clear();
        m_guards.clear();
        m_taskOwner.clear();
    }

    template <typename K>
    SlidingWindowCounter &windowFor(QHash<K, SlidingWindowCounter> &hash,
                                    const K &key, quint32 windowSec) const
    {
        SlidingWindowCounter &w = hash[key];
        if (w.windowSec() != windowSec) {
            w.setWindowSec(windowSec);
        }
        return w;
    }
};

#endif // SIGNALTASKTRACKER_H