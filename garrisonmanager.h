#ifndef GARRISONMANAGER_H
#define GARRISONMANAGER_H

#include <QList>
#include <QSet>
#include "loracommonstruct.h"
#include "tasktypes.h"

// 驻守芯片管理：扫描会话占用的芯片 = 驻守（只跑扫描，禁重点任务）；
// 其余在线芯片 = 弹性（留给升级链派生的重点任务）。
// 对齐 New 的通道分配（setScanChannelAllocation / resetScanChannelAllocation，
// APQLoraScheduler.cpp:1040/1099）；差异：当前为会话级挂钩（开始/结束），
// New 的动态勾选收回（stopRunningTasksByType，:1080-1083）后置（遗留 #18）。
//
// 统一聚合驻守三动作：
//   禁重点派发 → garrisonForbids()（TaskManager::isChipTaskAllowed 查询）
//   候选接管   → 候选集天然支持（UI 把驻守芯片放进扫描候选，Dispatcher 挑空闲的）
//   弹性收回   → 后置预留（遗留 #18）
//
// 纯状态 + 纯计算，零外部依赖（在线芯片列表由调用方传入过滤）。
class GarrisonManager
{
public:
    // 进入驻守：扫描会话启动，候选集覆盖的芯片全部记入驻守（自动去重）
    void enter(const QList<ChipRef> &chips)
    {
        for (const ChipRef &ref : chips) {
            m_garrison.insert(chipKey(ref));
        }
    }

    // 退出驻守：会话结束，清账（恢复芯片的重点任务资格，对齐 New resetScanChannelAllocation）
    void leave() { m_garrison.clear(); }

    bool isGarrisoned(const ChipRef &ref) const
    {
        return m_garrison.contains(chipKey(ref));
    }
    bool isGarrisoned(quint8 deviceId, quint8 chip) const
    {
        return m_garrison.contains(taskChipKey(deviceId, chip));
    }

    // 驻守禁令：驻守芯片禁三类重点任务（对齐 New Scheduler:1085-1088 关三类资格）
    static bool garrisonForbids(int taskType)
    {
        return taskType == static_cast<int>(TaskType::MonitorScan)
                || taskType == static_cast<int>(TaskType::Monitor)
                || taskType == static_cast<int>(TaskType::Guard);
    }

    // 弹性芯片 = 在线芯片 - 驻守芯片（在线列表由调用方传入，本类不持设备层）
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
    QSet<quint64> m_garrison;   // 驻守芯片键（chipKey = (deviceId<<8)|chip）
};

#endif // GARRISONMANAGER_H
