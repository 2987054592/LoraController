#include "templatescanwidget.h"
#include "ui_templatescanwidget.h"

#include "centeredcheckdelegate.h"
#include "ctable.h"
#include "dataservice.h"
#include "templatechanneleditdialog.h"
#include "templatechannelmodel.h"

#include <QCheckBox>
#include <QHash>
#include <QHeaderView>
#include <QMessageBox>
#include <QSpinBox>

#include <optional>

TemplateScanWidget::TemplateScanWidget(DataService *service, qint64 templateId,
                                       QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TemplateScanWidget)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(this);

    initStrategy();
    initTable();
    // 数据不在这里读：由外层弹窗在 showEvent 里调 reload()
}

TemplateScanWidget::~TemplateScanWidget()
{
    delete ui;
}

void TemplateScanWidget::setTemplateId(qint64 templateId)
{
    m_templateId = templateId;
}

void TemplateScanWidget::reload()
{
    loadProfile();
    loadOnlineChips();
    loadHistoryChannels();
}

/* 策略输入区：范围与开关联动 */
void TemplateScanWidget::initStrategy()
{
    // 分钟 / 次数都是非负计数，0 表示"不触发"
    ui->spinBox_6->setRange(0, 1440);       // 自动重点检测 时间窗
    ui->spinBox->setRange(0, 99);           // 自动重点检测 次数
    ui->spinBox_5->setRange(0, 1440);       // 自动控守 时间窗
    ui->spinBox_2->setRange(0, 99);         // 自动控守 次数
    ui->spinBox_3->setRange(0, 99);         // 数据采集次数
    ui->spinBox_4->setRange(1, 99);         // 最少 CAD 驻守通道（至少 1）

    // 开关联动：关掉自动检测 / 自动控守，整组的阈值输入就没有意义
    connect(ui->checkBox, &QCheckBox::toggled, this, [this](bool on) {
        ui->spinBox_6->setEnabled(on);
        ui->spinBox->setEnabled(on);
    });
    connect(ui->checkBox_2, &QCheckBox::toggled, this, [this](bool on) {
        ui->spinBox_5->setEnabled(on);
        ui->spinBox_2->setEnabled(on);
        ui->spinBox_3->setEnabled(on);
    });
}

void TemplateScanWidget::initTable()
{
    m_onlineModel = new templatechannelmodel(this);
    m_historyModel = new templatechannelmodel(this);

    // 在线表只展示在线情况，不带启用列（下发只认历史表）
    bindChannelTable(ui->tableView, m_onlineModel, false);
    bindChannelTable(ui->tableView_2, m_historyModel, true);

    connect(ui->tableView, &CTable::operationClicked,
            this, &TemplateScanWidget::onOnlineOperationClicked);
    connect(ui->tableView_2, &CTable::operationClicked,
            this, &TemplateScanWidget::onHistoryOperationClicked);

    // 两张表的行都可直接双击打开通道编辑
    connect(ui->tableView, &CTable::doubleClicked,
            this, &TemplateScanWidget::onOnlineRowActivated);
    connect(ui->tableView_2, &CTable::doubleClicked,
            this, &TemplateScanWidget::onHistoryRowActivated);
}

/* 两张表列宽一致：启用列定宽居中（勾选框才不会随拉伸漂移、也不会串到 ID 列），
 * 操作列定宽（按钮不被挤压，点击区域完整），中间两列 ID 吃满剩余宽度。
 * withEnable=false 的表格（在线表）直接隐藏启用列。 */
