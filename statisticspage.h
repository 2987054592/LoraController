#ifndef STATISTICSPAGE_H
#define STATISTICSPAGE_H

#include <QList>
#include <QWidget>

class DataService;
class QCustomPlot;
class QMouseEvent;

QT_BEGIN_NAMESPACE
namespace Ui {
class StatisticsPage;
}
QT_END_NAMESPACE

class StatisticsPage : public QWidget
{
    Q_OBJECT
public:
    explicit StatisticsPage(QWidget *parent = nullptr);
    ~StatisticsPage() override;

    void setDataService(DataService *service);

private:
    void onTasksChecked(const QList<qint64> &taskIds);
    void refreshCharts();
    // 鼠标悬停柱子时显示 tooltip：第一行 x 值，第二行 y 值
    void showBarTooltip(QCustomPlot *plot, QMouseEvent *event);
    void connectChartSignals();

private:
    Ui::StatisticsPage *ui;
    DataService *m_service = nullptr;
    QList<qint64> m_taskIds;
};

#endif // STATISTICSPAGE_H