#include "scandetectpage.h"
#include "ui_scandetectpage.h"

#include "ctable.h"
#include "lorascanmodel.h"

ScanDetectPage::ScanDetectPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ScanDetectPage)
    , m_scanModel(new lorascanmodel(this))
{
    ui->setupUi(this);
    InitPagehelper();
    ui->scanTable->bindModel(m_scanModel);
    ui->scanTable->setOperations({
        { commonoperation::Detail, "详情" },
        { commonoperation::Delete, "删除" },
    }, lorascanmodel::OperationColumn);

    connect(ui->scanTable, &CTable::operationClicked,
            this, &ScanDetectPage::operationClicked);

    // ── 演示/测试数据（后续由通信模块写入真实数据时删除）──
    scanStruct s;
    s.hz = 915;
    s.sf = 7;
    s.level = 60;
    s.capture_count = 3;
    s.first_capture_time = 10000;
    s.finally_capture_time = 100000;
    s.key_monitoring = 1;
    m_scanModel->addScan(s);

    s.hz = 920;
    s.sf = 5;
    s.level = 80;
    s.capture_count = 5;
    s.key_monitoring = 0;
    s.first_capture_time = 50000;
    s.finally_capture_time = 500000;
    m_scanModel->addScan(s);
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

void ScanDetectPage::InitPagehelper() {
    ui->widget->setComboxItem("10/页", 10);
    ui->widget->setComboxItem("20/页", 20);
    ui->widget->setComboxItem("50/页", 50);
    ui->widget->setComboxItem("100/页", 100);
}
