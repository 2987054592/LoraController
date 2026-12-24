#include "statisticspage.h"
#include "ui_statisticspage.h"

#include "dataservice.h"
#include "qcustomplot.h"

#include <QMap>
#include <QToolTip>

#include <algorithm>

namespace {

struct Bin {
    QString label;
    double value;
};

QList<Bin> freqBins(const QList<MonitorHistoryRow> &rows)
{
    if (rows.isEmpty()) {
        return {};
    }
    const qint64 binHz = 1000000;                // 按整 MHz 归并一档：433.3/433.4 全部并入 433
    QMap<qint64, double> counts;
    for (const MonitorHistoryRow &r : rows) {
        counts[r.freqHz / binHz] += 1.0;
    }
    QList<Bin> bins;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        const qint64 binStartHz = it.key() * binHz;
        const qint64 mhz = binStartHz / 1000000;
        bins.append({ QString::number(mhz), it.value() });
    }
    return bins;
}

int bwToKHz(int bw)
{
    switch (bw) {
    case 4: return 125;
    case 5: return 250;
    case 6: return 500;
    default: return bw;
    }
}

QList<Bin> bwBins(const QList<MonitorHistoryRow> &rows)
{
    QMap<int, double> counts;
    for (const MonitorHistoryRow &r : rows) {
        counts[bwToKHz(r.bw)] += 1.0;
    }
    QList<Bin> bins;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        bins.append({ QStringLiteral("%1K").arg(it.key()), it.value() });
    }
    return bins;
}

QList<Bin> sfBins(const QList<MonitorHistoryRow> &rows)
{
    QMap<int, double> counts;
    for (const MonitorHistoryRow &r : rows) {
        counts[r.sf] += 1.0;
    }
    QList<Bin> bins;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        bins.append({ QString::number(it.key()), it.value() });
    }
    return bins;
}

void drawBars(QCustomPlot *plot, const QList<Bin> &bins,
              const QString &xTitle, const QString &yTitle,
              const QColor &color)
{
    plot->clearPlottables();
    plot->xAxis->setLabel(xTitle);
    plot->yAxis->setLabel(yTitle);
    plot->xAxis->setTicker(QSharedPointer<QCPAxisTicker>(new QCPAxisTicker));
    plot->setProperty("barLabels", QStringList());   // 每次绘制重置悬停标签

    if (bins.isEmpty()) {
        plot->xAxis->setLabel(QString());
        plot->yAxis->setLabel(QString());
        plot->xAxis->setRange(0.0, 1.0);
        plot->yAxis->setRange(0.0, 1.0);
        plot->replot();
        return;
    }

    QVector<double> xs, ys;
    QStringList labels;              // 用 QStringList，QVariant 对其有内置登记，toStringList 才能取回
    xs.reserve(bins.size());
    ys.reserve(bins.size());
    labels.reserve(bins.size());
    double maxValue = 0.0;
    for (int i = 0; i < bins.size(); ++i) {
        xs.append(i);                    // 类别序号做 key：柱距恒为 1，刻度与柱心严格对齐
        ys.append(bins.at(i).value);
        labels.append(bins.at(i).label);
        maxValue = std::max(maxValue, bins.at(i).value);
    }
    plot->setProperty("barLabels", labels);

    QCPBars *bars = new QCPBars(plot->xAxis, plot->yAxis);
    bars->setData(xs, ys);
    bars->setPen(QPen(color));
    bars->setBrush(QBrush(color));
    bars->setWidth(0.8);

    if (xs.size() <= 24) {
        QSharedPointer<QCPAxisTickerText> ticker(new QCPAxisTickerText);
        for (int i = 0; i < xs.size(); ++i) {
            ticker->addTick(xs.at(i), labels.at(i));
        }
        plot->xAxis->setTicker(ticker);
    }

    const int n = xs.size();
    plot->xAxis->setRange(-0.4, n - 0.6);   // 两端留半柱宽，边缘柱不被裁切
    plot->yAxis->setRange(0.0, std::max(maxValue, 1.0) * 1.15);
    plot->replot();
}

} // namespace

StatisticsPage::StatisticsPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::StatisticsPage)
{
    ui->setupUi(this);
    ui->splitter_2->setStretchFactor(0, 0);
    ui->splitter_2->setStretchFactor(1, 1);
    ui->splitter->setStretchFactor(0, 0);
    ui->splitter->setStretchFactor(1, 1);
    connectChartSignals();
}

StatisticsPage::~StatisticsPage()
{
    delete ui;
}

