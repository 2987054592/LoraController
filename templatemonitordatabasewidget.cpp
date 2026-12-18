#include "templatemonitordatabasewidget.h"
#include "ui_templatemonitordatabasewidget.h"

TemplateMonitorDatabaseWidget::TemplateMonitorDatabaseWidget(DataService *service, qint64 templateId,
                                                             QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TemplateMonitorDatabaseWidget)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(this);
}

TemplateMonitorDatabaseWidget::~TemplateMonitorDatabaseWidget()
{
    delete ui;
}

void TemplateMonitorDatabaseWidget::setTemplateId(qint64 templateId)
{
    m_templateId = templateId;
}

void TemplateMonitorDatabaseWidget::reload()
{
}

bool TemplateMonitorDatabaseWidget::save()
{
    return true;
}