#include "templateguardwidget.h"
#include "ui_templateguardwidget.h"

#include "dataservice.h"
#include "templateguardaddedwidget.h"
#include "templatemonitordatabasewidget.h"
#include "templatemonitorhistorywidget.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QMessageBox>
#include <QVBoxLayout>

TemplateGuardWidget::TemplateGuardWidget(DataService *service, qint64 templateId,
                                         QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TemplateGuardWidget)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(this);

    initStrategy();
    initTabs();
}

TemplateGuardWidget::~TemplateGuardWidget()
{
    delete ui;
}

/* 三个页签与重点监测页一致：历史复用（来源是重点监测+控守，添加到 template_guard）、
 * 数据库占位、已添加为控守条目表 */
void TemplateGuardWidget::initTabs()
{
    auto *historyLayout = new QVBoxLayout(ui->tab);
    historyLayout->setContentsMargins(0, 0, 0, 0);
    m_historyWidget = new TemplateMonitorHistoryWidget(
                m_service, m_templateId, ui->tab, HistoryTarget::Guard);
    historyLayout->addWidget(m_historyWidget);

    auto *databaseLayout = new QVBoxLayout(ui->tab_2);
    databaseLayout->setContentsMargins(0, 0, 0, 0);
    m_databaseWidget = new TemplateMonitorDatabaseWidget(m_service, m_templateId, ui->tab_2);
    databaseLayout->addWidget(m_databaseWidget);

    auto *addedLayout = new QVBoxLayout(ui->tab_3);
    addedLayout->setContentsMargins(0, 0, 0, 0);
    m_addedWidget = new TemplateGuardAddedWidget(m_service, m_templateId, ui->tab_3);
    addedLayout->addWidget(m_addedWidget);

    connect(m_historyWidget, &TemplateMonitorHistoryWidget::itemAdded, this, [this]() {
        if (m_addedWidget) {
            m_addedWidget->reload();
        }
        ui->tabWidget->setCurrentWidget(ui->tab_3);
    });
}

void TemplateGuardWidget::initStrategy()
{
    for (QDoubleSpinBox *box : { ui->spinBox, ui->spinBox_2, ui->spinBox_3 }) {
        box->setDecimals(0);
        box->setSingleStep(1);
    }
    ui->spinBox->setRange(0, 1440);        // 自动采集 时间窗（分钟）
    ui->spinBox_2->setRange(0, 99);        // 次数阈值
    ui->spinBox_3->setRange(0, 999);       // 采集轮数（0=无限）

    connect(ui->checkBox, &QCheckBox::toggled, this, [this](bool on) {
        ui->spinBox->setEnabled(on);
        ui->spinBox_2->setEnabled(on);
        ui->spinBox_3->setEnabled(on);
    });
}

void TemplateGuardWidget::loadProfile()
{
    if (!m_service) {
        return;
    }
    const TemplateGuardProfile profile = m_service->loadGuardProfile(m_templateId);

    ui->checkBox->setChecked(profile.isAutoCollect);
    ui->spinBox->setValue(double(profile.acTimeMin));
    ui->spinBox_2->setValue(double(profile.acCount));
    ui->spinBox_3->setValue(double(profile.execTimes));
    ui->spinBox->setEnabled(profile.isAutoCollect);
    ui->spinBox_2->setEnabled(profile.isAutoCollect);
    ui->spinBox_3->setEnabled(profile.isAutoCollect);
}

bool TemplateGuardWidget::saveProfile()
{
    if (!m_service) {
        return false;
    }

    TemplateGuardProfile profile = m_service->loadGuardProfile(m_templateId);
    profile.templateId = m_templateId;
    profile.isAutoCollect = ui->checkBox->isChecked();
    profile.acTimeMin = quint32(qRound(ui->spinBox->value()));
    profile.acCount = quint32(qRound(ui->spinBox_2->value()));
    profile.execTimes = quint16(qRound(ui->spinBox_3->value()));

    if (!m_service->saveGuardProfile(profile)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("模板策略写入失败，请检查数据库连接。"));
        return false;
    }
    return true;
}

void TemplateGuardWidget::setTemplateId(qint64 templateId)
{
    m_templateId = templateId;
    if (m_historyWidget) {
        m_historyWidget->setTemplateId(templateId);
    }
    if (m_databaseWidget) {
        m_databaseWidget->setTemplateId(templateId);
    }
    if (m_addedWidget) {
        m_addedWidget->setTemplateId(templateId);
    }
}

void TemplateGuardWidget::reload()
{
    loadProfile();
    if (m_historyWidget) {
        m_historyWidget->reload();
    }
    if (m_databaseWidget) {
        m_databaseWidget->reload();
    }
    if (m_addedWidget) {
        m_addedWidget->reload();
    }
}

bool TemplateGuardWidget::save()
{
    bool ok = saveProfile();
    if (m_historyWidget) {
        ok = m_historyWidget->save() && ok;
    }
    if (m_databaseWidget) {
        ok = m_databaseWidget->save() && ok;
    }
    if (m_addedWidget) {
        ok = m_addedWidget->save() && ok;
    }
    return ok;
}
