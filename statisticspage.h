#ifndef STATISTICSPAGE_H
#define STATISTICSPAGE_H

#include <QWidget>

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

private:
    Ui::StatisticsPage *ui;
};

#endif // STATISTICSPAGE_H