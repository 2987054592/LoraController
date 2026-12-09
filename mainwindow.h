#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>

class AppService;

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(AppService *appService, QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    Ui::MainWindow *ui;
    AppService *m_appService = nullptr;

    void initUi();
    void initTcp();

};
#endif // MAINWINDOW_H