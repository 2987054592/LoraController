#include "keymonitorpage.h"
#include "ui_keymonitorpage.h"

#include "appservice.h"
#include "ctable.h"
#include "dataservice.h"
#include "keymonitormodel.h"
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
}

/* 同步字是模板级信息（命中帧不带），网络列也由它推导，所以会话开场时取一次 */
void KeyMonitorPage::refreshSyncWord()
{
    m_syncWord = 0x3444;                // 取不到就退回公网惯例值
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

/* 只收重点监测会话的命中：扫描/控守会话的命中分别落在扫描页与控守页 */
void KeyMonitorPage::onHitReceived(const HitSummary &hit)
{
    if (!m_appService) {
        return;
    }
    if (m_appService->currentTemplateType() != TemplateType::Primary) {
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
        if (d.kind == 2) {
            ++main.capture_count;
        }
    }
    TemplateMonitorHistoryDetailDialog dialog(main, record->details, this);
    dialog.exec();
}