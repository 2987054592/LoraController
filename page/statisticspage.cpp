#include "statisticspage.h"
#include "ui_statisticspage.h"

#include "chartgridwidget.h"
#include "dataservice.h"

StatisticsPage::StatisticsPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::StatisticsPage)
{
    ui->setupUi(this);
    ui->plotArea->setDarkBackground(true);   // 统计页 9 张图黑底白字
    ui->splitter_2->setStretchFactor(0, 0);
    ui->splitter_2->setStretchFactor(1, 1);
    ui->splitter->setStretchFactor(0, 0);
    ui->splitter->setStretchFactor(1, 1);
}

StatisticsPage::~StatisticsPage()
{
    delete ui;
}

void StatisticsPage::setDataService(DataService *service)
{
    if (m_service) {
        return;
    }
    m_service = service;
    ui->widget->setCheckBoxScale(1.5);   // 任务复选框放大倍率（仅统计页）；须先于 setService
    ui->widget->setTemplateId(-1);
    ui->widget->setAllowedTypes({ TemplateType::Scan,
                                  TemplateType::Primary,
                                  TemplateType::DMRx });
    ui->widget->setService(m_service);
    connect(ui->widget, &TaskSearchPage::tasksChecked,
            this, &StatisticsPage::onTasksChecked);

    // 顶部筛选条：统计页三种数据源都要，数据类型含"扫描"
    ui->filterBar->setIncludeScan(true);
    connect(ui->filterBar, &MonitorHistoryFilterBar::filterApplied,
            this, &StatisticsPage::refreshCharts);
    connect(ui->filterBar, &MonitorHistoryFilterBar::filterReset,
            this, &StatisticsPage::refreshCharts);
}

void StatisticsPage::onTasksChecked(const QList<qint64> &taskIds)
{
    m_taskIds = taskIds;
    refreshCharts();
}

void StatisticsPage::refreshCharts()
{
    if (!m_service || m_taskIds.isEmpty()) {
        ++m_queryGen;                   // 空态也推一代，让在途旧查询结果作废
        ui->plotArea->clear();
        return;
    }

    MonitorHistoryFilter filter = ui->filterBar->filter();
    filter.includeScan = true;          // 统计页三种数据源都要：0=扫描 1=重点监测 2=控守

    // 阶段二：全量查询放专用线程池，回调回主线程灌图（快速切筛选由代际令牌丢弃过期结果）
    const quint64 token = ++m_queryGen;
    QPointer<StatisticsPage> guard(this);
    m_service->queryHistoryPageAsync(m_taskIds, filter, 0, 1000000,
        [guard](const HistoryPageResult &result, quint64 doneToken) {
            if (!guard) {
                return;
            }
            guard->onChartsDataReady(result, doneToken);
        },
        token);
}

void StatisticsPage::onChartsDataReady(const HistoryPageResult &result, quint64 token)
{
    if (!m_service || token != m_queryGen) {
        return;
    }
    ui->plotArea->setData(result.rows);
}