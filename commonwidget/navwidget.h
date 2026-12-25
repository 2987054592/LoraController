#ifndef NAVWIDGET_H
#define NAVWIDGET_H

#include <QWidget>

QT_BEGIN_NAMESPACE
namespace Ui {
class NavWidget;
}
QT_END_NAMESPACE

// 底部导航条：信号检测 / 历史数据 / 统计数据 / 任务报告
class NavWidget : public QWidget
{
    Q_OBJECT
public:
    explicit NavWidget(QWidget *parent = nullptr);
    ~NavWidget() override;

signals:
    void pageRequested(int index);   // 0=信号检测 1=历史数据 2=统计数据 3=任务报告

private:
    Ui::NavWidget *ui;
};

#endif // NAVWIDGET_H