void TemplateScanWidget::bindChannelTable(CTable *table, templatechannelmodel *model,
                                          bool withEnable)
{
    model->setEnableColumnVisible(withEnable);
    table->bindModel(model);

    // 行高固定：默认行高常常压得比按钮还矮，按钮下半截被裁掉，
    // 看着"点了没反应"。给足高度，按钮与勾选框的命中区才是完整的。
    table->verticalHeader()->setDefaultSectionSize(36);

    QHeaderView *header = table->horizontalHeader();
    header->setSectionResizeMode(templatechannelmodel::EnableColumn, QHeaderView::Fixed);
    header->resizeSection(templatechannelmodel::EnableColumn, 72);
    header->setSectionResizeMode(templatechannelmodel::McuColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(templatechannelmodel::ChipColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(templatechannelmodel::OperationColumn, QHeaderView::Fixed);
    header->resizeSection(templatechannelmodel::OperationColumn, 96);

    if (withEnable) {
        table->setItemDelegateForColumn(templatechannelmodel::EnableColumn,
                                        new CenteredCheckDelegate(table));
    } else {
        table->setColumnHidden(templatechannelmodel::EnableColumn, true);
    }

    table->setOperations({
        { commonoperation::Edit, QStringLiteral("编辑") },
    }, templatechannelmodel::OperationColumn);
}

/* 策略区回填（template_scan_profile） */
void TemplateScanWidget::loadProfile()
{
    if (!m_service) {
        return;
    }
    const TemplateScanProfile profile = m_service->loadScanProfile(m_templateId);

    ui->spinBox_4->setValue(qMax(1, int(profile.minCadScanChannels)));

    ui->checkBox->setChecked(profile.isAutoDetect);
    ui->spinBox_6->setValue(int(profile.adTimeMin));
    ui->spinBox->setValue(int(profile.adCount));
    ui->spinBox_6->setEnabled(profile.isAutoDetect);
    ui->spinBox->setEnabled(profile.isAutoDetect);

    ui->checkBox_2->setChecked(profile.isAutoGuard);
    ui->spinBox_5->setValue(int(profile.acTimeMin));
    ui->spinBox_2->setValue(int(profile.acDetectCount));
    ui->spinBox_3->setValue(int(profile.acCount));
    ui->spinBox_5->setEnabled(profile.isAutoGuard);
    ui->spinBox_2->setEnabled(profile.isAutoGuard);
    ui->spinBox_3->setEnabled(profile.isAutoGuard);
}

/* 当前在线表：不读库，直接取在线设备的全部芯片（一台 MCU 两颗芯片都在） */
void TemplateScanWidget::loadOnlineChips()
{
    const QList<ChipRef> chips =
            m_service ? m_service->onlineChips() : QList<ChipRef>();
    m_onlineModel->setChips(chips);
}

/* 历史数据表：查库里的通道条目。all=true 才能把禁用行也取回来，
 * 否则勾选框永远显示全选，看不出库里真实的启用态 */
void TemplateScanWidget::loadHistoryChannels()
{
    QList<templatechannelmodel::Channel> rows;
    if (m_service) {
        const QList<TemplateScanChannel> items =
                m_service->loadScanChannels(m_templateId, true);
        rows.reserve(items.size());
        for (const TemplateScanChannel &item : items) {
            templatechannelmodel::Channel row;
            row.chip = ChipRef{item.deviceId, item.chip};
            row.enabled = item.isEnable;
            rows.append(row);
        }
    }
    m_historyModel->setChannels(rows);
}

/* 策略落库：以库里现有值为底，只改界面上这几项，
 * execTimes / 关联SF 等不被覆盖。 */
bool TemplateScanWidget::saveProfile()
{
    if (!m_service) {
        return false;
    }

    TemplateScanProfile profile = m_service->loadScanProfile(m_templateId);
    profile.templateId = m_templateId;
    profile.minCadScanChannels = quint8(qMax(1, ui->spinBox_4->value()));
    profile.isAutoDetect = ui->checkBox->isChecked();
    profile.adTimeMin = quint32(ui->spinBox_6->value());
    profile.adCount = quint32(ui->spinBox->value());
    profile.isAutoGuard = ui->checkBox_2->isChecked();
    profile.acTimeMin = quint32(ui->spinBox_5->value());
    profile.acDetectCount = quint32(ui->spinBox_2->value());
    profile.acCount = quint32(ui->spinBox_3->value());

    if (!m_service->saveScanProfile(profile)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("模板策略写入失败，请检查数据库连接。"));
        return false;
    }
    return true;
}

/* 历史表启用态落库：这是下发唯一认的数据（scanLaunches 只取 is_enable=1 的行）。
 * saveScanChannels 是全量替换，所以先读全量、改启用态、再整体写回；*/
bool TemplateScanWidget::saveHistoryEnabled()
{
    if (!m_service) {
        return false;
    }

    QList<TemplateScanChannel> all = m_service->loadScanChannels(m_templateId, true);

    QHash<quint64, int> rowOfChip;      // chipKey → all 里的下标
    for (int i = 0; i < all.size(); ++i) {
        rowOfChip.insert(chipKey(ChipRef{all.at(i).deviceId, all.at(i).chip}), i);
    }

    for (int row = 0; row < m_historyModel->chipCount(); ++row) {
        const std::optional<ChipRef> chip = m_historyModel->chipAt(row);
        if (!chip.has_value()) {
            continue;
        }
        const auto it = rowOfChip.constFind(chipKey(chip.value()));
        if (it == rowOfChip.constEnd()) {
            continue;
        }
        all[it.value()].isEnable = m_historyModel->isEnabled(row);
    }

    return m_service->saveScanChannels(m_templateId, all, true);
}

bool TemplateScanWidget::save()
{
    if (!m_service) {
        return false;
    }
    if (!saveProfile()) {
        return false;
    }
    return saveHistoryEnabled();
}

/* 操作列只有一个"编辑"按钮：按行号取到该行芯片，打开通道编辑弹窗 */
void TemplateScanWidget::openChannelEditor(templatechannelmodel *model, int row)
{
    const std::optional<ChipRef> chip = model->chipAt(row);
    if (!chip.has_value()) {
        return;
    }

    TemplateChannelEditDialog dlg(m_service, m_templateId, chip.value(), this);
    if (dlg.exec() == QDialog::Accepted) {
        reload();       // 通道弹窗已落库，这里重新查库刷新
    }
}

void TemplateScanWidget::onOnlineOperationClicked(int row, const commonoperation &operation)
{
    if (operation.action() != commonoperation::Edit) {
        return;
    }
    openChannelEditor(m_onlineModel, row);
}

void TemplateScanWidget::onHistoryOperationClicked(int row, const commonoperation &operation)
{
    if (operation.action() != commonoperation::Edit) {
        return;
    }
    openChannelEditor(m_historyModel, row);
}

/* 双击行 = 打开编辑；启用列除外（双击勾选框会连带触发，容易误开弹窗） */
void TemplateScanWidget::onOnlineRowActivated(const QModelIndex &index)
{
    if (!index.isValid() || index.column() == templatechannelmodel::OperationColumn) {
        return;
    }
    openChannelEditor(m_onlineModel, index.row());
}

void TemplateScanWidget::onHistoryRowActivated(const QModelIndex &index)
{
    if (!index.isValid()
            || index.column() == templatechannelmodel::EnableColumn
            || index.column() == templatechannelmodel::OperationColumn) {
        return;
    }
    openChannelEditor(m_historyModel, index.row());
}