#ifndef GARRISONMANAGER_H
#define GARRISONMANAGER_H

#include <QList>
#include <QSet>
#include <QRandomGenerator>
#include "loracommonstruct.h"
#include "tasktypes.h"
#include <QtGlobal>

// 核心驻守芯片管理（P2.10 §5.5 通道资源模型）：
// 扫描会话启动时，从扫描候选芯片中精选 minCadScanChannels 颗"核心驻守"芯片
// （只跑扫描，禁重点任务），其余候选保持弹性（可被升级链派发的重点任务占用）。
// 与旧模型"候选集全量驻守"的区别：旧模型扫描候选覆盖全部在线芯片时弹性必空，
// 升级链派不出任务；新模型核心驻守只占 minCad 颗，弹性 = 在线 − 核心 ≥ 在线 − minCad，
// 扫描覆盖全芯片时仍留下充足弹性通道。
//
// 对齐 New 的通道分配（replanScanChannels / setScanChannelAllocation，
// APQLoraManager.cpp:1121-1230 / APQLoraScheduler.cpp:1040-1096）：
//   - 精选少量核心驻守（minCadScanChannels），保证有弹性；
//   - 多为现有核心方案保持稳定（避免运行中反复横跳）。
// 差异：当前为会话级挂钩（开始选核心/结束清账），New 的动态勾选收回
// （stopRunningTasksByType 停扫描让位）后置（遗留 #18，排队+老化已初见）。
//
// 统一聚合驻守三动作：
//   禁重点派发 → garrisonForbids()（TaskManager::isChipTaskAllowed 查询）
//   候选弹性   → selectCore 精选后未选中的候选自动回到弹性（弹性 = 在线 − 核心）
//   弹性收回   → 后置预留（遗留 #18）
//
// 纯状态 + 纯计算，零外部依赖（在线芯片列表由调用方传入过滤）。
class GarrisonManager
{
public:
    // 精选核心驻守：从扫描候选芯片中选 minCadScanChannels 颗（自动归一）。
    // 选择策略（对齐 New replanScanChannels 的"用户勾选通道优先 + 随机补足 + 稳定化"）：
    //   · 候选池即扫描模板登记的可扫芯片（若为空直接清空驻守）；
    //   · 目标数 = qBound(1, minCad, 候选数-1)：最少 1 颗、永远留 1 颗给弹性
    //     （若候选只剩 1 颗则核心就是它，弹性为空由调用方在线全集兜底）；
    //   · 稳定化：本轮会话中已存在核心方案且已选核心全部仍在候选池内，则保持
    //     （对齐 New residentPlanIsValid，避免每次触发都重新随机抽取）；
    //   · 不满足则随机抽取目标数的核心（Mersenne 随机，确定性足够）。
    void selectCore(const QList<ChipRef> &chips, quint8 minCadScanChannels)
    {
        if (chips.isEmpty()) {
            m_garrison.clear();
            m_planMinCore = 0;
            return;
        }

        // 归一：核心数下限 1，上限 候选数-1（留 1 颗弹性）
        const int maxCore = chips.size() > 1 ? chips.size() - 1 : 1;
        const int target  = qBound(1, static_cast<int>(minCadScanChannels), maxCore);
        m_planMinCore = target;

        const bool planValid = (m_garrison.size() == target);
        if (planValid) {
            bool allStillInPool = true;
            for (quint64 key : m_garrison) {
                if (!containsKey(chips, key)) {
                    allStillInPool = false;
                    break;
                }
            }
            if (allStillInPool) {
                return;   // 稳定化：核心方案未变，保持不重抽
            }
        }

        // 重新精选：洗牌候选，取前 target 颗
        QList<ChipRef> pool = chips;   // 候选池本身就是"用户登记的可扫芯片"
        for (int i = pool.size() - 1; i > 0; --i) {
            const int j = QRandomGenerator::global()->bounded(i + 1);
            pool.swapItemsAt(i, j);
        }

        QSet<quint64> core;
        const int take = qMin(target, pool.size());
        for (int i = 0; i < take; ++i) {
            core.insert(chipKey(pool.at(i)));
        }
        m_garrison = core;
    }

    // 退出驻守：会话结束，清账（恢复芯片的重点任务资格，对齐 New resetScanChannelAllocation）
    void leave()
    {
        m_garrison.clear();
        m_planMinCore = 0;
    }

    bool isGarrisoned(const ChipRef &ref) const
    {
        return m_garrison.contains(chipKey(ref));
    }
    bool isGarrisoned(quint8 deviceId, quint8 chip) const
    {
        return m_garrison.contains(taskChipKey(deviceId, chip));
    }

    // 该设备是否承载核心驻守芯片（设备离线动态 replan 判定用）：
    // chipKey = (deviceId<<8)|chip，高 8 位即设备号；设备断开整台离线，
    // 只需判断核心集合里是否含该设备任一 chip。
    bool deviceHasCore(quint8 deviceId) const
    {
        for (quint64 key : m_garrison) {
            if (static_cast<quint8>(key >> 8) == deviceId) {
                return true;
            }
        }
        return false;
    }

    // 本轮计划的核心驻守数量（0 = 尚无计划）
    int planCoreCount() const { return m_planMinCore; }

    // 驻守禁令：核心驻守芯片禁三类重点任务（对齐 New Scheduler:1085-1088 关三类资格）
    static bool garrisonForbids(int taskType)
    {
        return taskType == static_cast<int>(TaskType::MonitorScan)
                || taskType == static_cast<int>(TaskType::Monitor)
                || taskType == static_cast<int>(TaskType::Guard);
    }

    // 弹性芯片 = 在线芯片 - 核心驻守芯片（在线列表由调用方传入，本类不持设备层）
    QList<ChipRef> elasticChips(const QList<ChipRef> &allOnlineChips) const
    {
        QList<ChipRef> out;
        for (const ChipRef &ref : allOnlineChips) {
            if (!isGarrisoned(ref)) {
                out.append(ref);
            }
        }
        return out;
    }

    QSet<quint64> garrisonedKeys() const { return m_garrison; }

private:
    static bool containsKey(const QList<ChipRef> &chips, quint64 key)
    {
        for (const ChipRef &ref : chips) {
            if (chipKey(ref) == key) {
                return true;
            }
        }
        return false;
    }

    QSet<quint64> m_garrison;   // 核心驻守芯片键（chipKey = (deviceId<<8)|chip）
    int  m_planMinCore = 0;     // 最近一次 selectCore 计划的核心数量
};

#endif // GARRISONMANAGER_H