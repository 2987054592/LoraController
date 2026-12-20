#include "templatemonscanparamdialog.h"
#include "ui_templatemonscanparamdialog.h"

#include "dataservice.h"

#include <QMessageBox>

// 位图约定（与 pollParam/dbparamsource 一致）：
//   crMask         bit0=CR1 … bit3=CR4
//   iqReverseMask  bit0=不翻转、bit1=翻转
//   crcEnableMask  bit0=关闭、bit1=开启
// 本 dialog 多选即多位置位；syncHeads 为唯一值，直接绑定
namespace {

quint8 crMaskFromUi(const Ui::TemplateMonScanParamContent *ui)
{
    quint8 mask = 0;
    if (ui->checkBox->isChecked())   mask |= 1u << 0;
    if (ui->checkBox_2->isChecked()) mask |= 1u << 1;
    if (ui->checkBox_3->isChecked()) mask |= 1u << 2;
    if (ui->checkBox_4->isChecked()) mask |= 1u << 3;
    return mask;
}

void crMaskToUi(Ui::TemplateMonScanParamContent *ui, quint8 mask)
{
    ui->checkBox->setChecked(mask & (1u << 0));
    ui->checkBox_2->setChecked(mask & (1u << 1));
    ui->checkBox_3->setChecked(mask & (1u << 2));
    ui->checkBox_4->setChecked(mask & (1u << 3));
}

quint8 maskFromUi(const Ui::TemplateMonScanParamContent *ui,
                  QCheckBox *low, QCheckBox *high)
{
    quint8 mask = 0;
    if (low->isChecked())  mask |= 1u << 0;
    if (high->isChecked()) mask |= 1u << 1;
    return mask;
}

void maskToUi(QCheckBox *low, QCheckBox *high, quint8 mask)
{
    low->setChecked(mask & (1u << 0));
    high->setChecked(mask & (1u << 1));
}

} // namespace

TemplateMonScanParamDialog::TemplateMonScanParamDialog(DataService *service, qint64 templateId,
                                                       QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::TemplateMonScanParamContent)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(contentWidget());

    setTitle(QStringLiteral("重点扫描配置"));
    setConfirmText(QStringLiteral("保存"));
    setSizeRatio(0.4);

    loadParam();
}

TemplateMonScanParamDialog::~TemplateMonScanParamDialog()
{
    delete ui;
}

void TemplateMonScanParamDialog::loadParam()
{
    const TemplateMonitorScanParam p = m_service->loadMonitorScanParam(m_templateId);
    crMaskToUi(ui, p.crMask);
    ui->spinBox->setValue(int(p.startSize));
    ui->spinBox_2->setValue(int(p.stopSize));
    maskToUi(ui->checkBox_5, ui->checkBox_6, p.iqReverseMask);
    maskToUi(ui->checkBox_7, ui->checkBox_8, p.crcEnableMask);
    ui->lineEdit->setText(p.syncHeads);
}

void TemplateMonScanParamDialog::onConfirm()
{
    if (crMaskFromUi(ui) == 0
            || maskFromUi(ui, ui->checkBox_5, ui->checkBox_6) == 0
            || maskFromUi(ui, ui->checkBox_7, ui->checkBox_8) == 0) {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("CR / IQ翻转 / CRC 每组至少勾选一项"));
        return;
    }

    TemplateMonitorScanParam p;
    p.templateId = m_templateId;
    p.crMask = crMaskFromUi(ui);
    p.startSize = quint16(ui->spinBox->value());
    p.stopSize = quint16(ui->spinBox_2->value());
    p.iqReverseMask = maskFromUi(ui, ui->checkBox_5, ui->checkBox_6);
    p.crcEnableMask = maskFromUi(ui, ui->checkBox_7, ui->checkBox_8);
    p.syncHeads = ui->lineEdit->text().trimmed();

    if (m_service->saveMonitorScanParam(p)) {
        accept();
    } else {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("保存失败，请重试"));
    }
}