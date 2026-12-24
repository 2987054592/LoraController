#ifndef REPORTPAGE_H
#define REPORTPAGE_H

#include <QWidget>

QT_BEGIN_NAMESPACE
namespace Ui {
class ReportPage;
}
QT_END_NAMESPACE

class ReportPage : public QWidget
{
    Q_OBJECT
public:
    explicit ReportPage(QWidget *parent = nullptr);
    ~ReportPage() override;

private:
    Ui::ReportPage *ui;
};

#endif // REPORTPAGE_H