#ifndef GUARDCAPTUREPAGE_H
#define GUARDCAPTUREPAGE_H

#include <QWidget>

QT_BEGIN_NAMESPACE
namespace Ui {
class GuardCapturePage;
}
QT_END_NAMESPACE

// 控守采集页签（待实现）
class GuardCapturePage : public QWidget
{
    Q_OBJECT
public:
    explicit GuardCapturePage(QWidget *parent = nullptr);
    ~GuardCapturePage() override;

private:
    Ui::GuardCapturePage *ui;
};

#endif // GUARDCAPTUREPAGE_H