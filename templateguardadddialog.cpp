#include "templateguardadddialog.h"
#include "ui_templateguardadddialog.h"

#include "dataservice.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>

namespace {

constexpr qreal kDialogSizeRatio = 0.4;

constexpr quint32 kMHz = 1000000u;
constexpr quint16 kPublicSyncWord = 0x3444;    // 公网惯例同步字
constexpr quint16 kPrivateSyncWord = 0x1424;   // 私网惯例同步字

quint16 parseSyncWord(const QString &text)
{
    QString t = text.trimmed();
    if (t.startsWith(QLatin1String("0x")) || t.startsWith(QLatin1String("0X"))) {
        t = t.mid(2);
    }
    if (t.isEmpty()) {
        return 0;
    }
    bool ok = false;
    const uint value = t.toUInt(&ok, 16);
    if (!ok || value == 0 || value > 0xFFFFu) {
        return 0;
    }
    return quint16(value);
}

QString syncWordText(quint16 syncWord)
{
    return QStringLiteral("0x%1").arg(syncWord, 4, 16, QLatin1Char('0'));
}

} // namespace

TemplateGuardAddDialog::TemplateGuardAddDialog(DataService *service, qint64 templateId,
                                               QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::TemplateGuardAddContent)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(contentWidget());

    setTitle(QStringLiteral("手动添加"));
    setFooterVisible(false);
    setSizeRatio(kDialogSizeRatio);

    initUi();

    connect(ui->pushButton, &QPushButton::clicked,
            this, &TemplateGuardAddDialog::requestClose);
    connect(ui->pushButton_2, &QPushButton::clicked,
            this, &TemplateGuardAddDialog::onConfirm);
}

TemplateGuardAddDialog::~TemplateGuardAddDialog()
{
    delete ui;
}

/* 频率 MHz→Hz、带宽 4/5/6、SF 6..12、CR 勾选框拼位图（bit0=CR1…bit3=CR4）、数据长度为唯一固定值（无范围） */
void TemplateGuardAddDialog::initUi()
{
    ui->spinBox->setDecimals(3);
    ui->spinBox->setRange(1.0, 2000.0);
    ui->spinBox->setSingleStep(0.001);
    ui->spinBox->setValue(433.0);

    ui->comboBox->addItem(QStringLiteral("125K"), 4);
    ui->comboBox->addItem(QStringLiteral("250K"), 5);
    ui->comboBox->addItem(QStringLiteral("500K"), 6);
    ui->comboBox->setCurrentIndex(0);

    for (int sf = 6; sf <= 12; ++sf) {
        ui->comboBox_2->addItem(QString::number(sf), sf);
    }
    ui->comboBox_2->setCurrentIndex(ui->comboBox_2->findData(8));

    ui->comboBox_3->addItem(QStringLiteral("公网"), int(kPublicSyncWord));
    ui->comboBox_3->addItem(QStringLiteral("私网"), int(kPrivateSyncWord));

    ui->comboBox_4->addItem(QStringLiteral("显式"), 0);
    ui->comboBox_4->addItem(QStringLiteral("隐式"), 1);

    // 数据长度是唯一值（控守不写范围）
    ui->spinBox_2->setRange(1, 255);
    ui->spinBox_2->setValue(255);

    // CR 用勾选框拼位图（bit0=CR1 … bit3=CR4）：默认全选，
    // 单位 = 定点守不遍历，多位 = 任务内逐 CR 遍历确认（与重点监测同构）
    for (QCheckBox *box : { ui->checkBox_3, ui->checkBox_4,
                            ui->checkBox_5, ui->checkBox_6 }) {
        box->setChecked(true);
    }

    if (m_service && m_templateId > 0) {
        TemplateInfo info;
        if (m_service->loadTemplate(m_templateId, info)) {
            const int index = ui->comboBox_3->findData(int(info.syncWord));
            ui->comboBox_3->setCurrentIndex(index);
            ui->lineEdit->setText(syncWordText(info.syncWord));
        }
    } else {
        ui->lineEdit->setText(syncWordText(kPublicSyncWord));
    }

    connect(ui->comboBox_3, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) {
        if (index < 0) {
            return;
        }
        ui->lineEdit->setText(syncWordText(quint16(ui->comboBox_3->itemData(index).toInt())));
    });
}

void TemplateGuardAddDialog::onConfirm()
{
    if (!m_service || m_templateId <= 0) {
        return;
    }

    const quint16 syncWord = parseSyncWord(ui->lineEdit->text());
    if (syncWord == 0) {
        QMessageBox::warning(this, QStringLiteral("无法添加"),
                             QStringLiteral("同步字填写有误，请填 16 进制值（如 0x3444）。"));
        return;
    }

    const quint32 freqHz = quint32(qRound64(ui->spinBox->value() * double(kMHz)));
    const quint8 bw = quint8(ui->comboBox->currentData().toInt());
    const quint8 sf = quint8(ui->comboBox_2->currentData().toInt());
    const bool header = (ui->comboBox_4->currentData().toInt() != 0);

    const quint8 crMask = buildCrMask();
    if (crMask == 0) {
        QMessageBox::warning(this, QStringLiteral("无法添加"),
                             QStringLiteral("请至少勾选一个 CR。"));
        return;
    }

    QList<TemplateGuardItem> items = m_service->loadGuardItems(m_templateId, true);
    TemplateGuardItem item;
    item.templateId = m_templateId;
    item.isEnable = true;
    item.freqHz = freqHz;
    item.bw = bw;
    item.sf = sf;
    item.crMask = crMask;
    item.size = quint16(ui->spinBox_2->value());
    item.ldro = 0;                          // LDRO 不在手动添加里设置（固定默认，不遍历）
    item.iqReverse = ui->checkBox->isChecked();
    item.crcEnable = ui->checkBox_2->isChecked();
    item.header = header;
    item.historyType = -1;          // -1=手工添加
    items.append(item);

    if (!m_service->saveGuardItems(m_templateId, items)) {
        QMessageBox::warning(this, QStringLiteral("添加失败"),
                             QStringLiteral("条目写入失败，请检查数据库连接。"));
        return;
    }

    TemplateInfo info;
    if (m_service->loadTemplate(m_templateId, info) && info.syncWord != syncWord) {
        info.syncWord = syncWord;
        if (!m_service->saveTemplate(info)) {
            QMessageBox::warning(this, QStringLiteral("提示"),
                                 QStringLiteral("条目已添加，但模板同步字更新失败。"));
        }
    }

    accept();
}

/* 勾选框 → crMask 位图：bit0=CR1 … bit3=CR4，全不勾返回 0（校验在调用方） */
quint8 TemplateGuardAddDialog::buildCrMask() const
{
    quint8 mask = 0;
    if (ui->checkBox_3->isChecked()) {
        mask |= 0x01;                   // bit0=CR1
    }
    if (ui->checkBox_4->isChecked()) {
        mask |= 0x02;                   // bit1=CR2
    }
    if (ui->checkBox_5->isChecked()) {
        mask |= 0x04;                   // bit2=CR3
    }
    if (ui->checkBox_6->isChecked()) {
        mask |= 0x08;                   // bit3=CR4
    }
    return mask;
}