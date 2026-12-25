#include "globalconfig.h"
#include "templateeditdialog.h"
#include "ui_templateeditdialog.h"

#include "appservice.h"
#include "dataservice.h"
#include "templateguardwidget.h"
#include "templatemonitorwidget.h"
#include "templatescanwidget.h"

#include <QComboBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace {

// 模板类型下拉的顺序与 TemplateType 的枚举值一致，用 userData 存枚举值
struct TypeEntry {
    TemplateType type;
    const char  *text;
};

const TypeEntry kTypeEntries[] = {
    { TemplateType::Scan,    "扫描" },
    { TemplateType::Primary, "重点监测" },
    { TemplateType::DMRx,    "控守" },
};

} // namespace

TemplateEditDialog::TemplateEditDialog(AppService *appService, DataService *service,
                                       qint64 templateId, QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::TemplateEditContent)
    , m_appService(appService)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(contentWidget());

    setTitle(QStringLiteral("编辑模板"));
    setSizeRatio(GlobalConfig::kDialogRatioFull);
    setCancelVisible(false);

    initPages();
    initHeaderArea();
    // 数据不在这里读：统一放到 showEvent，每次打开都重新查一遍库
}

TemplateEditDialog::~TemplateEditDialog()
{
    delete ui;
}

void TemplateEditDialog::showEvent(QShowEvent *event)
{
    BaseDialog::showEvent(event);
    reloadAll();        // 每次打开都查库（身份 + 当前类型页面的参数）
}

/* 三个类型页各挂一个独立 widget：页面顺序与下拉顺序一致（Scan / Primary / DMRx） */
void TemplateEditDialog::initPages()
{
    auto *scanLayout = new QVBoxLayout(ui->scanPage);
    scanLayout->setContentsMargins(0, 0, 0, 0);
    m_scanWidget = new TemplateScanWidget(m_appService, m_service,
                                          m_templateId, ui->scanPage);
    scanLayout->addWidget(m_scanWidget);

    auto *monitorLayout = new QVBoxLayout(ui->monitorPage);
    monitorLayout->setContentsMargins(0, 0, 0, 0);
    m_monitorWidget = new TemplateMonitorWidget(m_service, m_templateId, ui->monitorPage);
    monitorLayout->addWidget(m_monitorWidget);

    auto *guardLayout = new QVBoxLayout(ui->guardPage);
    guardLayout->setContentsMargins(0, 0, 0, 0);
    m_guardWidget = new TemplateGuardWidget(m_service, m_templateId, ui->guardPage);
    guardLayout->addWidget(m_guardWidget);
}

/* 顶部身份区：类型下拉与按钮接线；策略输入都在各类型页面里。 */
void TemplateEditDialog::initHeaderArea()
{
    ui->comboBox->clear();
    for (const TypeEntry &entry : kTypeEntries) {
        ui->comboBox->addItem(QString::fromUtf8(entry.text), int(entry.type));
    }

    // 下拉填充完再接线，避免 addItem 触发的首次信号把页面提前刷一遍
    connect(ui->comboBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                syncTypePage();
                reloadActivePage();
            });

    connect(ui->pushButton, &QPushButton::clicked, this, &TemplateEditDialog::onRenameClicked);
    connect(ui->pushButton_2, &QPushButton::clicked, this, &TemplateEditDialog::onDeleteClicked);
    // 顶部"保存"与底部"确定"是同一套逻辑，都走 onConfirm（保存并关闭）
    connect(ui->pushButton_3, &QPushButton::clicked, this, &TemplateEditDialog::onConfirm);
}

TemplateType TemplateEditDialog::currentType() const
{
    return TemplateType(ui->comboBox->currentData().toInt());
}

void TemplateEditDialog::syncTypePage()
{
    switch (currentType()) {
    case TemplateType::Primary:
        ui->stackedWidget->setCurrentWidget(ui->monitorPage);
        break;
    case TemplateType::DMRx:
        ui->stackedWidget->setCurrentWidget(ui->guardPage);
        break;
    default:
        ui->stackedWidget->setCurrentWidget(ui->scanPage);
        break;
    }
}

