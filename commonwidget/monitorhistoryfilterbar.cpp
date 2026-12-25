#include "monitorhistoryfilterbar.h"
#include "ui_monitorhistoryfilterbar.h"

MonitorHistoryFilterBar::MonitorHistoryFilterBar(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::MonitorHistoryFilterBar)
{
    ui->setupUi(this);
    setAttribute(Qt::WA_StyledBackground, true);

    // 数据类型：includeScan=false 时只有"全部/重点监测/控守"，调用方按需 setIncludeScan(true)

    ui->comboBox_2->addItem(QStringLiteral("全部"), 0);
    ui->comboBox_2->addItem(QStringLiteral("433MHz"), 1);
    ui->comboBox_2->addItem(QStringLiteral("868MHz"), 2);

    ui->comboBox_3->addItem(QStringLiteral("全部"), 0);
    ui->comboBox_3->addItem(QStringLiteral("125K"), 4);
    ui->comboBox_3->addItem(QStringLiteral("250K"), 5);
    ui->comboBox_3->addItem(QStringLiteral("500K"), 6);

    ui->comboBox_4->addItem(QStringLiteral("全部"), 0);
    for (int sf = 6; sf <= 12; ++sf) {
        ui->comboBox_4->addItem(QString::number(sf), sf);
    }

    setIncludeScan(false);

    connect(ui->pushButton, &QPushButton::clicked,
            this, &MonitorHistoryFilterBar::filterApplied);
    connect(ui->pushButton_2, &QPushButton::clicked,
            this, [this]() {
        reset();
        emit filterReset();
    });
}

MonitorHistoryFilterBar::~MonitorHistoryFilterBar()
{
    delete ui;
}

void MonitorHistoryFilterBar::setIncludeScan(bool include)
{
    if (m_includeScan == include) {
        return;
    }
    m_includeScan = include;
    // 重建"数据类型"下拉：include 时在"全部"后插"扫描"
    ui->comboBox->clear();
    ui->comboBox->addItem(QStringLiteral("全部"), -1);
    if (m_includeScan) {
        ui->comboBox->addItem(QStringLiteral("扫描"), 0);
    }
    ui->comboBox->addItem(QStringLiteral("重点监测"), 1);
    ui->comboBox->addItem(QStringLiteral("控守"), 2);
    ui->comboBox->setCurrentIndex(0);
}

bool MonitorHistoryFilterBar::includeScan() const
{
    return m_includeScan;
}

MonitorHistoryFilter MonitorHistoryFilterBar::filter() const
{
    MonitorHistoryFilter f;
    f.dataType    = ui->comboBox->currentData().toInt();
    f.freqBand    = ui->comboBox_2->currentData().toInt();
    f.bw          = ui->comboBox_3->currentData().toInt();
    f.sf          = ui->comboBox_4->currentData().toInt();
    f.includeScan = m_includeScan;
    return f;
}

void MonitorHistoryFilterBar::reset()
{
    ui->comboBox->setCurrentIndex(0);
    ui->comboBox_2->setCurrentIndex(0);
    ui->comboBox_3->setCurrentIndex(0);
    ui->comboBox_4->setCurrentIndex(0);
}