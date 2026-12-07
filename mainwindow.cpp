#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QTimer>
#include <QToolButton>
#include <QTabBar>
#include <QString>
#include <QSizePolicy>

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
void MainWindow::init_view_model(){
    scan_model = new lorascanmodel(this);
    ui->scantable->bindModel(scan_model);

    ui->scantable->setOperations({
        { commonoperation::Detail, "详情" },
        { commonoperation::Delete, "删除" },
    }, lorascanmodel::OperationColumn);

    LoraCommonStruct s;
    s.hz = 915;
    s.sf = 7;
    s.level = 60;
    s.capture_count = 3;
    s.first_capture_time = 10000;
    s.finally_capture_time = 100000;
    s.key_monitoring = 1;
    scan_model->addScan(s);

    s.hz = 920;
    s.sf = 5;
    s.level = 80;
    s.capture_count = 5;
    s.key_monitoring = 0;
    s.first_capture_time = 50000;
    s.finally_capture_time = 500000;
    scan_model->addScan(s);
}
void MainWindow::initUi() {
    //初始化UI
    // stackedWidget 占 90%，widget 占 10%（索引 0 是 stackedWidget，索引 1 是 widget）
    ui->splitter->setStretchFactor(0, 9);   // stackedWidget 拉伸因子 9
    ui->splitter->setStretchFactor(1, 1);   // widget 拉伸因子 1
    // 不允许把窗格拖小/拖没，保证比例稳定
    ui->splitter->setCollapsible(0, false);
    ui->splitter->setCollapsible(1, false);

    // 按钮大小策略统一用代码控制（.ui 只负责布局；样式已抽到 style.qss）
    QList<QToolButton*> buttons = {
        ui->signsacnButton,
        ui->historedataButton,
        ui->statistcButton,
        ui->taskreportButton
    };
    for (QToolButton *btn : buttons) {
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    connect(ui->signsacnButton,&QToolButton::clicked,this,[this](){
        ui->stackedWidget->setCurrentIndex(0);
    });
    connect(ui->historedataButton,&QToolButton::clicked,this,[this](){
        ui->stackedWidget->setCurrentIndex(1);
    });
    connect(ui->statistcButton,&QToolButton::clicked,this,[this](){
        ui->stackedWidget->setCurrentIndex(2);
    });
    connect(ui->taskreportButton,&QToolButton::clicked,this,[this]() {
        ui->stackedWidget->setCurrentIndex(3);
    });

    init_view_model();


}