void TemplateEditDialog::reloadActivePage()
{
    switch (currentType()) {
    case TemplateType::Primary:
        if (m_monitorWidget) {
            m_monitorWidget->reload();
        }
        break;
    case TemplateType::DMRx:
        if (m_guardWidget) {
            m_guardWidget->reload();
        }
        break;
    default:
        if (m_scanWidget) {
            m_scanWidget->reload();
        }
        break;
    }
}

void TemplateEditDialog::reloadAll()
{
    loadIdentity();
    syncTypePage();
    reloadActivePage();
}

/* 身份区：模板名称 + 类型下拉；标题行显示当前模板名 */
void TemplateEditDialog::loadIdentity()
{
    TemplateInfo info;
    if (!m_service || !m_service->loadTemplate(m_templateId, info)) {
        return;
    }

    ui->label->setText(QStringLiteral("模板详情 - %1").arg(info.name));
    ui->lineEdit->setText(info.name);

    // 回填类型时屏蔽信号：切页与刷新由 reloadAll 统一做，避免同一份数据查两遍
    const int index = ui->comboBox->findData(int(info.type));
    const QSignalBlocker blocker(ui->comboBox);
    ui->comboBox->setCurrentIndex(index >= 0 ? index : 0);
}

/* 身份落库：名称 + 类型。以库里现有身份为底，避免把 sync_word / 快速启动覆盖掉 */
bool TemplateEditDialog::saveIdentity()
{
    if (!m_service) {
        return false;
    }

    const QString name = ui->lineEdit->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("无法保存"),
                             QStringLiteral("模板名称不能为空。"));
        return false;
    }

    TemplateInfo info;
    if (!m_service->loadTemplate(m_templateId, info)) {
        QMessageBox::warning(this, QStringLiteral("无法保存"),
                             QStringLiteral("读取模板失败，请检查数据库连接。"));
        return false;
    }

    info.name = name;
    info.type = currentType();

    if (!m_service->saveTemplate(info)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("模板信息写入失败，请检查数据库连接。"));
        return false;
    }

    ui->label->setText(QStringLiteral("模板详情 - %1").arg(info.name));
    return true;
}

/* 参数落库：只写当前类型页面的数据，别的类型的表不碰 */
bool TemplateEditDialog::saveActivePage()
{
    switch (currentType()) {
    case TemplateType::Primary:
        return m_monitorWidget ? m_monitorWidget->save() : true;
    case TemplateType::DMRx:
        return m_guardWidget ? m_guardWidget->save() : true;
    default:
        return m_scanWidget ? m_scanWidget->save() : true;
    }
}

bool TemplateEditDialog::saveAll()
{
    if (!m_service) {
        return false;
    }
    if (!saveIdentity()) {
        return false;
    }
    return saveActivePage();
}

void TemplateEditDialog::onConfirm()
{
    if (saveAll()) {
        accept();
    }
}

/* 重命名：只改名称，落库后刷新标题行 */
void TemplateEditDialog::onRenameClicked()
{
    if (!saveIdentity()) {
        return;
    }
    QMessageBox::information(this, QStringLiteral("重命名"),
                             QStringLiteral("模板名称已更新。"));
}

/* 删除预设：连带清理该模板的三类条目，成功后关闭弹窗让上层刷新列表 */
void TemplateEditDialog::onDeleteClicked()
{
    if (!m_service) {
        return;
    }

    const auto answer = QMessageBox::question(
                this, QStringLiteral("删除预设"),
                QStringLiteral("确定删除模板「%1」及其全部参数吗？").arg(ui->lineEdit->text()),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }

    if (!m_service->removeTemplate(m_templateId)) {
        QMessageBox::warning(this, QStringLiteral("删除失败"),
                             QStringLiteral("模板删除失败，请检查数据库连接。"));
        return;
    }

    m_templateId = -1;
    if (m_scanWidget) {
        m_scanWidget->setTemplateId(m_templateId);
    }
    if (m_monitorWidget) {
        m_monitorWidget->setTemplateId(m_templateId);
    }
    if (m_guardWidget) {
        m_guardWidget->setTemplateId(m_templateId);
    }
    accept();       // 关闭并让上层 reload
}