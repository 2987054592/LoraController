#include "scandetectpage.h"
#include "ui_scandetectpage.h"

#include "ctable.h"
#include "lorascanmodel.h"
#include "appservice.h"

#include <QDateTime>

ScanDetectPage::ScanDetectPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ScanDetectPage)
    , m_scanModel(new lorascanmodel(this))
{
    ui->setupUi(this);
    InitPagehelper();
    InitUi();
    ui->scanTable->bindModel(m_scanModel);
    // 列宽由 CTable 按内容自动算，这里只声明时间列（按完整时间戳兜宽）
    ui->scanTable->setTimeColumns({ lorascanmodel::FirstCaptureColumn,
                                    lorascanmodel::FinallyCaptureColumn });
    ui->scanTable->setOperations({
        { commonoperation::Detail, "详情" },
        { commonoperation::Delete, "删除" },
    }, lorascanmodel::OperationColumn);

    connect(ui->scanTable, &CTable::operationClicked,
            this, &ScanDetectPage::operationClicked);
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
    // 允许重复注入：先断旧的，避免同一命中被加两次
    if (m_appService) {
        disconnect(m_appService, &AppService::hitReceived,
                   this, &ScanDetectPage::onHitReceived);
        disconnect(m_appService, &AppService::sessionChanged, this, nullptr);
    }

    m_appService = service;
    if (!m_appService) {
        return;
    }

    // 固件命中上报（AppService 已把协议结构转成 HitSummary）
    connect(m_appService, &AppService::hitReceived,
            this, &ScanDetectPage::onHitReceived);

    // 新会话开始（任一入口启动模板都会走到这里）→ 清掉上一轮结果，
    // 否则"首次捕获"会沿用上一轮的旧时间戳
    connect(m_appService, &AppService::sessionChanged, this,
            [this](qint64, bool active) {
                if (active) {
                    m_scanModel->clearScans();
                }
            });
}

/* 命中上报 → 扫描结果表：一条命中一行，同频同 SF 合并到已有行 */
void ScanDetectPage::onHitReceived(const HitSummary &hit)
{
    scanStruct info;
    info.freq_hz = hit.freqHz;
    info.sf = hit.sf;
    info.level = hit.level;         // 电平：直接取下位机上报的 RSSI，在 AppService 里填好
    info.capture_count = 1;         // 合并时由模型累加
    info.key_monitoring = 0;        // 重点标记由用户操作决定，上报不置位

    const quint64 now = quint64(QDateTime::currentMSecsSinceEpoch());
    info.first_capture_time = now;      // 新行即首次捕获时刻
    info.finally_capture_time = now;    // 合并时由模型刷新为最新时刻

    const int before = m_scanModel->scanCount();
    m_scanModel->applyScan(info);

    // 只有真的新增了行才滚到底：合并老行时不该打断用户当前浏览位置
    if (m_scanModel->scanCount() != before) {
        ui->scanTable->scrollToBottom();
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