#include "globalconfig.h"
#include "keymonitorpage.h"
#include "ui_keymonitorpage.h"

#include "appservice.h"
#include "ctable.h"
#include "dataservice.h"
#include "keymonitormodel.h"
#include "pagehelper.h"
#include "templateservice.h"
#include "templatemonitorhistorydetaildialog.h"

#include <QDateTime>

KeyMonitorPage::KeyMonitorPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::KeyMonitorPage)
    , m_model(new keymonitormodel(this))
{
    ui->setupUi(this);
    initTable();
    initPageHelper();
    ui->splitter->setStretchFactor(0, 1);   // 表格吃掉剩余空间
    ui->splitter->setStretchFactor(1, 0);   // 分页条保持固有高度
    ui->splitter->setCollapsible(0, false);
    ui->splitter->setCollapsible(1, false);
}

KeyMonitorPage::~KeyMonitorPage()
{
    delete ui;
}

void KeyMonitorPage::initTable()
{
    ui->tableView->bindModel(m_model);

    // 操作列只有一个动作：查看详情（弹窗展示该信号逐次命中明细）
    ui->tableView->setOperations({
        { commonoperation::Detail, QStringLiteral("详情") },
    }, keymonitormodel::OperationColumn);

    connect(ui->tableView, &CTable::operationClicked,
            this, &KeyMonitorPage::onOperationClicked);

    // 列宽由 CTable 按内容自动算，这里只声明时间列（按完整时间戳兜宽）
    ui->tableView->setTimeColumns({ keymonitormodel::FirstCaptureColumn,
                                    keymonitormodel::LastCaptureColumn });
}

void KeyMonitorPage::initPageHelper()
{
    ui->widget->setComboxItem(QStringLiteral("10/页"), 10);
    ui->widget->setComboxItem(QStringLiteral("20/页"), 20);
    ui->widget->setComboxItem(QStringLiteral("50/页"), 50);
    ui->widget->setComboxItem(QStringLiteral("100/页"), 100);
    ui->widget->setPageRange(1, 1);

    connect(ui->widget, &pagehelper::pageSizeChanged, this, [this](int size) {
        m_model->setPageSize(size);
        updatePager();
    });
    connect(ui->widget, &pagehelper::preVPageRequested, this, [this]() {
        m_model->setPage(m_model->page() - 1);
        updatePager();
    });
    connect(ui->widget, &pagehelper::nextPageRequested, this, [this]() {
        m_model->setPage(m_model->page() + 1);
        updatePager();
    });
    connect(ui->widget, &pagehelper::pageJumpRequested, this, [this](int page) {
        m_model->setPage(page);
        updatePager();
    });
}

void KeyMonitorPage::updatePager()
{
    ui->widget->setPageRange(m_model->page(), m_model->pageCount());
}

void KeyMonitorPage::setAppService(AppService *service)
{
    if (m_appService) {
        disconnect(m_appService, &AppService::hitReceived,
                   this, &KeyMonitorPage::onHitReceived);
        disconnect(m_appService, &AppService::sessionChanged, this, nullptr);
    }

    m_appService = service;
    if (!m_appService) {
        return;
    }

    connect(m_appService, &AppService::hitReceived,
            this, &KeyMonitorPage::onHitReceived);

    // 新模板会话开场：同步字取一次模板值，列表从空开始（上一场的信号不该留在这一场）。
    // 从本页直接起控守时 TaskManager 会开一个 templateId<0 的临时会话，这种不清列表，
    // 否则用户点完"控守采集"表格就被清空了
    connect(m_appService, &AppService::sessionChanged, this,
            [this](qint64, bool active) {
        if (!active) {
            return;
        }
        if (m_appService->currentTemplateId() > 0) {
            refreshSyncWord();
            reload();
        }
    });
}

void KeyMonitorPage::setDataService(DataService *service)
{
    m_dataService = service;
    refreshSyncWord();
}

keymonitormodel *KeyMonitorPage::model() const
{
    return m_model;
}

void KeyMonitorPage::reload()
{
    m_model->clearRows();
    updatePager();
}

/* 同步字是模板级信息（命中帧不带），网络列也由它推导，所以会话开场时取一次 */
void KeyMonitorPage::refreshSyncWord()
{
    m_syncWord = GlobalConfig::kDefaultSyncWord;                // 取不到就退回公网惯例值
    if (!m_appService || !m_dataService) {
        return;
    }
    const qint64 templateId = m_appService->currentTemplateId();
    if (templateId <= 0) {
        return;
    }
    TemplateInfo info;
    if (m_dataService->loadTemplate(templateId, info)) {
        m_syncWord = info.syncWord;
    }
}

/* 按命中帧来源阶段分流：本页只收 MONITOR（phase=2）的命中 */
void KeyMonitorPage::onHitReceived(const HitSummary &hit)
{
    if (hit.phase != 2) {
        return;
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const quint64 now = quint64(nowMs);

    keyMonitorRow row;
    row.freq_hz = hit.freqHz;
    row.bw = hit.bw;
    row.sf = hit.sf;
    row.level = hit.level;
    row.first_capture_time = now;       // 合并时模型只保留第一次的值
    row.finally_capture_time = now;
    row.frame_cnt = hit.frameCnt;
    row.sync_word = m_syncWord;
    row.header = (hit.header != 0);
    row.cr = hit.cr;
    row.ldro = hit.ldro;
    row.crc = hit.crc;
    row.iq = hit.iq;
    row.data_len = hit.dataLen;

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

    m_model->applyHit(row, detail);
    updatePager();
    if (m_detailDialog && m_detailDialog->matchesKey(row.freq_hz, row.bw, row.sf)) {
        m_detailDialog->appendDetail(detail);
    }
}

void KeyMonitorPage::onOperationClicked(int row, const commonoperation &operation)
{
    if (operation.action() == commonoperation::Detail) {
        showDetail(row);
    }
}

/* 详情：把主表一行的逐次命中明细（子表）交给统一详情弹窗展示 */
void KeyMonitorPage::showDetail(int row)
{
    const std::optional<keyMonitorRow> record = m_model->rowAt(row);
    if (!record.has_value()) {
        return;
    }

    monitorHistoryRow main;
    main.freq_hz = record->freq_hz;
    main.bw = record->bw;
    main.sf = record->sf;
    for (const HitDetailRow &d : record->details) {
        ++main.capture_count;
    }
    auto *dialog = new TemplateMonitorHistoryDetailDialog(main, record->details, this);
    m_detailDialog = dialog;
    dialog->exec();
    m_detailDialog = nullptr;
    delete dialog;
}