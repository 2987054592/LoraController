#ifndef TASKTYPES_H
#define TASKTYPES_H

#include <QString>
#include <QtGlobal>

// 对外任务：scan、控守、坚守三类；Tx 为扩展能力。
enum class TaskType {
    Scan = 0,
    Monitor,    // 控守
    Guard,      // 坚守
    Tx,
    Unknown
};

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
    case TaskType::Scan:    return QStringLiteral("scan");
    case TaskType::Monitor: return QStringLiteral("控守");
    case TaskType::Guard:   return QStringLiteral("坚守");
    case TaskType::Tx:      return QStringLiteral("发射");
    default:                return QStringLiteral("未知");
    }
}

// 三类任务基础优先级相同；不按任务类型加权。
inline constexpr int    kTaskBasePriority = 100;
inline constexpr qint64 kTaskAgingStepMs = 5000;  // 每等 5s 提升 1
inline constexpr int    kTaskMaxAging     = 50;    // 老化上限

inline quint64 taskChipKey(quint8 deviceId, quint8 chip) {
    return (static_cast<quint64>(deviceId) << 8) | chip;
}

#endif // TASKTYPES_H
