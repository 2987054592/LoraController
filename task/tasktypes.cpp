#include "utils.h"
#include "tasktypes.h"

bool chipAllowsTask(const ChipTaskPolicy &policy, TaskType type)
{
    return !policy.forbiddenTaskTypes.contains(static_cast<int>(type));
}

QString taskTypeName(TaskType type)
{
    switch (type) {
    case TaskType::Scan:        return QStringLiteral("扫描");
    case TaskType::MonitorScan: return QStringLiteral("重点扫描");
    case TaskType::Monitor:     return QStringLiteral("重点监测");
    case TaskType::Guard:       return QStringLiteral("控守");
    case TaskType::Tx:          return QStringLiteral("发射");
    default:                    return QStringLiteral("未知");
    }
}

int taskTypePriority(TaskType type)
{
    return (type == TaskType::Guard) ? kTaskBasePriority + 10 : kTaskBasePriority;
}

quint64 taskChipKey(quint8 deviceId, quint8 chip)
{
    return Utils::chipKey(deviceId, chip);
}