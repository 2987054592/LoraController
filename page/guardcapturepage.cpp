#include "globalconfig.h"
#include "guardcapturepage.h"
#include "ui_guardcapturepage.h"

#include "appservice.h"
#include "ctable.h"
#include "dataservice.h"
#include "keymonitormodel.h"
#include "pagehelper.h"
#include "templateservice.h"
#include "templatemonitorhistorydetaildialog.h"

#include <QDateTime>

GuardCapturePage::GuardCapturePage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::GuardCapturePage)
    , m_model(new keymonitormodel(this))
{
    ui->setupUi(this);
    initTable();
    initPageHelper();
    ui->splitter->setStretchFactor(0, 1);
    ui->splitter->setStretchFactor(1, 0);
    ui->splitter->setCollapsible(0, false);
    ui->splitter->setCollapsible(1, false);
}

GuardCapturePage::~GuardCapturePage()
{
    delete ui;
}

void GuardCapturePage::initTable()
{
    ui->tableView->bindModel(m_model);

    ui->tableView->setOperations({
        { commonoperation::Detail, QStringLiteral("详情") },
    }, keymonitormodel::OperationColumn);

    connect(ui->tableView, &CTable::operationClicked,
            this, &GuardCapturePage::onOperationClicked);

    ui->tableView->setTimeColumns({ keymonitormodel::FirstCaptureColumn,
                                    keymonitormodel::LastCaptureColumn });
}

void GuardCapturePage::initPageHelper()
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

void GuardCapturePage::updatePager()
{
    ui->widget->setPageRange(m_model->page(), m_model->pageCount());
}

void GuardCapturePage::setAppService(AppService *service)
{
    if (m_appService) {
        disconnect(m_appService, &AppService::hitReceived,
                   this, &GuardCapturePage::onHitReceived);
        disconnect(m_appService, &AppService::sessionChanged, this, nullptr);
    }

    m_appService = service;
    if (!m_appService) {
        return;
    }

    connect(m_appService, &AppService::hitReceived,
            this, &GuardCapturePage::onHitReceived);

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

void GuardCapturePage::setDataService(DataService *service)
{
    m_dataService = service;
    refreshSyncWord();
}

keymonitormodel *GuardCapturePage::model() const
{
    return m_model;
}

void GuardCapturePage::reload()
{
    m_model->clearRows();
    updatePager();
}

void GuardCapturePage::refreshSyncWord()
{
    m_syncWord = GlobalConfig::kDefaultSyncWord;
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

/* 按命中帧来源阶段分流：本页只收 GUARD（phase=3）的命中 */
void GuardCapturePage::onHitReceived(const HitSummary &hit)
{
    if (hit.phase != 3) {
        return;
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const quint64 now = quint64(nowMs);

    keyMonitorRow row;
    row.freq_hz = hit.freqHz;
    row.bw = hit.bw;
    row.sf = hit.sf;
    row.level = hit.level;
    row.first_capture_time = now;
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
    // 详情弹窗打开期间也实时追加新命中，避免弹窗停在打开瞬间的快照
    if (m_detailDialog && m_detailDialog->matchesKey(row.freq_hz, row.bw, row.sf)) {
        m_detailDialog->appendDetail(detail);
    }
}

void GuardCapturePage::onOperationClicked(int row, const commonoperation &operation)
{
    if (operation.action() == commonoperation::Detail) {
        showDetail(row);
    }
}

void GuardCapturePage::showDetail(int row)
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