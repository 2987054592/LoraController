#include "templatemonitorwidget.h"
#include "ui_templatemonitorwidget.h"

#include "dataservice.h"
#include "templatemonitoraddedwidget.h"
#include "templatemonitordatabasewidget.h"
#include "templatemonitorhistorywidget.h"
#include "templatemonscanparamdialog.h"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QMessageBox>
#include <QVBoxLayout>

TemplateMonitorWidget::TemplateMonitorWidget(DataService *service, qint64 templateId,
                                             QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TemplateMonitorWidget)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(this);

    initStrategy();
    initTabs();
}

TemplateMonitorWidget::~TemplateMonitorWidget()
{
    delete ui;
}

/* 三个页签各挂一个独立面板，页签内布局与数据都由各自 widget 负责 */
void TemplateMonitorWidget::initTabs()
{
    auto *historyLayout = new QVBoxLayout(ui->tab);
    historyLayout->setContentsMargins(0, 0, 0, 0);
    m_historyWidget = new TemplateMonitorHistoryWidget(m_service, m_templateId, ui->tab);
    historyLayout->addWidget(m_historyWidget);

    auto *databaseLayout = new QVBoxLayout(ui->tab_2);
    databaseLayout->setContentsMargins(0, 0, 0, 0);
    m_databaseWidget = new TemplateMonitorDatabaseWidget(m_service, m_templateId, ui->tab_2);
    databaseLayout->addWidget(m_databaseWidget);

    auto *addedLayout = new QVBoxLayout(ui->tab_3);
    addedLayout->setContentsMargins(0, 0, 0, 0);
    m_addedWidget = new TemplateMonitorAddedWidget(m_service, m_templateId, ui->tab_3);
    addedLayout->addWidget(m_addedWidget);

    // 历史页"添加到模板"= 把该条记录追加进 template_monitor，
    // 追加完直接切到"已添加"页并重查，否则用户看不出按钮生效了
    connect(m_historyWidget, &TemplateMonitorHistoryWidget::itemAdded, this, [this]() {
        if (m_addedWidget) {
            m_addedWidget->reload();
        }
        ui->tabWidget->setCurrentWidget(ui->tab_3);
    });
}

/* 策略输入区：范围与开关联动 */
void TemplateMonitorWidget::initStrategy()
{
    // 三项都是整数语义（分钟 / 次），小数位设 0，避免控件默认显示 0.00
    for (QDoubleSpinBox *box : { ui->spinBox, ui->spinBox_2, ui->spinBox_3 }) {
        box->setDecimals(0);
        box->setSingleStep(1);
    }
    ui->spinBox->setRange(0, 1440);        // 自动控守 时间窗（分钟）
    ui->spinBox_2->setRange(0, 99);        // 自动控守 次数阈值
    ui->spinBox_3->setRange(0, 99);        // 数据采集次数

    connect(ui->checkBox, &QCheckBox::toggled, this, [this](bool on) {
        ui->spinBox->setEnabled(on);
        ui->spinBox_2->setEnabled(on);
        ui->spinBox_3->setEnabled(on);
    });

    // 重点扫描配置（template_monitor_scan_param，1:1 模板）
    connect(ui->pushButton, &QPushButton::clicked, this, [this]() {
        TemplateMonScanParamDialog dlg(m_service, m_templateId, this);
        dlg.exec();
    });
}

/* 策略区回填（template_monitor_profile） */
void TemplateMonitorWidget::loadProfile()
{
    if (!m_service) {
        return;
    }
    const TemplateMonitorProfile profile = m_service->loadMonitorProfile(m_templateId);

    ui->checkBox->setChecked(profile.isAutoGuard);
    ui->spinBox->setValue(double(profile.acTimeMin));
    ui->spinBox_2->setValue(double(profile.acDetectCount));
    ui->spinBox_3->setValue(double(profile.acCount));
    ui->spinBox->setEnabled(profile.isAutoGuard);
    ui->spinBox_2->setEnabled(profile.isAutoGuard);
    ui->spinBox_3->setEnabled(profile.isAutoGuard);
}

/* 策略落库：以库里现有值为底，只改界面上这几项 */
bool TemplateMonitorWidget::saveProfile()
{
    if (!m_service) {
        return false;
    }

    TemplateMonitorProfile profile = m_service->loadMonitorProfile(m_templateId);
    profile.templateId = m_templateId;
    profile.isAutoGuard = ui->checkBox->isChecked();
    // value() 是 double：小数位已设为 0，取整只是把类型转回整型语义
    profile.acTimeMin = quint32(qRound(ui->spinBox->value()));
    profile.acDetectCount = quint32(qRound(ui->spinBox_2->value()));
    profile.acCount = quint32(qRound(ui->spinBox_3->value()));

    if (!m_service->saveMonitorProfile(profile)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("模板策略写入失败，请检查数据库连接。"));
        return false;
    }
    return true;
}

void TemplateMonitorWidget::setTemplateId(qint64 templateId)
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

void TemplateMonitorWidget::reload()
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

bool TemplateMonitorWidget::save()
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