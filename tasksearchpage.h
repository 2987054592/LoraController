#ifndef TASKSEARCHPAGE_H
#define TASKSEARCHPAGE_H

#include <QList>
#include <QPointer>
#include <QWidget>

#include "dataservice.h"
#include "tasktemplate.h"

class DataService;

QT_BEGIN_NAMESPACE
namespace Ui {
class TaskSearchPage;
}
QT_END_NAMESPACE

// 任务搜索页：按启动时间筛 task_record，把命中的任务摊成一条可多选的工具栏。
//
// 交互：
//   · 选好日期区间点"筛选" → 按区间（按天闭区间）重查；点"全部" → 清空区间重查整表；
//   · 每个任务在 QToolBar 上是一条 QCheckBox，文字 = "模板名 - 启动时间"，
//     勾选状态即"当前参与过滤的任务"，可以同时勾多个；
//   · 勾选变化 → 发 tasksChecked(taskIds)，宿主页面拿这些 task_record.id 去查命中数据；
//   · 列表重查（筛选/全部/换模板）时复选框整体重建，仍在新结果里的任务保持勾选，
//     勾选集变了才发信号（内部去重，避免宿主重复查库）。
class TaskSearchPage : public QWidget
{
    Q_OBJECT
public:
    explicit TaskSearchPage(QWidget *parent = nullptr);
    ~TaskSearchPage() override;

    // 注入数据服务（使用，不拥有）。设置后立即按当前条件加载一次
    void setService(DataService *service);
    // 限定只查某个模板的任务（<=0 = 不限模板）；值变化时重查
    void setTemplateId(qint64 templateId);
    // 限定任务来源模板类型（空 = 不限）；历史页只保留重点监测与控守会话
    void setAllowedTypes(const QList<TemplateType> &types);

    // 按当前条件（日期区间 + 模板）重查任务列表；仍在新结果里的任务保持勾选
    void reload();

    // 放大任务复选框（文字 + 勾选框），仅作用于本页内工具栏；
    // 默认 1.0（不调用即保持默认大小），宿主页面按需设置
    void setCheckBoxScale(qreal scale);

signals:
    // 当前勾选的任务 id（task_record.id）集合。
    // 空列表 = 一个都没勾，宿主此时不应展示任何数据（而不是退回"查全部"）
    void tasksChecked(const QList<qint64> &taskIds);

private:
    void clearTasks();
    void addTask(qint64 taskId, const QString &text, bool checked);
    QList<qint64> checkedTaskIds() const;
    // 勾选集与上次发出的不同才发信号
    void emitChecked();
    void onFilterClicked();
    // 异步查询回调：token 与当前代际不符的过期结果直接丢弃（防快速切筛选覆盖）
    void onTaskRecordsReady(const QList<TaskRecordInfo> &tasks, quint64 token);

    Ui::TaskSearchPage *ui;
    DataService *m_service = nullptr;
    qint64 m_templateId = -1;
    qreal m_checkBoxScale = 1.0;         // 任务复选框放大倍率（1.0 = 默认大小）
    QList<TemplateType> m_allowedTypes; // 允许的任务类型（空 = 不限）
    QList<qint64> m_lastEmitted;        // 上次发出的勾选集（去重用）
    quint64 m_queryGen = 0;             // 代际令牌：每次发起查询自增，防过期结果覆盖
};

#endif // TASKSEARCHPAGE_H