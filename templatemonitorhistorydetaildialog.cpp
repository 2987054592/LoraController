#include "templatemonitorhistorydetaildialog.h"
#include "ui_templatemonitorhistorydetaildialog.h"

#include "ctable.h"

#include <QFontDatabase>
#include <QHeaderView>

namespace {

// 弹窗尺寸占父窗口的比例：详情是"一张表 + 一段 HEX"，比默认的 0.8 收一点
constexpr qreal kDialogSizeRatio = 0.6;

constexpr int kRowHeight = 32;
constexpr int kMinColumnWidth = 80;
constexpr int kPayloadHeight = 120;

} // namespace

TemplateMonitorHistoryDetailDialog::TemplateMonitorHistoryDetailDialog(
        const monitorHistoryRow &row, QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::TemplateMonitorHistoryDetailContent)
    , m_model(new templatemonitorhistorymodel(this))
    , m_row(row)
{
    ui->setupUi(contentWidget());

    setTitle(QStringLiteral("检测记录详情"));
    setCancelVisible(false);            // 只读弹窗：外壳只留一个"关闭"
    setConfirmText(QStringLiteral("关闭"));
    setSizeRatio(kDialogSizeRatio);

    initTable();
    initPayload();
}

TemplateMonitorHistoryDetailDialog::~TemplateMonitorHistoryDetailDialog()
{
    delete ui;
}

/* 复用主表的模型：列定义、SF/频率/时间的格式化完全一致，不必再维护第二套。
 * 操作列只是主表放按钮用的占位列，详情里没有按钮，隐藏掉。 */
void TemplateMonitorHistoryDetailDialog::initTable()
{
    m_model->setRows(splitBySf(m_row));
    ui->tableView->bindModel(m_model);
    ui->tableView->verticalHeader()->setDefaultSectionSize(kRowHeight);
    ui->tableView->setColumnHidden(templatemonitorhistorymodel::OperationColumn, true);

    QHeaderView *header = ui->tableView->horizontalHeader();
    header->setSectionResizeMode(QHeaderView::Stretch);
    header->setMinimumSectionSize(kMinColumnWidth);
    ui->tableView->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
}

void TemplateMonitorHistoryDetailDialog::initPayload()
{
    // 等宽字体：HEX 按列对齐才好读
    ui->payloadText->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    ui->payloadText->setFixedHeight(kPayloadHeight);

    const QString hex = templatemonitorhistorymodel::payloadText(m_row.payload);
    ui->payloadText->setPlainText(hex.isEmpty() ? QStringLiteral("（无采集数据）") : hex);
}

QList<monitorHistoryRow> TemplateMonitorHistoryDetailDialog::splitBySf(const monitorHistoryRow &row)
{
    QList<monitorHistoryRow> out;

    // sf_bit 的 bit0 对应 SF5，bit7 对应 SF12（与命中表写库口径一致）
    for (int bit = 0; bit < 8; ++bit) {
        if (row.sf_bit & (1u << bit)) {
            monitorHistoryRow single = row;
            single.sf_bit = quint16(1u << bit);
            out.append(single);
        }
    }

    // 位图为空（历史脏数据）：原样返回一行，避免弹窗里出现空表
    if (out.isEmpty()) {
        out.append(row);
    }
    return out;
}