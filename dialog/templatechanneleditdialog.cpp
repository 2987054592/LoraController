#include "utils.h"
#include "globalconfig.h"
#include "templatechanneleditdialog.h"
#include "ui_templatechanneleditdialog.h"

#include "dataservice.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QMessageBox>
#include <QSpinBox>

namespace {

// SF 位图约定：bit0=SF6 … bit6=SF12（与 TemplateScanChannel 的注释一致）
constexpr int kSfCount = 7;
constexpr int kBwGroups = 4;        // 500K / 250K / 125K / 62.5K

constexpr quint32 kKHz = 1000u;

quint16 sfMaskOf(const QList<QCheckBox *> &boxes)
{
    QList<bool> flags;
    for (int i = 0; i < boxes.size() && i < kSfCount; ++i) {
        flags << boxes.at(i)->isChecked();
    }
    return Utils::boolsToMask(flags);
}

void applySfMask(const QList<QCheckBox *> &boxes, quint16 mask)
{
    for (int i = 0; i < boxes.size() && i < kSfCount; ++i) {
        boxes.at(i)->setChecked((mask & (1u << i)) != 0);
    }
}

} // namespace

TemplateChannelEditDialog::TemplateChannelEditDialog(DataService *service, qint64 templateId,
                                                     const ChipRef &chip,
                                                     QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::TemplateChannelEditContent)
    , m_service(service)
    , m_templateId(templateId)
    , m_chip(chip)
{
    ui->setupUi(contentWidget());

    setTitle(QStringLiteral("编辑通道"));
    setConfirmText(QStringLiteral("保存"));
    setSizeRatio(GlobalConfig::kDialogRatioDefault);

    initUi();
    initBandwidthGroups();
    loadProfile();
    loadChannel();
}

TemplateChannelEditDialog::~TemplateChannelEditDialog()
{
    delete ui;
}

/* 标题行回填设备/芯片身份，频率按 MHz、步进按 kHz 录入（库内统一存 Hz） */
void TemplateChannelEditDialog::initUi()
{
    ui->label->setText(QStringLiteral("设备id - %1").arg(m_chip.deviceId));
    ui->label_2->setText(QStringLiteral("芯片id - %1").arg(m_chip.chip));

    // 起始/终止频率按 MHz 录入，允许小数（433.125MHz 这类频点是常用值）：
    // 3 位小数 = 1kHz 分辨率，步进 0.001MHz，库内统一换算成 Hz 存储。
    for (QDoubleSpinBox *box : { ui->spinBox_2, ui->spinBox_3 }) {
        box->setDecimals(3);
        box->setRange(1.0, 2000.0);
        box->setSingleStep(0.001);
    }
    ui->spinBox_2->setValue(433.0);
    ui->spinBox_3->setValue(434.0);

    // 4 个 BW 组的步进（kHz）：上限 1000kHz 已覆盖整个频段的最小步长需求
    for (QSpinBox *box : { ui->spinBox, ui->spinBox_4, ui->spinBox_5, ui->spinBox_6 }) {
        box->setRange(1, 1000);
        box->setValue(100);
    }
}

/* 按界面顺序把 4 个 BW 组的控件收成一组，后续回填/读取/联动都只走这个列表，
 * 不再到处散写控件名。顺序必须与 buildChannel 的字段顺序保持一致。 */
