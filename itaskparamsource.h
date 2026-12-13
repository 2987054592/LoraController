#ifndef ITASKPARAMSOURCE_H
#define ITASKPARAMSOURCE_H

#include <QList>
#include "loracommonstruct.h"
#include "tasktemplate.h"

// 升级组装的公共覆盖规则（供调用方统一使用，实现类不做）：
// freqHz 恒取命中；sf/bw 命中带（非 0）则覆盖，缺失沿用基底。
// 调用方（SignalTaskTracker）组装顺序：基底 = source->xxxBase(hit) → applyHit
// → 拼候选集（原任务 candidates()）→ 提交单个任务。
inline RxTaskRequest applyHit(RxTaskRequest base, const HitSummary &hit) {
    base.freqHz = hit.freqHz;
    if (hit.sf != 0) base.sf = hit.sf;
    if (hit.bw != 0) base.bw = hit.bw;
    return base;
}

// 任务参数源：扫描 / 重点扫描 / 控守 / 发射全部任务参数的唯一读取口。
// 两个实现：UiParamSource（页面现场收集）、DbParamSource（P3，按模板读库）。
// 调用方（AppService / 将来的 SignalTaskTracker）只依赖本接口，切换实现不改调用方。
//
// 五场景数据来源（P2.7 步骤 3 + 2026-12-13 17:5x 修订：升级方法退化为"基底查询"）：
//  1. 扫描开局     scanLaunches()       UI/DB 都是完整参数 → 原样透传
//  2. 检测开局     monitorScanLaunches() 命中/模板已确认 freq/sf/bw → CR 遍历由
//                                         MonitorScanTask 任务内游标完成（上位机逐组合下发）
//  3. 控守开局     guardLaunches()      参数固定完整 → 原样透传，不循环
//  4. 扫描→检测升级 monitorScanBase(hit) 返回来源基底；命中覆盖/候选继承/Launch 组装
//                                         由调用方统一做（applyHit）
//  5. 检测→控守升级 guardBase(hit)       返回来源基底（监测确认值）；同上，单任务不循环
//
// 分工边界：
//  - 开局方法：模板启动 / 手动下发时由 AppService 调用；
//  - 升级基底方法：SignalTaskTracker 判定升级后调用——实现类只提供来源数据，
//    不做组装（否则 DB 实现要复制一遍组装逻辑）；升级产出恒为单个任务。
//  - 落库（写方向）不在本接口，走信号 + ITaskRecorder（另列）。
class ITaskParamSource
{
public:
    virtual ~ITaskParamSource() = default;

    // ---- 开局 ----
    // 模板身份：DB 实现从模板表读，UI 实现现场给；查无时 id < 0。
    virtual TaskTemplate template() = 0;
    // 各类任务的参数装载；返回空列表 = 该类无任务可下。
    virtual QList<ScanLaunch> scanLaunches() = 0;        // 扫描模板 → ScanTask（盲扫，完整参数）
    virtual QList<RxLaunch>   monitorScanLaunches() = 0; // 重点检测模板 → MonitorScanTask（CR 遍历）
    virtual QList<RxLaunch>   guardLaunches() = 0;       // 控守模板 → GuardTask（固定完整参数）
    virtual QList<TxLaunch>   txLaunches() = 0;          // 发射（扩展）

    // ---- 升级：基底查询（来源差异所在；组装由调用方统一做，见 applyHit）----
    // hit 作为查询键传入（DB 按 hit 条件查模板参数表；UI 实现忽略直接给默认值）。
    // 返回基底不含命中覆盖——freq/sf/bw 由调用方 applyHit 统一处理。
    virtual RxTaskRequest monitorScanBase(const HitSummary &hit) = 0;
    virtual RxTaskRequest guardBase(const HitSummary &hit) = 0;
};

#endif // ITASKPARAMSOURCE_H
