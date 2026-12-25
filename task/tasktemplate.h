#ifndef TASKTEMPLATE_H
#define TASKTEMPLATE_H

#include <QString>

// 模板类型（任务调度机制.md §2.3）：只决定"开局派什么任务"。
// 对外三选一：扫描 / 重点监测 / 控守（与固件 phase、历史 dataType 同一口径）。
enum class TemplateType {
    Scan = 0,     // 扫描 → ScanTask
    Primary,      // 重点监测 → MonitorScanTask（参数源按 historyType 分流 + 测点归并 plan）
    DMRx,         // 控守 → GuardTask
    Unknown
};

// 任务模板：只做会话身份标记（透传，不持有任何任务数据）。
// 任务参数由 UI 在调用 startTemplate 时作为方法参数下发，模板不解析不改写。
struct TaskTemplate {
    qint64 id = -1;              // P3 落库时对应 template_record.id
    QString name;                // 展示用
    TemplateType type = TemplateType::Scan;
};

#endif // TASKTEMPLATE_H