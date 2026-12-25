#include "navwidget.h"
#include "ui_navwidget.h"

#include <QToolButton>
#include <QVector>

NavWidget::NavWidget(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::NavWidget)
{
    ui->setupUi(this);

    // 四个按钮设为可勾选，QSS 用 :checked 区分选中蓝底 / 未选中灰底
    for (QToolButton *btn : { ui->signalScanBtn, ui->historyBtn,
                              ui->statisticBtn, ui->taskReportBtn }) {
        btn->setCheckable(true);
        btn->setAutoExclusive(true);
    }
    ui->signalScanBtn->setChecked(true);

    connect(ui->signalScanBtn, &QToolButton::clicked, this, [this]() { emit pageRequested(0); }); //扫描检测
    connect(ui->historyBtn, &QToolButton::clicked, this, [this]() { emit pageRequested(1); }); //历史记录
    connect(ui->statisticBtn, &QToolButton::clicked, this, [this]() { emit pageRequested(2); }); //统计分析
    connect(ui->taskReportBtn, &QToolButton::clicked, this, [this]() { emit pageRequested(3); }); //任务报告
}

void NavWidget::setCurrentPage(int index)
{
    const QVector<QToolButton *> buttons = { ui->signalScanBtn, ui->historyBtn,
                                             ui->statisticBtn, ui->taskReportBtn };
    for (int i = 0; i < buttons.size(); ++i) {
        buttons.at(i)->setChecked(i == index);
    }
}

NavWidget::~NavWidget()
{
    delete ui;
}