void TemplateChannelEditDialog::initBandwidthGroups()
{
    m_groups.clear();

    BwGroupWidgets g;

    // 500KHz 带宽
    g.enable = ui->checkBox;
    g.custom = ui->checkBox_2;
    g.step   = ui->spinBox;
    g.sf = { ui->checkBox_3, ui->checkBox_4, ui->checkBox_5, ui->checkBox_6,
             ui->checkBox_9, ui->checkBox_7, ui->checkBox_8 };     // SF6..SF12
    m_groups.append(g);

    // 250KHz 带宽
    g.enable = ui->checkBox_11;
    g.custom = ui->checkBox_12;
    g.step   = ui->spinBox_4;
    g.sf = { ui->checkBox_13, ui->checkBox_14, ui->checkBox_15, ui->checkBox_16,
             ui->checkBox_17, ui->checkBox_18, ui->checkBox_19 };
    m_groups.append(g);

    // 125KHz 带宽
    g.enable = ui->checkBox_20;
    g.custom = ui->checkBox_21;
    g.step   = ui->spinBox_5;
    g.sf = { ui->checkBox_22, ui->checkBox_23, ui->checkBox_24, ui->checkBox_25,
             ui->checkBox_26, ui->checkBox_27, ui->checkBox_28 };
    m_groups.append(g);

    // 62.5KHz 带宽（固件无该枚举，仅存库）
    g.enable = ui->checkBox_29;
    g.custom = ui->checkBox_30;
    g.step   = ui->spinBox_6;
    g.sf = { ui->checkBox_31, ui->checkBox_32, ui->checkBox_33, ui->checkBox_34,
             ui->checkBox_35, ui->checkBox_36, ui->checkBox_37 };
    m_groups.append(g);

    // 组开关联动：整组控件随组开关可用/禁用
    for (const BwGroupWidgets &group : m_groups) {
        connect(group.enable, &QCheckBox::toggled, this, [this, group](bool on) {
            setGroupEnabled(group, on);
        });
        // 自定义步进：只有组开启且勾了"自定义"才允许手填，否则按默认步进走
        connect(group.custom, &QCheckBox::toggled, this, [group](bool on) {
            group.step->setEnabled(on && group.enable->isChecked());
        });
    }
}

void TemplateChannelEditDialog::setGroupEnabled(const BwGroupWidgets &group, bool on)
{
    group.custom->setEnabled(on);
    group.step->setEnabled(on && group.custom->isChecked());
    for (QCheckBox *box : group.sf) {
        box->setEnabled(on);
    }
}

/* 关联 SF 是模板级策略，不是通道参数：按模板读取，保存时一并写回 */
void TemplateChannelEditDialog::loadProfile()
{
    if (!m_service) {
        ui->checkBox_10->setChecked(true);
        return;
    }
    const TemplateScanProfile profile = m_service->loadScanProfile(m_templateId);
    ui->checkBox_10->setChecked(profile.isCoverageAssoc);
}

/* 回填本芯片在库里的参数；库里没有这一行就按默认值（500K / SF6~SF12 / 433~434M） */
void TemplateChannelEditDialog::loadChannel()
{
    TemplateScanChannel ch;     // 默认值即新建通道的初值
    if (m_service) {
        for (const TemplateScanChannel &item : m_service->loadScanChannels(m_templateId, true)) {
            if (item.deviceId == m_chip.deviceId && item.chip == m_chip.chip) {
                ch = item;
                break;
            }
        }
    }
    m_existedEnable = ch.isEnable;

    ui->spinBox_2->setValue(double(ch.freqStartHz) / double(GlobalConfig::kMHz));
    ui->spinBox_3->setValue(double(ch.freqStopHz) / double(GlobalConfig::kMHz));

    const bool on[kBwGroups] = {
        ch.ch500kEnable, ch.ch250kEnable, ch.ch125kEnable, ch.ch625kEnable
    };
    const quint32 step[kBwGroups] = {
        ch.ch500kStep, ch.ch250kStep, ch.ch125kStep, ch.ch625kStep
    };
    const quint16 sfBit[kBwGroups] = {
        ch.ch500kSfBit, ch.ch250kSfBit, ch.ch125kSfBit, ch.ch625kSfBit
    };
    const bool custom[kBwGroups] = {
        ch.ch500kCustom, ch.ch250kCustom, ch.ch125kCustom, ch.ch625kCustom
    };

    for (int i = 0; i < m_groups.size() && i < kBwGroups; ++i) {
        const BwGroupWidgets &group = m_groups.at(i);
        group.enable->setChecked(on[i]);
        group.custom->setChecked(custom[i]);
        group.step->setValue(int(qMax(1u, step[i] / kKHz)));    // Hz → kHz
        applySfMask(group.sf, sfBit[i]);
        setGroupEnabled(group, on[i]);
    }
}

