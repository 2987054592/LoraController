#ifndef ITASKCONTEXT_H
#define ITASKCONTEXT_H

#include <QtGlobal>

class AbstractTask;

// 任务上下文：TaskDispatcher 通过它查询任务与调度策略。
// 由 TaskManager 实现；只提供查询，不下发命令、不创建任务。
// 原来叫 ITaskRegistry（注册表），因同时承担"查任务 + 查调度策略"
// 两项职责，改名并上提为上下文，使接口名与职责一致。
class ITaskContext
{
public:
    virtual ~ITaskContext() = default;

    // 按 taskId 查任务；任务移除后返回 null，迟到回调据此丢弃。
    virtual AbstractTask *taskById(qint64 taskId) const = 0;

    // 查询该芯片是否允许执行某类任务（禁止策略过滤）。
    // taskType 为 TaskType 的 int 值；未配置策略时默认允许。
    virtual bool isChipTaskAllowed(quint8 deviceId, quint8 chip,
                                   int taskType) const = 0;
};

#endif // ITASKCONTEXT_H
