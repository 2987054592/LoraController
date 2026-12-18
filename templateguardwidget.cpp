#include "templateguardwidget.h"
#include "ui_templateguardwidget.h"

TemplateGuardWidget::TemplateGuardWidget(DataService *service, qint64 templateId,
                                         QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TemplateGuardWidget)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(this);
}

TemplateGuardWidget::~TemplateGuardWidget()
{
    delete ui;
}

void TemplateGuardWidget::setTemplateId(qint64 templateId)
{
    m_templateId = templateId;
}

void TemplateGuardWidget::reload()
{
}

bool TemplateGuardWidget::save()
{
    return true;
}