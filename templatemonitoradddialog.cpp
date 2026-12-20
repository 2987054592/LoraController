#include "templatemonitoradddialog.h"
#include "ui_templatemonitoradddialog.h"

#include "dataservice.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>

namespace {

// 弹窗尺寸占父窗口的比例，改这一个数即可调整大小
constexpr qreal kDialogSizeRatio = 0.4;

constexpr quint32 kMHz = 1000000u;
constexpr quint16 kPublicSyncWord = 0x3444;    // 公网惯例同步字
constexpr quint16 kPrivateSyncWord = 0x1424;   // 私网惯例同步字

// 同步字录入："0x3444" / "3444" 两种写法都收，非法时返回 0（同步字 0 无意义，可当失败标志）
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

TemplateMonitorAddDialog::TemplateMonitorAddDialog(DataService *service, qint64 templateId,
                                                   QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::TemplateMonitorAddContent)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(contentWidget());

    // 取消/确认在内容区里，外壳的按钮区不再重复显示
    setTitle(QStringLiteral("手动添加"));
    setFooterVisible(false);
    setSizeRatio(kDialogSizeRatio);

    initUi();

    connect(ui->pushButton, &QPushButton::clicked,
            this, &TemplateMonitorAddDialog::requestClose);
    connect(ui->pushButton_2, &QPushButton::clicked,
            this, &TemplateMonitorAddDialog::onConfirm);
}

TemplateMonitorAddDialog::~TemplateMonitorAddDialog()
{
    delete ui;
}

/* 录入项按库内编码建条目：频率 MHz→Hz、带宽 4/5/6、SF 6..12、
 * CR 勾选框拼位图（bit0=CR1…bit3=CR4）、可选头 0=显式 1=隐式。 */
void TemplateMonitorAddDialog::initUi()
{
    // 频率按 MHz 录入、允许小数（3 位小数 = 1kHz 分辨率），库内统一存 Hz
    ui->spinBox->setDecimals(3);
    ui->spinBox->setRange(1.0, 2000.0);
    ui->spinBox->setSingleStep(0.001);
    ui->spinBox->setValue(433.0);

    ui->comboBox->addItem(QStringLiteral("125K"), 4);
    ui->comboBox->addItem(QStringLiteral("250K"), 5);
    ui->comboBox->addItem(QStringLiteral("500K"), 6);
    ui->comboBox->setCurrentIndex(0);

    for (int sf = 6; sf <= 12; ++sf) {
        ui->comboBox_3->addItem(QString::number(sf), sf);
    }
    ui->comboBox_3->setCurrentIndex(ui->comboBox_3->findData(8));

    ui->comboBox_2->addItem(QStringLiteral("公网"), int(kPublicSyncWord));
    ui->comboBox_2->addItem(QStringLiteral("私网"), int(kPrivateSyncWord));

    ui->comboBox_4->addItem(QStringLiteral("显式"), 0);
    ui->comboBox_4->addItem(QStringLiteral("隐式"), 1);

    // 数据大小是一个闭区间：区间内每个长度各生成一条条目（库内每条只存一个 size）
    ui->spinBox_2->setRange(1, 255);
    ui->spinBox_3->setRange(1, 255);
    ui->spinBox_2->setValue(255);
    ui->spinBox_3->setValue(255);

    // CR 默认全选（与 TemplateMonitorItem::crMask 默认 0x0F 一致）
    for (QCheckBox *box : { ui->checkBox_3, ui->checkBox_4,
                            ui->checkBox_5, ui->checkBox_6 }) {
        box->setChecked(true);
    }

    // 网络 / 同步字取模板现值：同步字是模板级信息，条目表里不存
    if (m_service && m_templateId > 0) {
        TemplateInfo info;
        if (m_service->loadTemplate(m_templateId, info)) {
            const int index = ui->comboBox_2->findData(int(info.syncWord));
            ui->comboBox_2->setCurrentIndex(index);      // 非惯例值时保持未选中
            ui->lineEdit->setText(syncWordText(info.syncWord));
        }
    } else {
        ui->lineEdit->setText(syncWordText(kPublicSyncWord));
    }

    // 选公网/私网时把对应同步字填进输入框；手改输入框则以输入框为准
    connect(ui->comboBox_2, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) {
        if (index < 0) {
            return;
        }
        ui->lineEdit->setText(syncWordText(quint16(ui->comboBox_2->itemData(index).toInt())));
    });
}

/* 确认：按录入参数追加条目（全量替换语义，先取回已有条目再整体写回） */
void TemplateMonitorAddDialog::onConfirm()
{
    if (!m_service || m_templateId <= 0) {
        return;
    }

    const int sizeMin = ui->spinBox_2->value();
    const int sizeMax = ui->spinBox_3->value();
    if (sizeMin > sizeMax) {
        QMessageBox::warning(this, QStringLiteral("无法添加"),
                             QStringLiteral("数据大小的起始值不能大于结束值。"));
        return;
    }

    const quint8 crMask = buildCrMask();
    if (crMask == 0) {
        QMessageBox::warning(this, QStringLiteral("无法添加"),
                             QStringLiteral("请至少勾选一个 CR。"));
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
    const quint8 sf = quint8(ui->comboBox_3->currentData().toInt());
    const bool header = (ui->comboBox_4->currentData().toInt() != 0);

    QList<TemplateMonitorItem> items = m_service->loadMonitorItems(m_templateId, true);
    // 长度按范围整体落一条（起始/终止两列）；固件 pkt_len 是单值，
    // 展开成逐长度下发由参数源在启动时完成
    TemplateMonitorItem item;
    item.templateId = m_templateId;
    item.isEnable = true;
    item.freqHz = freqHz;
    item.bw = bw;
    item.sf = sf;
    item.crMask = crMask;
    item.size = quint16(sizeMin);
    item.sizeMax = quint16(sizeMax);
    item.ldro = ui->checkBox_7->isChecked() ? 1 : 0;
    item.iqReverse = ui->checkBox->isChecked();
    item.crcEnable = ui->checkBox_2->isChecked();
    item.header = header;
    item.historyType = -1;          // -1=手工添加
    items.append(item);

    if (!m_service->saveMonitorItems(m_templateId, items)) {
        QMessageBox::warning(this, QStringLiteral("添加失败"),
                             QStringLiteral("条目写入失败，请检查数据库连接。"));
        return;
    }

    // 同步字是模板级信息：和现值不同就一并写回，保证"已添加"页的网络列与开局一致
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

quint8 TemplateMonitorAddDialog::buildCrMask() const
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