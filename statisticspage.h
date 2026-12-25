#ifndef STATISTICSPAGE_H
#define STATISTICSPAGE_H

#include <QList>
#include <QPointer>
#include <QWidget>

#include "dataservice.h"

class DataService;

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
    // 异步查询回调：token 与当前代际不符的过期结果直接丢弃（防快速切筛选覆盖）
    void onChartsDataReady(const HistoryPageResult &result, quint64 token);

private:
    Ui::StatisticsPage *ui;
    DataService *m_service = nullptr;
    QList<qint64> m_taskIds;
    quint64 m_queryGen = 0;            // 代际令牌：每次发起查询自增，防过期结果覆盖
};

#endif // STATISTICSPAGE_H