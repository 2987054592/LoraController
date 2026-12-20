#include "templatemonitorhistorydetaildialog.h"
#include "ui_templatemonitorhistorydetaildialog.h"

#include "ctable.h"

#include <QFontDatabase>

namespace {

// 弹窗尺寸占父窗口的比例：详情是"一张表 + 一段 HEX"，比默认的 0.8 收一点
constexpr qreal kDialogSizeRatio = 0.9;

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
    initSummary();
    initPayload();
}

TemplateMonitorHistoryDetailDialog::~TemplateMonitorHistoryDetailDialog()
{
    delete ui;
}

/* 复用主表的模型：列定义、SF/频率/时间的格式化完全一致，不必再维护第二套。
 * 操作列只是主表放按钮用的占位列；"最后捕获"与"捕获次数"在详情里不需要
 *（时间只看首次捕获，次数提到顶部标签），一并隐藏。 */
void TemplateMonitorHistoryDetailDialog::initTable()
{
    m_model->setRows(splitBySf(m_row));
    ui->tableView->bindModel(m_model);
    ui->tableView->setColumnHidden(templatemonitorhistorymodel::OperationColumn, true);
    ui->tableView->setColumnHidden(templatemonitorhistorymodel::LastCaptureColumn, true);
    ui->tableView->setColumnHidden(templatemonitorhistorymodel::CaptureCountColumn, true);

    // 列宽/行高由 CTable 按内容自动算（显示时会按弹窗最终尺寸重算），这里只声明时间列；
    // 频率这类窄列也不会被表头文字压成省略号
    ui->tableView->setTimeColumns({ templatemonitorhistorymodel::FirstCaptureColumn });
}

/* 捕获次数是这组信号（同频同 BW 同 SF）的累计值，拆成多个 SF 行时每行都一样，
 * 放在表里反而重复，提到顶部标签展示 */
void TemplateMonitorHistoryDetailDialog::initSummary()
{
    ui->captureCountLabel->setText(QStringLiteral("捕获次数：%1").arg(m_row.hit_count));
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