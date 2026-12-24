#include "statisticspage.h"
#include "ui_statisticspage.h"

#include "chartgridwidget.h"
#include "dataservice.h"

StatisticsPage::StatisticsPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::StatisticsPage)
{
    ui->setupUi(this);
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
        ui->plotArea->clear();
        return;
    }

    MonitorHistoryFilter filter = ui->filterBar->filter();
    filter.includeScan = true;          // 统计页三种数据源都要：0=扫描 1=重点监测 2=控守
    const QList<MonitorHistoryRow> rows =
        m_service->monitorHistoryPage(m_taskIds, filter, 0, 1000000);

    ui->plotArea->setData(rows);
}