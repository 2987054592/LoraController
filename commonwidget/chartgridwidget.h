#ifndef CHARTGRIDWIDGET_H
#define CHARTGRIDWIDGET_H

#include <QList>
#include <QSize>
#include <QPixmap>
#include <QWidget>

#include "loracommonstruct.h"

class QCustomPlot;
class QMouseEvent;

QT_BEGIN_NAMESPACE
namespace Ui {
class ChartGridWidget;
}
QT_END_NAMESPACE

// 可复用的 3×3 分布柱状图组件：
// 行 = 维度（频率 / 带宽 / SF），列 = 数据源（0=扫描 1=重点监测 2=控守）。
// 对外只需调用 setData() 传入历史行集，内部完成分类、聚合与绘制（含悬停 tooltip）。
class ChartGridWidget : public QWidget
{
    Q_OBJECT
public:
    explicit ChartGridWidget(QWidget *parent = nullptr);
    ~ChartGridWidget() override;

    void setData(const QList<MonitorHistoryRow> &rows);
    void clear();

    // 图表底色：统计页用黑底，报告导出/预览用白底（同时同步轴与网格配色）
    void setDarkBackground(bool dark);

    // 导出取图接口（ReportPage 预览/导出共用）：
    // exportGridPixmap      —— 整组件（3×3 九图 + 各图标题）合成为一张总览图
    // exportIndividualPlots —— 按 UI 排布顺序（[维度][数据源]）输出 9 张独立柱状图
    QPixmap exportGridPixmap(const QSize &size = QSize(1800, 1500)) const;
    QList<QPixmap> exportIndividualPlots(const QSize &size = QSize(600, 450)) const;

private:
    void connectChartSignals();
    void showBarTooltip(QCustomPlot *plot, QMouseEvent *event);
    void drawCharts();
    void drawEmpty();

private:
    Ui::ChartGridWidget *ui;
    QCustomPlot *m_plots[3][3] = {};   // [维度][数据源]：维度 0=频率 1=带宽 2=SF
    QList<MonitorHistoryRow> m_rows;
};

#endif // CHARTGRIDWIDGET_H