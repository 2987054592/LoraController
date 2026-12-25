#include "devicestatusdialog.h"
#include "ui_devicestatusdialog.h"

#include <QGroupBox>
#include <QLabel>
#include <QPointer>
#include <QVBoxLayout>

namespace {

// ======== 临时测试数据：无实机时用于预览分组布局，接实机时改为 false ========
constexpr bool kUseMockData = false;

QList<DeviceSummary> mockDevices()
{
    DeviceSummary a;
    a.id = 1;
    a.online = true;
    a.mcuId = 0x21;
    a.chipCount = 2;
    a.fwVersion = QStringLiteral("1.0.0");

    DeviceSummary b;
    b.id = 2;
    b.online = true;
    b.mcuId = 0x22;
    b.chipCount = 2;
    b.fwVersion = QStringLiteral("1.0.0");

    QList<DeviceSummary> out;
    out << a << b;
    return out;
}

// 字段含义严格对齐固件 lora_ap_stat_t（mcuDevelop/LoraStruct.h）：
// phase: 0=IDLE 1=SCAN 2=MONITOR 3=GUARD 4=TX
// running: 1=运行中；round_limit: 0=无限轮；hits: 累计 RX 成功次数
QList<ChipStatusSummary> mockChips(DeviceId id)
{
    QList<ChipStatusSummary> out;

    if (id == 1) {
        ChipStatusSummary s1;
        s1.chip = 1;
        s1.phase = 1;                     // SCAN
        s1.running = true;
        s1.tableLen = 4;
        s1.roundCnt = 3;
        s1.roundLimit = 10;
        s1.hits = 12;
        s1.curIdx = 2;

        ChipStatusSummary s2;
        s2.chip = 5;
        s2.phase = 0;                     // IDLE
        s2.running = false;

        out << s1 << s2;
        return out;
    }

    ChipStatusSummary s1;
    s1.chip = 1;
    s1.phase = 2;                         // MONITOR
    s1.running = true;
    s1.tableLen = 1;
    s1.roundLimit = 0;                    // 无限轮
    s1.hits = 5;

    ChipStatusSummary s2;
    s2.chip = 5;
    s2.phase = 3;                         // GUARD
    s2.running = true;
    s2.tableLen = 1;
    s2.roundLimit = 0;

    out << s1 << s2;
    return out;
}
// ======== 临时测试数据结束 ========

// 清空布局里的全部控件（分组内容整体替换时用）
void clearLayout(QLayout *layout)
{
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }
}

// 固件 lora_ap_stat_t::phase 取值
QString phaseText(quint8 phase)
{
    switch (phase) {
    case 0:  return QStringLiteral("空闲");
    case 1:  return QStringLiteral("扫描");
    case 2:  return QStringLiteral("重点监测");
    case 3:  return QStringLiteral("控守");
    case 4:  return QStringLiteral("发射");
    default: return QStringLiteral("未知");
    }
}

} // namespace

DeviceStatusDialog::DeviceStatusDialog(AppService *service, QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::DeviceStatusDialog)
    , m_service(service)
{
    ui->setupUi(contentWidget());

    setTitle(QStringLiteral("设备状态"));
    setCancelVisible(false);
    setConfirmText(QStringLiteral("关闭"));

    buildGroups();
}

DeviceStatusDialog::~DeviceStatusDialog()
{
    delete ui;
}

void DeviceStatusDialog::buildGroups()
{
    if (kUseMockData) {
        // mock 分支无跨线程需求：直接同步填充。
        populateDevices(mockDevices());
        return;
    }

    // 设备列表来自 T4 的 DeviceManager，经异步门面回投主线程回调填充。
    // 本对象可能先于回调销毁，用 QPointer 自守护。
    QPointer<DeviceStatusDialog> self(this);
    if (m_service) {
        m_service->devicesAsync(
            [self](const QList<DeviceSummary> &devs) {
                if (self) {
                    self->populateDevices(devs);
                }
            });
    } else {
        QLabel *empty = new QLabel(QStringLiteral("没有在线设备"), this);
        empty->setObjectName(QStringLiteral("DeviceStatusEmpty"));
        ui->groupsLayout->insertWidget(0, empty);
    }
}

void DeviceStatusDialog::populateDevices(const QList<DeviceSummary> &devs)
{
    if (devs.isEmpty()) {
        QLabel *empty = new QLabel(QStringLiteral("没有在线设备"), this);
        empty->setObjectName(QStringLiteral("DeviceStatusEmpty"));
        ui->groupsLayout->insertWidget(0, empty);
        return;
    }

    QPointer<DeviceStatusDialog> self(this);
    for (const DeviceSummary &dev : devs) {
        QGroupBox *group = new QGroupBox(
            QStringLiteral("MCU %1").arg(dev.id), this);
        group->setObjectName(QStringLiteral("DeviceStatusGroup"));

        QVBoxLayout *body = new QVBoxLayout(group);
        body->setContentsMargins(12, 8, 12, 8);
        body->setSpacing(6);
        body->addStretch();

        // 末尾始终保留 ui 里的 stretch，分组按顺序插在它前面
        ui->groupsLayout->insertWidget(ui->groupsLayout->count() - 1, group);
        m_groupBodies.insert(dev.id, body);

        const DeviceId id = dev.id;

        if (kUseMockData) {
            fillChips(id, mockChips(id));
            continue;
        }

        m_service->queryChStatusAsync(
            id,
            [self, id](bool ok, int errorCode,
                       const QList<ChipStatusSummary> &chips) {
                if (!self) {
                    return;
                }
                if (!ok) {
                    self->showError(id, QStringLiteral("查询失败（错误码 %1）").arg(errorCode));
                    return;
                }
                self->fillChips(id, chips);
            },
            [self, id](bool sent) {
                if (!sent && self) {
                    self->showError(id, QStringLiteral("查询下发失败"));
                }
            });
    }
}

void DeviceStatusDialog::fillChips(DeviceId id, const QList<ChipStatusSummary> &chips)
{
    QVBoxLayout *body = m_groupBodies.value(id, nullptr);
    if (!body) {
        return;
    }

    clearLayout(body);

    if (chips.isEmpty()) {
        QLabel *empty = new QLabel(QStringLiteral("无芯片状态数据"), this);
        body->addWidget(empty);
        body->addStretch();
        return;
    }

    for (const ChipStatusSummary &s : chips) {
        QLabel *label = new QLabel(chipText(s), this);
        label->setObjectName(QStringLiteral("DeviceStatusChip"));
        body->addWidget(label);
    }
    body->addStretch();
}

void DeviceStatusDialog::showError(DeviceId id, const QString &text)
{
    QVBoxLayout *body = m_groupBodies.value(id, nullptr);
    if (!body) {
        return;
    }

    clearLayout(body);
    body->addWidget(new QLabel(text, this));
    body->addStretch();
}

QString DeviceStatusDialog::chipText(const ChipStatusSummary &s)
{
    if (!s.running) {
        return QStringLiteral("芯片%1：空闲").arg(s.chip);
    }

    const QString round = (s.roundLimit == 0)
        ? QStringLiteral("%1/∞").arg(s.roundCnt)
        : QStringLiteral("%1/%2").arg(s.roundCnt).arg(s.roundLimit);

    QString text = QStringLiteral("芯片%1：运行中 · %2 · 轮次 %3 · 命中 %4")
                       .arg(s.chip)
                       .arg(phaseText(s.phase))
                       .arg(round)
                       .arg(s.hits);

    if (s.errCode != 0) {
        text += QStringLiteral(" · 错误码 %1").arg(s.errCode);
    }
    return text;
}