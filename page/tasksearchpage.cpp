#include "globalconfig.h"
#include "tasksearchpage.h"
#include "ui_tasksearchpage.h"

#include "dataservice.h"

#include <QAction>
#include <QCheckBox>
#include <QDate>
#include <QDateTime>
#include <QPushButton>
#include <QSizePolicy>
#include <QStyle>
#include <QToolBar>
#include <QVariant>
#include <algorithm>
#include <limits>

TaskSearchPage::TaskSearchPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TaskSearchPage)
{
    ui->setupUi(this);
    setAttribute(Qt::WA_StyledBackground, true);
    // QScrollArea 的 viewport 与内容控件也要允许 QSS 绘制背景，否则会露出深蓝底色
    ui->scrollArea->viewport()->setAttribute(Qt::WA_StyledBackground, true);
    ui->scrollAreaWidgetContents_2->setAttribute(Qt::WA_StyledBackground, true);

    connect(ui->filterButton, &QPushButton::clicked, this, &TaskSearchPage::onFilterClicked);
    connect(ui->allButton, &QPushButton::clicked, this, [this]() {
        ui->dateRange->clearRange();
        reload();
    });
}

TaskSearchPage::~TaskSearchPage()
{
    delete ui;
}

void TaskSearchPage::setService(DataService *service)
{
    m_service = service;
    reload();
}

void TaskSearchPage::setTemplateId(qint64 templateId)
{
    if (m_templateId == templateId) {
        return;
    }
    m_templateId = templateId;
    reload();
}

void TaskSearchPage::setAllowedTypes(const QList<TemplateType> &types)
{
    if (m_allowedTypes == types) {
        return;
    }
    m_allowedTypes = types;
    reload();
}

void TaskSearchPage::reload()
{
    clearTasks();

    if (!m_service) {
        emitChecked();
        return;
    }

    // 区间按天闭区间：起点取当天 00:00:00.000，终点取次日 00:00 前 1 毫秒。
    // 区间没选完整就当作"不限时间"（等同"全部"）
    qint64 fromMs = 0;
    qint64 toMs = std::numeric_limits<qint64>::max();
    if (ui->dateRange->isComplete()) {
        const QDate start = ui->dateRange->startDate();
        const QDate end = ui->dateRange->endDate();
        fromMs = start.startOfDay().toMSecsSinceEpoch();
        toMs = end.startOfDay().addDays(1).addMSecs(-1).toMSecsSinceEpoch();
    }

    // 阶段二：task_record 查询进专用线程池（loraData.db 数据域），
    // 数据就绪回主线程回调填充；快速切筛选由代际令牌丢弃过期结果。
    const quint64 token = ++m_queryGen;
    QPointer<TaskSearchPage> guard(this);
    m_service->queryTaskRecordsAsync(
        fromMs, toMs, m_templateId,
        [guard](const QList<TaskRecordInfo> &tasks, quint64 doneToken) {
            if (!guard) {
                return;
            }
            guard->onTaskRecordsReady(tasks, doneToken);
        },
        token);
}

/* 异步查询回调：只接受当前代际的结果，过期直接丢弃（防快速切筛选旧结果覆盖新筛选） */
void TaskSearchPage::onTaskRecordsReady(const QList<TaskRecordInfo> &tasks, quint64 token)
{
    if (!m_service || token != m_queryGen) {
        return;
    }

    // 重建时尽量保留原勾选：任务还在（同一区间内）就继续勾着，
    // 这样"切回本页触发重查"不会把用户刚选的任务清掉
    const QList<qint64> previous = m_lastEmitted;
    for (const TaskRecordInfo &task : tasks) {
        // 历史页只从重点监测/控守会话里找：其他类型的任务不列出来
        if (!m_allowedTypes.isEmpty()
                && !m_allowedTypes.contains(TemplateType(task.templateType))) {
            continue;
        }
        const QString name = task.templateName.isEmpty()
                ? QStringLiteral("任务 #%1").arg(task.id)
                : task.templateName;
        const QString started = QDateTime::fromMSecsSinceEpoch(task.startedAtMs)
                .toString(GlobalConfig::timeFormat());
        addTask(task.id, QStringLiteral("%1 - %2").arg(name, started),
                previous.contains(task.id));
    }

    // 工具栏在滚动区里：把最小高度定成"所有复选框排下来"的高度。
    // 否则 QToolBar 高度不够时会把放不下的项折叠成"扩展按钮"，滚动区就滚不起来了
    ui->taskToolBar->setMinimumHeight(ui->taskToolBar->sizeHint().height());

    // 重建后勾选集可能缩小（勾的任务不在新结果里了）：有变化才通知宿主
    emitChecked();
}

void TaskSearchPage::onFilterClicked()
{
    reload();
}

void TaskSearchPage::clearTasks()
{
    // 走 WidgetAction 加进来的按钮随 action 一起销毁（QWidgetAction 拥有 defaultWidget）
    ui->taskToolBar->clear();
}

void TaskSearchPage::addTask(qint64 taskId, const QString &text, bool checked)
{
    // 一个任务 = 工具栏上一条复选框（勾上就是"这个任务参与过滤"，可以同时勾多条）
    QCheckBox *box = new QCheckBox(text, ui->taskToolBar);
    box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    box->setToolTip(text);
    box->setProperty("taskId", QVariant::fromValue(taskId));
    // 先按原勾选状态设好，再接信号：恢复勾选本身不该被当成一次用户操作
    box->setChecked(checked);

    if (m_checkBoxScale != 1.0) {
        // 文字随倍率放大；勾选框指示器同步放大（取平台默认边长 × 倍率）
        box->setStyleSheet(QStringLiteral(
            "QCheckBox::indicator { width: %1px; height: %1px; }")
            .arg(qRound(qreal(style()->pixelMetric(QStyle::PM_IndicatorWidth))
                        * m_checkBoxScale)));
        QFont f = box->font();
        f.setPointSizeF(f.pointSizeF() * m_checkBoxScale);
        box->setFont(f);
    }

    ui->taskToolBar->addWidget(box);
    connect(box, &QCheckBox::toggled, this, &TaskSearchPage::emitChecked);
}

// 放大任务复选框（文字 + 勾选框）。倍率在下次 addTask 时生效：
// 由于每次 reload 都会重建复选框，设置后无需额外刷新
void TaskSearchPage::setCheckBoxScale(qreal scale)
{
    m_checkBoxScale = scale;
}

QList<qint64> TaskSearchPage::checkedTaskIds() const
{
    QList<qint64> ids;
    const QList<QAction *> actions = ui->taskToolBar->actions();
    for (QAction *action : actions) {
        QCheckBox *box = qobject_cast<QCheckBox *>(ui->taskToolBar->widgetForAction(action));
        if (box && box->isChecked()) {
            ids.append(box->property("taskId").toLongLong());
        }
    }
    return ids;
}

void TaskSearchPage::emitChecked()
{
    const QList<qint64> ids = checkedTaskIds();
    // 勾选集按"集合"比较（顺序随列表排列变化，不算变化），
    // 避免新增任务让列表顺序变一下就重复通知宿主查库
    QList<qint64> sorted = ids;
    std::sort(sorted.begin(), sorted.end());
    if (sorted == m_lastEmitted) {
        return;
    }
    m_lastEmitted = sorted;
    emit tasksChecked(ids);
}