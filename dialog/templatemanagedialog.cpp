#include "templatemanagedialog.h"
#include "ui_templatemanagedialog.h"

#include "centeredcheckdelegate.h"
#include "ctable.h"
#include "appservice.h"
#include "dataservice.h"
#include "templatecreatedialog.h"
#include "templateeditdialog.h"
#include "templatemodel.h"
#include "toastdialog.h"

#include <QComboBox>
#include <QDateTime>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

#include <optional>

TemplateManagerDialog::TemplateManagerDialog(AppService *appService, DataService *service,
                                             QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::contentRoot)
    , m_appService(appService)
    , m_service(service)
{
    ui->setupUi(contentWidget());

    // 标题与“确认”已在内容区里排好，外壳的标题行和按钮区不再重复显示
    setTitleVisible(false);
    setFooterVisible(false);

    // 类型下拉：-1 表示不按类型过滤
    ui->comboBox->addItem(QStringLiteral("全部类型"), -1);
    ui->comboBox->addItem(QStringLiteral("扫描"), static_cast<int>(TemplateType::Scan));
    ui->comboBox->addItem(QStringLiteral("重点监测"), static_cast<int>(TemplateType::Primary));
    ui->comboBox->addItem(QStringLiteral("控守"), static_cast<int>(TemplateType::DMRx));

    initTable();

    connect(ui->pushButton, &QPushButton::clicked,
            this, &TemplateManagerDialog::onFilterClicked);
    connect(ui->pushButton_2, &QPushButton::clicked,
            this, &TemplateManagerDialog::onShowAllClicked);
    connect(ui->pushButton_3, &QPushButton::clicked,
            this, &TemplateManagerDialog::onCreateClicked);
    connect(ui->pushButton_4, &QPushButton::clicked,
            this, &TemplateManagerDialog::requestClose);

    reload();
}

TemplateManagerDialog::~TemplateManagerDialog()
{
    delete ui;
}

void TemplateManagerDialog::initTable()
{
    m_model = new templatemodel(this);
    ui->tableView->bindModel(m_model);

    // 列宽由 CTable 按内容自动算（勾选列不会再被拉得和名称列一样宽）
    ui->tableView->setItemDelegateForColumn(templatemodel::ShortcutColumn,
                                            new CenteredCheckDelegate(ui->tableView));
    ui->tableView->setOperations({
        { commonoperation::Start, QStringLiteral("启动") },
        { commonoperation::Edit,  QStringLiteral("编辑") },
    }, templatemodel::OperationColumn);

    connect(m_model, &templatemodel::shortcutToggled,
            this, &TemplateManagerDialog::onShortcutToggled);
    connect(ui->tableView, &CTable::operationClicked,
            this, &TemplateManagerDialog::onOperationClicked);
}

void TemplateManagerDialog::reload()
{
    m_all = m_service ? m_service->templateList() : QList<TemplateInfo>();
    applyFilter();
}

/* 按名称（包含）+ 类型筛出子集交给模型；勾选/启动/编辑都靠模型行号取模板 id */
void TemplateManagerDialog::applyFilter()
{
    const QString nameKey = ui->lineEdit->text().trimmed();
    const int typeKey = ui->comboBox->currentData().toInt();

    QList<TemplateInfo> filtered;
    for (const TemplateInfo &tpl : m_all) {
        if (!nameKey.isEmpty() && !tpl.name.contains(nameKey, Qt::CaseInsensitive)) {
            continue;
        }
        if (typeKey >= 0 && static_cast<int>(tpl.type) != typeKey) {
            continue;
        }
        filtered.append(tpl);
    }

    m_model->setTemplates(filtered);
}

void TemplateManagerDialog::onFilterClicked()
{
    applyFilter();
}

void TemplateManagerDialog::onShowAllClicked()
{
    ui->lineEdit->clear();
    ui->comboBox->setCurrentIndex(0);
    reload();
}

/* 新增走独立弹窗（名称/类型在那里录入），本页的名称框只做搜索 */
void TemplateManagerDialog::onCreateClicked()
{
    if (!m_service) {
        return;
    }

    TemplateCreateDialog dlg(m_service, this);
    if (dlg.exec() == QDialog::Accepted) {
        reload();
    }
}

/* 快速启动开关：改完即落库，失败回滚勾选态并提示 */
void TemplateManagerDialog::onShortcutToggled(int row, bool on)
{
    if (!m_service) {
        return;
    }

    const std::optional<TemplateInfo> current = m_model->templateAt(row);
    if (!current) {
        return;
    }

    TemplateInfo info = *current;
    info.isShortcut = on;

    if (!m_service->saveTemplate(info)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("快速启动状态保存失败，请检查数据库连接。"));
        m_model->setShortcut(row, !on);
        return;
    }

    // 落库成功：同步“最后修改时间”，并刷新全量缓存避免后续筛选重建时用旧值
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_model->setShortcut(row, on, now);
    for (TemplateInfo &cached : m_all) {
        if (cached.id == info.id) {
            cached.isShortcut = on;
            cached.updatedAt = now;
            break;
        }
    }
}

void TemplateManagerDialog::onOperationClicked(int row, const commonoperation &operation)
{
    switch (operation.action()) {
    case commonoperation::Start:
        startTemplateAt(row);
        break;
    case commonoperation::Edit:
        editTemplateAt(row);
        break;
    default:
        break;
    }
}

/* 启动：走 AppService::startTemplateByIdAsync（候选/在线校验在任务门面，T4 执行），失败原因透出 */
void TemplateManagerDialog::startTemplateAt(int row)
{
    if (!m_appService) {
        return;
    }

    const std::optional<TemplateInfo> tpl = m_model->templateAt(row);
    if (!tpl) {
        return;
    }

    const QString name = tpl->name;
    m_appService->startTemplateByIdAsync(
        tpl->id,
        [this, name](qint64 tplId, const QString &error) {
            if (tplId <= 0) {
                QMessageBox::warning(this, QStringLiteral("启动失败"),
                    error.isEmpty()
                        ? QStringLiteral("模板「%1」启动失败：模板不存在、条目为空或当前没有可用芯片。")
                              .arg(name)
                        : error);
                return;
            }

            // 启动成功给个非阻塞提示，2s 后自动消失，不打断继续操作
            ToastDialog::showToast(QStringLiteral("模板「%1」已启动").arg(name), true, this);
        });
}

/* 编辑：打开编辑弹窗改名称，关闭后刷新列表 */
void TemplateManagerDialog::editTemplateAt(int row)
{
    if (!m_service) {
        return;
    }

    const std::optional<TemplateInfo> tpl = m_model->templateAt(row);
    if (!tpl) {
        return;
    }

    // 在线表（设备层数据）与历史表（DB 数据）分属两个门面，一并传给编辑弹窗
    TemplateEditDialog dlg(m_appService, m_service, tpl->id, this);
    if (dlg.exec() == QDialog::Accepted) {
        reload();
    }
}