#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "navwidget.h"

#include <QTimer>

#include "commonoperation.h"
#include <qDebug>
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    initUi();

    showFullScreen();

    QTimer::singleShot(0, this, [this]() {
        int h = ui->centralwidget->height();
        ui->splitter->setSizes({h * 9 / 10, h / 10});
    });
}

MainWindow::~MainWindow()
{
    delete ui;
}
void MainWindow::initUi() {
    //初始化UI
    // stackedWidget 占 90%，导航条占 10%（索引 0 是 stackedWidget，索引 1 是导航条）
    ui->splitter->setStretchFactor(0, 9);   // stackedWidget 拉伸因子 9
    ui->splitter->setStretchFactor(1, 1);   // 导航条拉伸因子 1
    // 不允许把窗格拖小/拖没，保证比例稳定
    ui->splitter->setCollapsible(0, false);
    ui->splitter->setCollapsible(1, false);

    // 底部导航条只发“页面索引”信号，页面切换统一在这里处理
    connect(ui->navWidget, &NavWidget::pageRequested, this, [this](int index) {
        ui->stackedWidget->setCurrentIndex(index);
    });
    connect(ui->page_7,&ScanPage::operationClicked,this,[this](int row,const commonoperation &operation){
        switch(operation.action()){
        case commonoperation::Detail: {
            // 显示详情
            qDebug() << "显示详情";
            break;
        }
        case commonoperation::Edit :{
            // 编辑
            qDebug() << "编辑";
            break;
        }
        default:
            break;
        }


    });
}