#include "scanpage.h"
#include "ui_scanpage.h"

#include "scandetectpage.h"
#include "keymonitorpage.h"
#include "guardcapturepage.h"

ScanPage::ScanPage(QWidget *parent)
    : QTabWidget(parent)
    , ui(new Ui::ScanPage)
{
    ui->setupUi(this);

    // 页签业务信号向上转发：ScanPage 只做“承上启下”的容器
    connect(ui->scanDetectTab, &ScanDetectPage::operationClicked,
            this, &ScanPage::operationClicked);
}

ScanPage::~ScanPage()
{
    delete ui;
}

void ScanPage::setAppService(AppService *service)
{
    ui->scanDetectTab->setAppService(service);
}

void ScanPage::setDataService(DataService *service)
{
    ui->scanDetectTab->setDataService(service);
}

void ScanPage::addScan(const scanStruct &info) { ui->scanDetectTab->addScan(info); }
void ScanPage::removeScanAt(int row)          { ui->scanDetectTab->removeScanAt(row); }
int ScanPage::scanCount() const               { return ui->scanDetectTab->scanCount(); }
std::optional<scanStruct> ScanPage::scanAt(int row) const {
    return ui->scanDetectTab->scanAt(row);
}