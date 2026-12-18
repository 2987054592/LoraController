#include "keymonitorpage.h"
#include "ui_keymonitorpage.h"

#include "appservice.h"
#include "ctable.h"
#include "dataservice.h"
#include "itaskparamsource.h"
#include "keymonitormodel.h"
#include "templateservice.h"
#include "toastdialog.h"

#include <QDateTime>
#include <QHeaderView>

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

    // 操作列只有一个动作：把该信号升为控守采集
    ui->tableView->setOperations({
        { commonoperation::GuardCapture, QStringLiteral("控守采集") },
    }, keymonitormodel::OperationColumn);

    connect(ui->tableView, &CTable::operationClicked,
            this, &KeyMonitorPage::onOperationClicked);

    // 11 列都是短文本，均分即可；时间列被压窄时由 ToolTip 给全文
    QHeaderView *header = ui->tableView->horizontalHeader();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(QHeaderView::Stretch);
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

    const quint64 now = quint64(QDateTime::currentMSecsSinceEpoch());

    keyMonitorRow row;
    row.freq_hz = hit.freqHz;
    row.bw = hit.bw;
    row.sf = hit.sf;
    row.level = hit.level;
    row.first_capture_time = now;       // 合并时模型只保留第一次的值
    row.finally_capture_time = now;
    // 检测次数按本次上报的帧数累加；固件没带帧数（0）时按 1 次计
    row.detect_count = hit.frameCnt > 0 ? quint32(hit.frameCnt) : 1u;
    row.sync_word = m_syncWord;
    row.header = (hit.header != 0);
    row.cr = hit.cr;
    row.ldro = hit.ldro;
    row.crc = hit.crc;
    row.iq = hit.iq;
    row.data_len = hit.dataLen;

    m_model->applyHit(row);
}

void KeyMonitorPage::onOperationClicked(int row, const commonoperation &operation)
{
    switch (operation.action()) {
    case commonoperation::GuardCapture:
        //guardCapture(row);
        break;
    default:
        break;
    }
}

/* 控守采集：基底只补模板级字段（同步字/无限轮次），命中已确认的解调参数由 applyHit
 * 统一覆盖；候选沿用当前全部在线芯片，与扫描→控守升级的组装规则一致。 */
void KeyMonitorPage::guardCapture(int row)
{
    if (!m_appService) {
        return;
    }
    const std::optional<keyMonitorRow> record = m_model->rowAt(row);
    if (!record.has_value()) {
        return;
    }

    RxTaskRequest base;
    if (m_dataService && m_dataService->paramSource()) {
        base = m_dataService->paramSource()->guardBase(m_appService->currentTemplateId());
    } else {
        base.execTimes = 0;             // 无参数源时至少保证是控守
    }

    HitSummary hit;
    hit.freqHz = record->freq_hz;
    hit.sf = record->sf;
    hit.bw = record->bw;
    hit.kind = 1;                       // 该行来自 RX 成功，参数已被真实解调验证
    hit.cr = record->cr;
    hit.ldro = record->ldro;
    hit.crc = record->crc;
    hit.header = record->header ? 1 : 0;
    hit.iq = record->iq;
    hit.dataLen = record->data_len;

    RxLaunch launch;
    launch.req = applyHit(base, hit);
    launch.req.syncWord = record->sync_word;    // 该信号的同步字以行内为准
    launch.candidates = m_appService->allOnlineChips();

    if (launch.candidates.isEmpty()) {
        ToastDialog::showToast(
            QStringLiteral("控守采集启动失败：当前没有在线芯片"), false, this);
        return;
    }
    if (m_appService->submitGuard(launch) <= 0) {
        ToastDialog::showToast(QStringLiteral("控守采集启动失败"), false, this);
        return;
    }
    ToastDialog::showToast(QStringLiteral("已启动控守采集"), true, this);
}