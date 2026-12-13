#ifndef UIPARAMSOURCE_H
#define UIPARAMSOURCE_H

#include <QList>
#include <QtGlobal>
#include "itaskparamsource.h"

// UI 参数源：构造时按模板类型注入对应参数，一类一实例（一次启动只属于一个模板类型）。
// 接口方法按类型守卫返回：类型不对一律返回空列表，不会串类型。
// Scan 一个构造；Primary 与 DMRx 注入内容同构（RxTaskRequest + 候选集），共用一个构造，
// 由模板类型决定分别建 MonitorScanTask（CR 遍历）或 GuardTask（固定参数）。
//
// 五场景实现（编号对应 itaskparamsource.h 顶部的场景清单）：
//  1. scanLaunches()     扫描参数完整（UI 表单 / P3 DB 都给完整形态）→ 透传
//  2. monitorScanLaunches()  命中/模板已确认 freq/sf/bw → 透传注入值；
//                            缺失的 CR 等参数由 MonitorScanTask 任务内游标遍历
//  3. guardLaunches()    控守参数固定完整 → 透传，不循环
//  4. monitorScanBase(hit)   只提供来源基底（页面默认值）；命中覆盖等组装由调用方做
//  5. guardBase(hit)         只提供来源基底（监测确认值）；组装由调用方做，单任务产出
class UiParamSource : public ITaskParamSource
{
public:
    // ---- 场景 1：扫描开局。type 必须是 Scan，防类型错配 ----
    UiParamSource(const TaskTemplate &tpl, const QList<ScanLaunch> &scan)
        : m_tpl(tpl), m_scan(scan)
    {
        Q_ASSERT(tpl.type == TemplateType::Scan);
    }

    // ---- 场景 2/3：检测开局（Primary）或控守开局（DMRx）----
    // 注入内容同构：每个 RxLaunch = 确认的单点 RX 参数 + 候选集；
    // Primary 建 MonitorScanTask（CR 遍历），DMRx 建 GuardTask（固定参数）。
    UiParamSource(const TaskTemplate &tpl, const QList<RxLaunch> &rx)
        : m_tpl(tpl), m_rx(rx)
    {
        Q_ASSERT(tpl.type == TemplateType::Primary || tpl.type == TemplateType::DMRx);
    }

    // ---- 场景 4 的组合基底：扫描命中升级时，freqHz/sf/bw/execTimes 沿用这份，
    //      CR 由 MonitorScanTask 游标遍历（不再需要上位机给组合列表）----
    void setMonScanUpgradeBase(const RxTaskRequest &base) { m_monScanBase = base; }

    // ---- 场景 5 的唯一值基底：检测→控守升级时参数已确定，
    //      当前 HitSummary 只有 freqHz/sf/bw，CR/长度等由页面把监测确认值注入这里兜底；
    //      将来扩展 HitSummary 携带完整确认参数后可去掉基底 ----
    void setGuardUpgradeBase(const RxTaskRequest &base) { m_guardBase = base; }

    // ================= ITaskParamSource =================

    TaskTemplate template() override { return m_tpl; }

    // 场景 1：扫描开局——完整参数透传；类型不对返回空
    QList<ScanLaunch> scanLaunches() override
    {
        return m_tpl.type == TemplateType::Scan ? m_scan : QList<ScanLaunch>{};
    }

    // 场景 2：检测开局——确认的单点参数透传，CR 遍历交给任务游标；类型不对返回空
    QList<RxLaunch> monitorScanLaunches() override
    {
        return m_tpl.type == TemplateType::Primary ? m_rx : QList<RxLaunch>{};
    }

    // 场景 3：控守开局——固定完整参数透传，不循环；类型不对返回空
    QList<RxLaunch> guardLaunches() override
    {
        return m_tpl.type == TemplateType::DMRx ? m_rx : QList<RxLaunch>{};
    }

    // Tx 走 submitTx 单任务入口，不经过开局参数源
    QList<TxLaunch> txLaunches() override { return {}; }

    // 场景 4：扫描→检测升级——只提供来源基底（页面默认值），hit 参数忽略；
    //   命中覆盖/候选继承/Launch 组装由调用方统一做（接口头文件的 applyHit）。
    RxTaskRequest monitorScanBase(const HitSummary &hit) override
    {
        return m_monScanBase;                                  // sf/bw/execTimes 基底
    }

    // 场景 5：检测→控守升级——只提供来源基底（监测确认值），hit 参数忽略；
    //   组装由调用方统一做，产出单个任务（参数已唯一确定，不循环）。
    RxTaskRequest guardBase(const HitSummary &hit) override
    {
        return m_guardBase;                                    // 唯一值基底
    }

private:
    TaskTemplate m_tpl;          // 模板身份
    QList<ScanLaunch> m_scan;    // 场景 1 注入（Scan 构造）
    QList<RxLaunch> m_rx;        // 场景 2/3 注入（Primary=CR 遍历 / DMRx=固定参数）
    RxTaskRequest m_monScanBase; // 场景 4 的频点外字段基底（sf/bw/execTimes）
    RxTaskRequest m_guardBase;   // 场景 5 的唯一值基底
};

#endif // UIPARAMSOURCE_H
