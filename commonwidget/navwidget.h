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

    // 设置当前页对应的导航按钮为选中态（蓝底），其余为未选中（灰底）
    void setCurrentPage(int index);

signals:
    void pageRequested(int index);   // 0=信号检测 1=历史数据 2=统计数据 3=任务报告

private:
    Ui::NavWidget *ui;
};

#endif // NAVWIDGET_H