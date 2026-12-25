#include "utils.h"
#include "templateguardaddedwidget.h"
#include "ui_templateguardaddedwidget.h"

#include "centeredcheckdelegate.h"
#include "commonoperation.h"
#include "ctable.h"
#include "dataservice.h"
#include "pagehelper.h"
#include "templateguardadddialog.h"
#include "templateguardaddedmodel.h"
#include "templateservice.h"

#include <optional>

TemplateGuardAddedWidget::TemplateGuardAddedWidget(DataService *service, qint64 templateId,
                                                   QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TemplateGuardAddedWidget)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(this);
    initTable();
    initPageHelper();

    connect(ui->pushButton, &QPushButton::clicked, this, [this]() {
        if (!m_service || m_templateId <= 0) {
            return;
        }
        TemplateGuardAddDialog dialog(m_service, m_templateId, this);
        if (dialog.exec() == QDialog::Accepted) {
            reload();
        }
    });
}

TemplateGuardAddedWidget::~TemplateGuardAddedWidget()
{
    delete ui;
}

void TemplateGuardAddedWidget::setTemplateId(qint64 templateId)
{
    m_templateId = templateId;
}

void TemplateGuardAddedWidget::initTable()
{
    m_model = new templateguardaddedmodel(this);
    ui->tableView->bindModel(m_model);

    ui->tableView->setOperations({
        { commonoperation::Delete, QStringLiteral("删除") },
    }, templateguardaddedmodel::OperationColumn);

    ui->tableView->setItemDelegateForColumn(templateguardaddedmodel::EnableColumn,
                                            new CenteredCheckDelegate(ui->tableView));

    connect(ui->tableView, &CTable::operationClicked,
            this, &TemplateGuardAddedWidget::onOperationClicked);

    connect(m_model, &templateguardaddedmodel::enabledToggled,
            this, [this](int row, bool on) {
        if (!m_service) {
            return;
        }
        const std::optional<TemplateGuardItem> item = m_model->rowAt(row);
        if (!item.has_value() || item->id < 0) {
            return;
        }
        m_service->setGuardItemEnabled(item->id, on);
    });
}

void TemplateGuardAddedWidget::initPageHelper()
{
    ui->widget->setComboxItem(QStringLiteral("10/页"), 10);
    ui->widget->setComboxItem(QStringLiteral("20/页"), 20);
    ui->widget->setComboxItem(QStringLiteral("50/页"), 50);
    ui->widget->setComboxItem(QStringLiteral("100/页"), 100);

    connect(ui->widget, &pagehelper::pageSizeChanged, this, [this](int size) {
        if (size <= 0) {
            return;
        }
        m_pageSize = size;
        m_page = 1;
        loadPage();
    });
    connect(ui->widget, &pagehelper::preVPageRequested,
            this, [this]() { setPage(m_page - 1); });
    connect(ui->widget, &pagehelper::nextPageRequested,
            this, [this]() { setPage(m_page + 1); });
    connect(ui->widget, &pagehelper::pageJumpRequested,
            this, [this](int page) { setPage(page); });
}

int TemplateGuardAddedWidget::pageCount() const
{
    return Utils::pageCount(m_totalCount, m_pageSize);
}

void TemplateGuardAddedWidget::setPage(int page)
{
    const int target = qBound(1, page, pageCount());
    if (target == m_page) {
        return;
    }
    m_page = target;
    loadPage();
}

void TemplateGuardAddedWidget::reload()
{
    m_page = 1;
    loadPage();
}

void TemplateGuardAddedWidget::loadPage()
{
    if (!m_service) {
        m_model->clearRows();
        m_totalCount = 0;
        ui->widget->setPageRange(1, 1);
        return;
    }

    if (m_templateId > 0) {
        TemplateInfo info;
        if (m_service->loadTemplate(m_templateId, info)) {
            m_model->setSyncWord(info.syncWord);
        }
    }

    m_totalCount = (m_templateId > 0) ? m_service->guardItemCount(m_templateId) : 0;
    m_page = qBound(1, m_page, pageCount());

    QList<TemplateGuardItem> rows;
    if (m_totalCount > 0) {
        rows = m_service->guardItemPage(m_templateId,
                                        (m_page - 1) * m_pageSize, m_pageSize);
    }

    m_model->setRows(rows);
    ui->widget->setPageRange(m_page, pageCount());
}

void TemplateGuardAddedWidget::onOperationClicked(int row, const commonoperation &operation)
{
    if (operation.action() == commonoperation::Delete) {
        deleteRow(row);
    }
}

void TemplateGuardAddedWidget::deleteRow(int row)
{
    if (!m_service) {
        return;
    }
    const std::optional<TemplateGuardItem> item = m_model->rowAt(row);
    if (!item.has_value() || item->id < 0) {
        return;
    }
    if (!m_service->removeGuardItem(item->id)) {
        return;
    }
    loadPage();
}

bool TemplateGuardAddedWidget::save()
{
    return true;
}
