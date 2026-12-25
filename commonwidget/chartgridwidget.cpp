#include "globalconfig.h"
#include "utils.h"
#include "chartgridwidget.h"
#include "ui_chartgridwidget.h"

#include "qcustomplot.h"

#include <QMap>
#include <QMouseEvent>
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
    const qint64 binHz = GlobalConfig::kMHz;                // 按整 MHz 归并一档：433.3/433.4 全部并入 433
    QMap<qint64, double> counts;
    for (const MonitorHistoryRow &r : rows) {
        counts[r.freqHz / binHz] += 1.0;
    }
    QList<Bin> bins;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        const qint64 binStartHz = it.key() * binHz;
        const qint64 mhz = binStartHz / GlobalConfig::kMHz;
        bins.append({ QString::number(mhz), it.value() });
    }
    return bins;
}

QList<Bin> bwBins(const QList<MonitorHistoryRow> &rows)
{
    QMap<int, double> counts;
    for (const MonitorHistoryRow &r : rows) {
        counts[Utils::bwToKHz(r.bw)] += 1.0;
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

ChartGridWidget::ChartGridWidget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ChartGridWidget)
{
    ui->setupUi(this);

    // 收集 ui 中排布好的 9 张图：[维度][数据源] 维度 0=频率 1=带宽 2=SF
    m_plots[0][0] = ui->plotScanFreq;
    m_plots[0][1] = ui->plotPrimaryFreq;
    m_plots[0][2] = ui->plotGuardFreq;
    m_plots[1][0] = ui->plotScanBw;
    m_plots[1][1] = ui->plotPrimaryBw;
    m_plots[1][2] = ui->plotGuardBw;
    m_plots[2][0] = ui->plotScanSf;
    m_plots[2][1] = ui->plotPrimarySf;
    m_plots[2][2] = ui->plotGuardSf;

    connectChartSignals();
}

ChartGridWidget::~ChartGridWidget()
{
    delete ui;
}

void ChartGridWidget::connectChartSignals()
{
    for (int dim = 0; dim < 3; ++dim) {
        for (int src = 0; src < 3; ++src) {
            QCustomPlot *plot = m_plots[dim][src];
            connect(plot, &QCustomPlot::mouseMove, this,
                    [this, plot](QMouseEvent *event) {
                showBarTooltip(plot, event);
            });
        }
    }
}

void ChartGridWidget::showBarTooltip(QCustomPlot *plot, QMouseEvent *event)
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

void ChartGridWidget::setData(const QList<MonitorHistoryRow> &rows)
{
    m_rows = rows;
    drawCharts();
}

void ChartGridWidget::clear()
{
    m_rows.clear();
    drawEmpty();
}

void ChartGridWidget::setDarkBackground(bool dark)
{
    // 统计页黑底白字；报告导出/预览白底黑字（两套场景共用同一组件，需显式切换）
    const QColor bg = dark ? QColor(0, 0, 0) : QColor(255, 255, 255);
    const QColor fg = dark ? QColor(255, 255, 255) : QColor(0, 0, 0);
    const QColor grid = dark ? GlobalConfig::rgb(GlobalConfig::kTableGrid)
                             : QColor(220, 220, 220);

    for (int dim = 0; dim < 3; ++dim) {
        for (int src = 0; src < 3; ++src) {
            QCustomPlot *plot = m_plots[dim][src];
            plot->setBackground(QBrush(bg));
            for (QCPAxis *axis : { plot->xAxis, plot->yAxis }) {
                axis->setTickLabelColor(fg);
                axis->setLabelColor(fg);
                axis->setBasePen(QPen(fg));
                axis->setTickPen(QPen(fg));
                axis->setSubTickPen(QPen(fg));
                axis->grid()->setPen(QPen(grid));
                axis->grid()->setSubGridPen(QPen(grid, 1, Qt::DotLine));
            }
            plot->replot();
        }
    }

    // 总览图由 grab() 截整个组件，容器与图标题标签也必须跟随底色切换
    setProperty("darkBackground", dark);
    style()->unpolish(this);
    style()->polish(this);
    for (QWidget *w : findChildren<QWidget *>()) {
        style()->unpolish(w);
        style()->polish(w);
    }
}

void ChartGridWidget::drawCharts()
{
    QList<MonitorHistoryRow> scanRows, primaryRows, guardRows;
    for (const MonitorHistoryRow &r : m_rows) {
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

    drawBars(m_plots[0][0], freqBins(scanRows),
             QStringLiteral("频率 (MHz)"), QStringLiteral("命中条数"), scanColor);
    drawBars(m_plots[0][1], freqBins(primaryRows),
             QStringLiteral("频率 (MHz)"), QStringLiteral("命中条数"), primaryColor);
    drawBars(m_plots[0][2], freqBins(guardRows),
             QStringLiteral("频率 (MHz)"), QStringLiteral("命中条数"), guardColor);

    drawBars(m_plots[1][0], bwBins(scanRows),
             QStringLiteral("带宽 (kHz)"), QStringLiteral("命中条数"), scanColor);
    drawBars(m_plots[1][1], bwBins(primaryRows),
             QStringLiteral("带宽 (kHz)"), QStringLiteral("命中条数"), primaryColor);
    drawBars(m_plots[1][2], bwBins(guardRows),
             QStringLiteral("带宽 (kHz)"), QStringLiteral("命中条数"), guardColor);

    drawBars(m_plots[2][0], sfBins(scanRows),
             QStringLiteral("SF"), QStringLiteral("命中条数"), scanColor);
    drawBars(m_plots[2][1], sfBins(primaryRows),
             QStringLiteral("SF"), QStringLiteral("命中条数"), primaryColor);
    drawBars(m_plots[2][2], sfBins(guardRows),
             QStringLiteral("SF"), QStringLiteral("命中条数"), guardColor);
}

void ChartGridWidget::drawEmpty()
{
    for (int dim = 0; dim < 3; ++dim) {
        for (int src = 0; src < 3; ++src) {
            QCustomPlot *plot = m_plots[dim][src];
            plot->clearPlottables();
            plot->replot();
        }
    }
}

/* 导出 9 合一总览图：将整个组件（含布局与标题）按目标尺寸离屏渲染。
 * 临时改到目标尺寸而不是直接 render 当前 rect —— 保证导出图轴标签清晰可读。 */
QPixmap ChartGridWidget::exportGridPixmap(const QSize &size) const
{
    QWidget *self = const_cast<ChartGridWidget *>(this);
    const QSize oldSize = self->size();
    self->resize(size);
    self->layout()->activate();
    QPixmap pm = self->grab(self->rect());
    self->resize(oldSize);
    return pm;
}

/* 导出 9 张独立柱状图：QCustomPlot 离屏渲染，顺序与 UI 排布一致（[维度][数据源]）：
 * [频率,带宽,SF] × [扫描,重点,控守] */
QList<QPixmap> ChartGridWidget::exportIndividualPlots(const QSize &size) const
{
    QList<QPixmap> out;
    out.reserve(9);
    for (int dim = 0; dim < 3; ++dim) {
        for (int src = 0; src < 3; ++src) {
            out.append(m_plots[dim][src]->toPixmap(size.width(), size.height()));
        }
    }
    return out;
}