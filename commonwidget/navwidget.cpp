#include "navwidget.h"
#include "ui_navwidget.h"

#include <QToolButton>

NavWidget::NavWidget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::NavWidget)
{
    ui->setupUi(this);

    connect(ui->signalScanBtn, &QToolButton::clicked, this, [this]() { emit pageRequested(0); }); //扫描检测
    connect(ui->historyBtn, &QToolButton::clicked, this, [this]() { emit pageRequested(1); }); //历史记录
    connect(ui->statisticBtn, &QToolButton::clicked, this, [this]() { emit pageRequested(2); }); //统计分析
    connect(ui->taskReportBtn, &QToolButton::clicked, this, [this]() { emit pageRequested(3); }); //任务报告
}

NavWidget::~NavWidget()
{
    delete ui;
}