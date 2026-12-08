#ifndef KEYMONITORPAGE_H
#define KEYMONITORPAGE_H

#include <QWidget>

QT_BEGIN_NAMESPACE
namespace Ui {
class KeyMonitorPage;
}
QT_END_NAMESPACE

// 重点检测页签（待实现）
class KeyMonitorPage : public QWidget
{
    Q_OBJECT
public:
    explicit KeyMonitorPage(QWidget *parent = nullptr);
    ~KeyMonitorPage() override;

private:
    Ui::KeyMonitorPage *ui;
};

#endif // KEYMONITORPAGE_H