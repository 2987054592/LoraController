#include "scandetectpage.h"
#include "ui_scandetectpage.h"

#include "ctable.h"
#include "lorascanmodel.h"
#include "appservice.h"

#include <QDebug>
ScanDetectPage::ScanDetectPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ScanDetectPage)
    , m_scanModel(new lorascanmodel(this))
{
    ui->setupUi(this);
    InitPagehelper();
    InitUi();
    ui->scanTable->bindModel(m_scanModel);
    ui->scanTable->setOperations({
        { commonoperation::Detail, "详情" },
        { commonoperation::Delete, "删除" },
    }, lorascanmodel::OperationColumn);

    connect(ui->scanTable, &CTable::operationClicked,
            this, &ScanDetectPage::operationClicked);

    // 查看设备状态按钮 → 查第一个在线设备（主动查询, 不绑 ID）
    connect(ui->pushButton_2, &QPushButton::clicked,
            this, &ScanDetectPage::onQueryDeviceInfoClicked);
}

ScanDetectPage::~ScanDetectPage()
{
    delete ui;
}

void ScanDetectPage::addScan(const scanStruct &info) { m_scanModel->addScan(info); }
void ScanDetectPage::removeScanAt(int row)          { m_scanModel->removeScanAt(row); }
int ScanDetectPage::scanCount() const               { return m_scanModel->scanCount(); }
std::optional<scanStruct> ScanDetectPage::scanAt(int row) const {
    return m_scanModel->scanAt(row);
}
lorascanmodel *ScanDetectPage::scanModel() const    { return m_scanModel; }

void ScanDetectPage::setAppService(AppService *service)
{
    m_appService = service;
}

/* 查看设备状态：对全部在线设备逐一发起设备信息查询（每台带独立回调） */
void ScanDetectPage::onQueryDeviceInfoClicked()
{
    if (!m_appService) {
        return;
    }

    const QList<loraDeviceStruct> devs = m_appService->devices();
    if (devs.isEmpty()) {
        qDebug() << "[ScanDetectPage] 没有在线设备";
        return;
    }

    for (const loraDeviceStruct &dev : devs) {
        m_appService->queryDeviceInfo(dev,
            [this, dev](const Result<loraDeviceInfo> &r) {
                if (!r.isOk) {
                    qDebug() << "[ScanDetectPage] 设备" << dev.id << "查询失败, err:" << r.errorCode;
                    return;
                }
                const char *ver = r.data.fwVersion;
                const int verLen = qstrnlen(ver, sizeof(r.data.fwVersion));   // 截到第一个 '\0', 不越界
                qDebug() << "[ScanDetectPage] 设备" << dev.id
                         << " MCU_ID=" << r.data.mcuId
                         << " 固件版本=" << QString::fromLocal8Bit(ver, verLen);
            });
    }
}

void ScanDetectPage::InitPagehelper() {
    ui->widget->setComboxItem("10/页", 10);
    ui->widget->setComboxItem("20/页", 20);
    ui->widget->setComboxItem("50/页", 50);
    ui->widget->setComboxItem("100/页", 100);
}
void ScanDetectPage::InitUi() {
    // 垂直 splitter：扫描表格填满剩余空间，分页条按内容高度固定、不参与拉伸
    ui->splitter->setStretchFactor(0, 1);   // scanTable 吃掉所有可伸缩空间
    ui->splitter->setStretchFactor(1, 0);   // pagehelper 保持固有高度
    // 不允许把窗格拖小/拖没，保证比例稳定
    ui->splitter->setCollapsible(0, false);
    ui->splitter->setCollapsible(1, false);
}