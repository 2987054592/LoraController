#include "templatemonitorhistorydetaildialog.h"
#include "ui_templatemonitorhistorydetaildialog.h"

#include "ctable.h"

#include <QFontDatabase>
#include <QItemSelectionModel>

namespace {

// 弹窗尺寸占父窗口的比例
constexpr qreal kDialogSizeRatio = 0.9;

constexpr int kPayloadHeight = 120;

QString bwText(quint8 bw)
{
    switch (bw) {
    case 4:  return QStringLiteral("125K");
    case 5:  return QStringLiteral("250K");
    case 6:  return QStringLiteral("500K");
    default: return QString::number(bw);
    }
}

} // namespace

TemplateMonitorHistoryDetailDialog::TemplateMonitorHistoryDetailDialog(
        const monitorHistoryRow &row, const QList<HitDetailRow> &details, QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::TemplateMonitorHistoryDetailContent)
    , m_model(new HitDetailModel(this))
    , m_row(row)
    , m_details(details)
{
    ui->setupUi(contentWidget());

    setTitle(QStringLiteral("检测记录详情"));
    setCancelVisible(false);            // 只读弹窗：外壳只留一个"关闭"
    setConfirmText(QStringLiteral("关闭"));
    setSizeRatio(kDialogSizeRatio);

    initTable();
    initSummary();
    initPayload();
}

TemplateMonitorHistoryDetailDialog::~TemplateMonitorHistoryDetailDialog()
{
    delete ui;
}

bool TemplateMonitorHistoryDetailDialog::matchesKey(quint32 freqHz, quint8 bw, quint8 sf) const
{
    return m_row.freq_hz == freqHz && m_row.bw == bw && m_row.sf == sf;
}

void TemplateMonitorHistoryDetailDialog::appendDetail(const HitDetailRow &detail)
{
    int keepRow = -1;
    if (ui->tableView->selectionModel()) {
        keepRow = ui->tableView->selectionModel()->currentIndex().row();
    }
    m_details.append(detail);
    if (detail.kind == 2) {
        ++m_row.capture_count;
    }
    m_model->setRows(m_details);
    initSummary();
    if (!m_details.isEmpty()) {
        const int row = (keepRow >= 0 && keepRow < m_details.size()) ? keepRow : 0;
        ui->tableView->selectRow(row);
        showPayload(row);
    }
}

void TemplateMonitorHistoryDetailDialog::initTable()
{
    m_model->setRows(m_details);
    ui->tableView->bindModel(m_model);
    ui->tableView->setTimeColumns({ HitDetailModel::CapturedAtColumn });

    // 选中哪次上报，下方就展示哪次的采集数据
    connect(ui->tableView->selectionModel(), &QItemSelectionModel::currentRowChanged,
            this, [this](const QModelIndex &current, const QModelIndex &) {
        showPayload(current.isValid() ? current.row() : -1);
    });
    if (!m_details.isEmpty()) {
        ui->tableView->selectRow(0);
    }
}

/* 顶部摘要：主表信号参数 + 捕获次数（kind=2 明细行数）+ RX 确认次数（明细 kind=1） */
void TemplateMonitorHistoryDetailDialog::initSummary()
{
    int rxCount = 0;
    for (const HitDetailRow &d : m_details) {
        if (d.kind == 1) {
            ++rxCount;
        }
    }
    ui->captureCountLabel->setText(
        QStringLiteral("%1 MHz / %2 / SF%3    捕获次数：%4    RX 确认：%5")
            .arg(QString::number(m_row.freq_hz / 1000000.0, 'f', 3))
            .arg(bwText(m_row.bw))
            .arg(m_row.sf)
            .arg(m_row.capture_count)
            .arg(rxCount));
}

void TemplateMonitorHistoryDetailDialog::initPayload()
{
    // 等宽字体：HEX 按列对齐才好读
    ui->payloadText->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    ui->payloadText->setFixedHeight(kPayloadHeight);
    // 无选中行（例如没有任何明细）时也先展示占位文本
    showPayload(m_details.isEmpty() ? -1 : 0);
}

void TemplateMonitorHistoryDetailDialog::showPayload(int row)
{
    const HitDetailRow *detail = m_model->rowAt(row);
    const QString hex = detail
            ? templatemonitorhistorymodel::payloadText(detail->payload)
            : QString();
    ui->payloadText->setPlainText(hex.isEmpty() ? QStringLiteral("（无采集数据）") : hex);
}