void StatisticsPage::connectChartSignals()
{
    const QList<QCustomPlot *> plots = {
        ui->plotScanFreq, ui->plotPrimaryFreq, ui->plotGuardFreq,
        ui->plotScanBw,  ui->plotPrimaryBw,  ui->plotGuardBw,
        ui->plotScanSf,  ui->plotPrimarySf,  ui->plotGuardSf,
    };
    for (QCustomPlot *plot : plots) {
        connect(plot, &QCustomPlot::mouseMove, this,
                [this, plot](QMouseEvent *event) {
            showBarTooltip(plot, event);
        });
    }
}

void StatisticsPage::showBarTooltip(QCustomPlot *plot, QMouseEvent *event)
{
    if (!plot) {
        return;
    }
    int dataIndex = -1;
    QCPAbstractPlottable *plottable =
        plot->plottableAt(event->pos(), false, &dataIndex);
    QCPBars *bars = qobject_cast<QCPBars *>(plottable);
    if (!bars || dataIndex < 0) {
        QToolTip::hideText();
        return;
    }

    // dataIndex 即柱子的序号，与类别轴 key=i 一一对应
    const QStringList labels =
        plot->property("barLabels").toStringList();
    const QString xText = labels.value(dataIndex);
    const double yValue = bars->data()->at(dataIndex)->value;
    if (xText.isEmpty()) {
        QToolTip::hideText();
        return;
    }

    // 垂直排列：第一行 x 值，第二行 y 值
    const QString text = xText + QStringLiteral("\n")
                         + QString::number(yValue, 'g', 12);
    QToolTip::showText(event->globalPos(), text, plot);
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
    QList<QCustomPlot *> plots = {
        ui->plotScanFreq, ui->plotPrimaryFreq, ui->plotGuardFreq,
        ui->plotScanBw,  ui->plotPrimaryBw,  ui->plotGuardBw,
        ui->plotScanSf,  ui->plotPrimarySf,  ui->plotGuardSf,
    };

    if (!m_service || m_taskIds.isEmpty()) {
        for (QCustomPlot *plot : plots) {
            plot->clearPlottables();
            plot->replot();
        }
        return;
    }

    MonitorHistoryFilter filter = ui->filterBar->filter();
    filter.includeScan = true;          // 统计页三种数据源都要：0=扫描 1=重点监测 2=控守
    const QList<MonitorHistoryRow> rows =
        m_service->monitorHistoryPage(m_taskIds, filter, 0, 1000000);

    QList<MonitorHistoryRow> scanRows, primaryRows, guardRows;
    for (const MonitorHistoryRow &r : rows) {
        switch (r.dataType) {
        case 0: scanRows.append(r); break;
        case 1: primaryRows.append(r); break;
        case 2: guardRows.append(r); break;
        default: break;
        }
    }

    static const QColor scanColor(31, 119, 180);
    static const QColor primaryColor(44, 160, 44);
    static const QColor guardColor(255, 127, 14);

    drawBars(ui->plotScanFreq, freqBins(scanRows), QStringLiteral("频率 (MHz)"),
             QStringLiteral("命中条数"), scanColor);
    drawBars(ui->plotPrimaryFreq, freqBins(primaryRows), QStringLiteral("频率 (MHz)"),
             QStringLiteral("命中条数"), primaryColor);
    drawBars(ui->plotGuardFreq, freqBins(guardRows), QStringLiteral("频率 (MHz)"),
             QStringLiteral("命中条数"), guardColor);

    drawBars(ui->plotScanBw, bwBins(scanRows), QStringLiteral("带宽 (kHz)"),
             QStringLiteral("命中条数"), scanColor);
    drawBars(ui->plotPrimaryBw, bwBins(primaryRows), QStringLiteral("带宽 (kHz)"),
             QStringLiteral("命中条数"), primaryColor);
    drawBars(ui->plotGuardBw, bwBins(guardRows), QStringLiteral("带宽 (kHz)"),
             QStringLiteral("命中条数"), guardColor);

    drawBars(ui->plotScanSf, sfBins(scanRows), QStringLiteral("SF"),
             QStringLiteral("命中条数"), scanColor);
    drawBars(ui->plotPrimarySf, sfBins(primaryRows), QStringLiteral("SF"),
             QStringLiteral("命中条数"), primaryColor);
    drawBars(ui->plotGuardSf, sfBins(guardRows), QStringLiteral("SF"),
             QStringLiteral("命中条数"), guardColor);
}