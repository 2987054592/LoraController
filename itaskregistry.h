#ifndef ITASKREGISTRY_H
#define ITASKREGISTRY_H

#include <QtGlobal>

class AbstractTask;

// 任务注册表：回调只持有 taskId，执行时按 ID 查任务。
// 由 TaskManager 实现；任务被移除后查不到，迟到回调直接忽略。
class ITaskRegistry
{
public:
    virtual ~ITaskRegistry() = default;
    virtual AbstractTask *taskById(qint64 taskId) const = 0;
};

#endif // ITASKREGISTRY_H
