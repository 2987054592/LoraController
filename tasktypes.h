#ifndef TASKTYPES_H
#define TASKTYPES_H

#include <QString>
#include <QList>
#include <QtGlobal>

// 对外任务：扫描、重点扫描、重点监测、控守四类；Tx 为扩展能力。
// 对外口径与模板三选一（扫描 / 重点监测 / 控守）一致，固件 phase 同此口径。
enum class TaskType {
    Scan = 0,
    MonitorScan, // 重点扫描：freq/sf/bw 固定，任务内 4 CR 游标遍历确认 RX 参数
    Monitor,     // 重点监测（确认后的持续监听）
    Guard,       // 控守
    Tx,
    Unknown
};

// 芯片禁止任务策略：整芯片维度，UI 一次传入一批。
// forbiddenTaskTypes 存 TaskType 的 int 值；deviceId 即 DeviceId（quint8）。
struct ChipTaskPolicy {
    quint8     deviceId = 0;
    quint8     chip = 0;
    QList<int> forbiddenTaskTypes;   // 该芯片禁止执行的任务类型列表
};

inline bool chipAllowsTask(const ChipTaskPolicy &policy, TaskType type) {
    return !policy.forbiddenTaskTypes.contains(static_cast<int>(type));
}

enum class TaskState {
    Queued = 0,
    Running,
    Stopping,
    Finished,
    Aborted,
    Cancelled
};

// 任务层错误码（固件 errorCode > 0 原样透传）
enum TaskError {
    TaskErrSendFailed    = -1,
    TaskErrCancelled     = -3,
    TaskErrDeviceRemoved = -4,
    TaskErrTimeout       = -6
};

inline QString taskTypeName(TaskType type) {
    switch (type) {
    case TaskType::Scan:        return QStringLiteral("扫描");
    case TaskType::MonitorScan: return QStringLiteral("重点扫描");
    case TaskType::Monitor:     return QStringLiteral("重点监测");
    case TaskType::Guard:       return QStringLiteral("控守");
    case TaskType::Tx:          return QStringLiteral("发射");
    default:                    return QStringLiteral("未知");
    }
}

// 任务基础优先级；不按任务类型加权。
inline constexpr int    kTaskBasePriority = 100;
inline constexpr qint64 kTaskAgingStepMs = 5000;  // 每等 5s 提升 1
inline constexpr int    kTaskMaxAging     = 50;    // 老化上限

// 各任务类型初始优先级：相对差对齐 New（APQLoraGlobalData.h:46-49 的 2/2/2/3，
// 唯有控守高一级）。此处 Guard 高 10 点 = 老化上限内前 50 秒（5s/点）恒优先，
// 之后被老化追平——防饿死语义与 New 一致。
inline int taskTypePriority(TaskType type) {
    return (type == TaskType::Guard) ? kTaskBasePriority + 10 : kTaskBasePriority;
}

inline quint64 taskChipKey(quint8 deviceId, quint8 chip) {
    return (static_cast<quint64>(deviceId) << 8) | chip;
}

#endif // TASKTYPES_H