/* UI → 结构体。频率/步进换算回 Hz；启用态沿用库里原值，编辑参数不该顺手改启用开关 */
TemplateScanChannel TemplateChannelEditDialog::buildChannel() const
{
    TemplateScanChannel ch;
    ch.templateId = m_templateId;
    ch.deviceId = m_chip.deviceId;
    ch.chip = m_chip.chip;
    ch.isEnable = m_existedEnable;
    // MHz(小数) → Hz：四舍五入到 1Hz，避免二进制小数在 *1e6 后差几百 Hz
    ch.freqStartHz = quint32(qRound64(ui->spinBox_2->value() * double(GlobalConfig::kMHz)));
    ch.freqStopHz  = quint32(qRound64(ui->spinBox_3->value() * double(GlobalConfig::kMHz)));

    if (m_groups.size() < 4) {
        return ch;
    }

    const BwGroupWidgets &g5  = m_groups.at(0);
    const BwGroupWidgets &g25 = m_groups.at(1);
    const BwGroupWidgets &g12 = m_groups.at(2);
    const BwGroupWidgets &g62 = m_groups.at(3);

    ch.ch500kEnable = g5.enable->isChecked();
    ch.ch500kStep   = quint32(g5.step->value()) * kKHz;
    ch.ch500kSfBit  = sfMaskOf(g5.sf);
    ch.ch500kCustom = g5.custom->isChecked();

    ch.ch250kEnable = g25.enable->isChecked();
    ch.ch250kStep   = quint32(g25.step->value()) * kKHz;
    ch.ch250kSfBit  = sfMaskOf(g25.sf);
    ch.ch250kCustom = g25.custom->isChecked();

    ch.ch125kEnable = g12.enable->isChecked();
    ch.ch125kStep   = quint32(g12.step->value()) * kKHz;
    ch.ch125kSfBit  = sfMaskOf(g12.sf);
    ch.ch125kCustom = g12.custom->isChecked();

    ch.ch625kEnable = g62.enable->isChecked();
    ch.ch625kStep   = quint32(g62.step->value()) * kKHz;
    ch.ch625kSfBit  = sfMaskOf(g62.sf);
    ch.ch625kCustom = g62.custom->isChecked();

    return ch;
}

void TemplateChannelEditDialog::onConfirm()
{
    if (!m_service) {
        return;
    }

    if (ui->spinBox_2->value() >= ui->spinBox_3->value()) {
        QMessageBox::warning(this, QStringLiteral("无法保存"),
                             QStringLiteral("起始频率必须小于终止频率。"));
        return;
    }

    // 至少一个可用 BW 组：组开启且选了 SF，否则该芯片启动时会被 scanLaunches 直接跳过
    int enabledGroups = 0;
    for (const BwGroupWidgets &group : m_groups) {
        if (!group.enable->isChecked()) {
            continue;
        }
        if (sfMaskOf(group.sf) == 0) {
            QMessageBox::warning(this, QStringLiteral("无法保存"),
                                 QStringLiteral("已勾选的带宽至少要选择一个 SF。"));
            return;
        }
        ++enabledGroups;
    }
    if (enabledGroups == 0) {
        QMessageBox::warning(this, QStringLiteral("无法保存"),
                             QStringLiteral("请至少勾选一个带宽。"));
        return;
    }

    // 通道行 + 关联 SF 开关一次性落库：服务层同一个事务，任一步失败整体回滚，
    // 不会出现"通道写进去了、策略没写成"的半截状态。
    if (!m_service->saveScanChannel(m_templateId, buildChannel(),
                                    ui->checkBox_10->isChecked())) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("通道参数与模板策略写入失败，请检查数据库连接。"));
        return;
    }

    accept();
}