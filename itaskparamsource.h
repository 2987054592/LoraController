#ifndef ITASKPARAMSOURCE_H
#define ITASKPARAMSOURCE_H

#include <QList>
#include "loracommonstruct.h"
#include "tasktemplate.h"

// 升级组装的公共覆盖规则（供调用方统一使用，实现类不做）：
// 调用方顺序：base = source->xxxBase(templateId) → applyHit(base, hit) → 提交任务。
//   - freqHz 恒取命中；sf/bw 命中带（非 0）则覆盖；
//   - kind=1（RX 成功）时，cr/ldro/crc/header/iq 取命中确认值（这些参数已被真实解调验证）；
//   - kind=2（CAD 检出但 RX 超时）时保留基底默认，交由遍历任务去确认；
//   - dataLen>0 时用实际负载长度作为 pktLen。
// 升级路径不查条目表：命中帧缺的只有 sync_word（模板级）、pktLen（用 dataLen）、execTimes（默认值）。
inline RxTaskRequest applyHit(RxTaskRequest base, const HitSummary &hit) {
    base.freqHz = hit.freqHz;
    if (hit.sf != 0) base.sf = hit.sf;
    if (hit.bw != 0) base.bw = hit.bw;
    if (hit.kind == 1) {
        if (hit.cr != 0) base.cr = hit.cr;
        base.ldro   = hit.ldro;
        base.crc    = hit.crc;
        base.header = hit.header;
        base.iq     = hit.iq;
    }
    if (hit.dataLen != 0) base.pktLen = hit.dataLen;
    return base;
}

// 任务参数源：全部任务参数的唯一读取口。**唯一实现是 DbParamSource（从 db 读）**——
// 数据流为"UI 录入 → DB → 启动/升级时从 DB 读"，不存在 UI 侧参数（UiParamSource 已删除）。
// 调用方（AppService::startTemplateByIdAsync 内部 / SignalTaskTracker）只依赖本接口。
//
// 所有方法带 templateId（实现类无状态，会话上下文由调用方传入）。
//
// 场景（Launch 的 candidates 由调用方回填——来源只给参数，目标由调用方给）：
//  1. 扫描开局     scanLaunches(templateId)            is_enable=1 的扫描条目 → N 个 ScanLaunch
//     重点监测开局按 historyType 分流（对齐 New startPrimaryTemplate 的 historyType==0 判据）：
//     historyType==0 条目（扫描导入，RX 未确认）→ 未知参数（CR/IQ/CRC/数据长度）按模板
//       pollParam 四维矩阵全遍历（MonitorScanTask 逐组合下发确认，忽略条目自带参数）；
//     historyType!=0 条目（-1 手工添加 / 1 重点导入 / 2 控守导入 / 3 扫描命中导入）
//       → 同测点归并成一张 plan（cr 位图全部位 × size 区间，iq/crc/header/ldro 取条目，
//         一测点一 MonitorScanTask 遍历）。
//  3. 控守开局     guardLaunches(templateId)           is_enable=1 条目按测点键归并成 plan（cr 位图全部位 × iq/crc × size 单值），一测点一 GuardTask 遍历
//  4. 扫描→检测升级 monitorScanBase(templateId)    返回模板级基底（sync_word + 安全默认），不查条目
//  5. 检测→控守升级 guardBase(templateId)          返回模板级基底（sync_word + 无限轮次），不查条目
// 说明：命中帧自带 freq/sf/bw/cr/ldro/crc/header/iq 与 data_len，升级参数以 hit 为准；
//       基底只补命中帧缺失的模板级字段（sync_word），避免"取到无关条目的同步字/长度"。
//
// 分工边界：
//  - 开局方法：AppService::startTemplateByIdAsync → AppService::startTemplate(src, templateId, candidates) 调用；
//  - 升级基底方法：SignalTaskTracker 判定升级后调用——实现类只提供来源数据，
//    不做组装（命中覆盖/候选继承/Launch 构造由调用方统一做）；升级产出恒为单个任务。
//  - 落库（写方向）不在本接口，走信号 + ITaskRecorder（另列）。
class ITaskParamSource
{
public:
    virtual ~ITaskParamSource() = default;

    // ---- 开局 ----
    // 模板身份：从 db 读（查无时 id < 0）。
    virtual TaskTemplate loadTemplate(qint64 templateId) = 0;
    // 各类任务的参数装载；返回空列表 = 该类无条目可下。
    virtual QList<ScanLaunch> scanLaunches(qint64 templateId) = 0;          // is_enable=1 条目
    virtual QList<MonitorScanLaunch> monitorScanLaunches(qint64 templateId) = 0;   // 全部条目：historyType==0→首探+全遍历（同测点仅首条前置 CR 探测）；≠0→测点归并 plan
    virtual QList<GuardLaunch> guardLaunches(qint64 templateId) = 0;       // is_enable=1 条目：同测点归并 plan
    virtual QList<TxLaunch>   txLaunches(qint64 templateId) = 0;            // 发射（扩展）

    // ---- 升级：基底查询（只依赖模板级参数，与命中无关；命中覆盖由调用方 applyHit 统一做）----
    virtual RxTaskRequest monitorScanBase(qint64 templateId) = 0;
    // 升级组合表：按模板 pollParam 全量展开（size×CR×IQ×CRC 笛卡尔积，含 syncWord/header/execTimes），
    // 恒隐性头；命中/探测参数不收缩矩阵（2026-12-21 不锁 CR 拍板）。hit 仅保留为接口兼容。
    virtual MonitorScanPlan monitorScanPlan(qint64 templateId, const HitSummary &hit) = 0;
    // CR 探测子任务组合表：CR1..CR4 各试一次（各一步、execTimes=1、isCrProbe=true）。
    // 探测结果不锁 CR（2026-12-21 修订对齐 New）：探测命中仅降格 kind=2 落库作诊断，
    // 正式 monitorScanPlan() 按模板 pollParam 全量展开，不被探测收缩。
    virtual MonitorScanPlan crProbePlan(qint64 templateId, const HitSummary &scanHit) = 0;
    virtual RxTaskRequest guardBase(qint64 templateId) = 0;
};

#endif // ITASKPARAMSOURCE_H