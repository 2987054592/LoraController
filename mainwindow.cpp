#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "navwidget.h"
#include "scanpage.h"

#include "commonoperation.h"
#include <qDebug>

#include "appservice.h"

MainWindow::MainWindow(AppService *appService, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_appService(appService)
{
    ui->setupUi(this);
    initUi();
    initTcp();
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

    // 页面只拿 AppService，由 MainWindow 统一注入
    ui->page_7->setAppService(m_appService);
}

void MainWindow::initTcp() {
    if (!m_appService) {
        return;
    }

    // 设备上线/离线/握手绑定：UI 只做状态呈现。
    // 握手查询(DEV_INFO_REQ)由协议层收到上线事件后自动下发, UI 不重复发协议命令
    connect(m_appService, &AppService::deviceConnected, this, [](const loraDeviceStruct &dev) {
        qDebug() << "设备上线, 临时ID:" << dev.id;
    });
    connect(m_appService, &AppService::deviceDisconnected, this, [](const loraDeviceStruct &dev) {
        qDebug() << "设备离线, ID:" << dev.id;
    });
    connect(m_appService, &AppService::deviceBound, this, [](const loraDeviceStruct &, const loraDeviceStruct &newDev) {
        qDebug() << "设备握手完成, 真实ID:" << newDev.id;
    });
}