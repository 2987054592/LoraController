#include "scandetectpage.h"
#include "ui_scandetectpage.h"

#include "ctable.h"
#include "lorascanmodel.h"
#include "pagehelper.h"
#include "appservice.h"
#include "templatemonitorhistorydetaildialog.h"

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
    // 操作列只有"详情"：点击弹窗展示该信号逐次命中明细（子表）
    ui->scanTable->setOperations({
        { commonoperation::Detail, "详情" },
    }, lorascanmodel::OperationColumn);

    connect(ui->scanTable, &CTable::operationClicked,
            this, [this](int row, const commonoperation &operation) {
        if (operation.action() == commonoperation::Detail) {
            showDetail(row);
        }
        emit operationClicked(row, operation);
    });
}

ScanDetectPage::~ScanDetectPage()
{
    delete ui;
}

void ScanDetectPage::addScan(const scanStruct &info) { m_scanModel->addScan(info); updatePager(); }
void ScanDetectPage::removeScanAt(int row)          { m_scanModel->removeScanAt(row); updatePager(); }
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
                    updatePager();
                }
            });
}

/* 命中上报 → 扫描结果主表：同频同带宽同 SF 合并为一行信号，每次命中追加一条明细。
 * 快照字段只在 kind=1（RX 确认）时由模型刷新，kind=2 只刷新最后捕获并追加明细。 */
void ScanDetectPage::onHitReceived(const HitSummary &hit)
{
    // 按命中帧来源阶段分流（与落库路由一致）：本页只收 SCAN（phase=1）的命中，
    // 重点监测/控守阶段的命中归各自页签，避免控守会话的数据串到扫描页
    if (hit.phase != 1) {
        return;
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const quint64 now = quint64(nowMs);

    scanStruct info;
    info.freq_hz = hit.freqHz;
    info.bw = hit.bw;
    info.sf = hit.sf;
    info.level = hit.level;         // 电平：直接取下位机上报的 RSSI，在 AppService 里填好
    info.snr = hit.snr;
    info.cr = hit.cr;
    info.ldro = hit.ldro;
    info.crc = hit.crc;
    info.header = hit.header;
    info.iq = hit.iq;
    info.size = hit.dataLen;
    info.tag = hit.tag;
    info.frame_cnt = hit.frameCnt;
    info.first_capture_time = now;      // 新行即首次捕获时刻
    info.finally_capture_time = now;    // 合并时由模型刷新为最新时刻

    HitDetailRow detail;
    detail.deviceId = hit.id;
    detail.chip = hit.chip;
    detail.freqHz = hit.freqHz;
    detail.bw = hit.bw;
    detail.sf = hit.sf;
    detail.kind = hit.kind;
    detail.cr = hit.cr;
    detail.ldro = hit.ldro;
    detail.crc = hit.crc;
    detail.header = hit.header;
    detail.iq = hit.iq;
    detail.size = hit.dataLen;
    detail.rssi = hit.rssi;
    detail.snr = hit.snr;
    detail.tag = hit.tag;
    detail.frameCnt = hit.frameCnt;
    detail.payload = hit.payload;
    detail.capturedAtMs = nowMs;

    const int before = m_scanModel->scanCount();
    m_scanModel->applyScan(info, detail);
    updatePager();
    if (m_detailDialog && m_detailDialog->matchesKey(info.freq_hz, info.bw, info.sf)) {
        m_detailDialog->appendDetail(detail);
    }

    // 只有真的新增了行才滚到底：合并老行时不该打断用户当前浏览位置
    if (m_scanModel->scanCount() != before) {
        ui->scanTable->scrollToBottom();
    }
}

/* 详情：把主表一行的逐次命中明细（子表）交给统一详情弹窗展示 */
void ScanDetectPage::showDetail(int row)
{
    const std::optional<scanStruct> record = m_scanModel->scanAt(row);
    if (!record.has_value()) {
        return;
    }

    monitorHistoryRow main;
    main.freq_hz = record->freq_hz;
    main.bw = record->bw;
    main.sf = record->sf;
    for (const HitDetailRow &d : record->details) {
        if (d.kind == 2) {
            ++main.capture_count;
        }
    }
    auto *dialog = new TemplateMonitorHistoryDetailDialog(main, record->details, this);
    m_detailDialog = dialog;
    dialog->exec();
    m_detailDialog = nullptr;
    delete dialog;
}

void ScanDetectPage::InitPagehelper() {
    ui->widget->setComboxItem("10/页", 10);
    ui->widget->setComboxItem("20/页", 20);
    ui->widget->setComboxItem("50/页", 50);
    ui->widget->setComboxItem("100/页", 100);
    ui->widget->setPageRange(1, 1);

    connect(ui->widget, &pagehelper::pageSizeChanged, this, [this](int size) {
        m_scanModel->setPageSize(size);
        updatePager();
    });
    connect(ui->widget, &pagehelper::preVPageRequested, this, [this]() {
        m_scanModel->setPage(m_scanModel->page() - 1);
        updatePager();
    });
    connect(ui->widget, &pagehelper::nextPageRequested, this, [this]() {
        m_scanModel->setPage(m_scanModel->page() + 1);
        updatePager();
    });
    connect(ui->widget, &pagehelper::pageJumpRequested, this, [this](int page) {
        m_scanModel->setPage(page);
        updatePager();
    });
}

void ScanDetectPage::updatePager() {
    ui->widget->setPageRange(m_scanModel->page(), m_scanModel->pageCount());
}
void ScanDetectPage::InitUi() {
    // 垂直 splitter：扫描表格填满剩余空间，分页条按内容高度固定、不参与拉伸
    ui->splitter->setStretchFactor(0, 1);   // scanTable 吃掉所有可伸缩空间
    ui->splitter->setStretchFactor(1, 0);   // pagehelper 保持固有高度
    // 不允许把窗格拖小/拖没，保证比例稳定
    ui->splitter->setCollapsible(0, false);
    ui->splitter->setCollapsible(1, false);
}