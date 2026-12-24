#ifndef STATISTICSPAGE_H
#define STATISTICSPAGE_H

#include <QList>
#include <QWidget>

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

private:
    Ui::StatisticsPage *ui;
    DataService *m_service = nullptr;
    QList<qint64> m_taskIds;
};

#endif // STATISTICSPAGE_H