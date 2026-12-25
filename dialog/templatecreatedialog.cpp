#include "globalconfig.h"
#include "templatecreatedialog.h"
#include "ui_templatecreatedialog.h"

#include "dataservice.h"

#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

namespace {
// 弹窗尺寸占父窗口的比例，改这一个数即可调整大小（1.0 = 与父窗口等大）
constexpr qreal kDialogSizeRatio = GlobalConfig::kDialogRatioSmall;
}

TemplateCreateDialog::TemplateCreateDialog(DataService *service, QWidget *parent)
    : BaseDialog(parent)
    , ui(new Ui::TemplateCreateContent)
    , m_service(service)
{
    ui->setupUi(contentWidget());

    // 标题与“取消/确认”都在内容区里，外壳的标题行和按钮区不再重复显示
    setTitleVisible(false);
    setFooterVisible(false);
    setSizeRatio(kDialogSizeRatio);

    connect(ui->pushButton, &QPushButton::clicked,
            this, &TemplateCreateDialog::requestClose);
    connect(ui->pushButton_2, &QPushButton::clicked,
            this, &TemplateCreateDialog::onConfirm);

    ui->lineEdit->setFocus();
}

TemplateCreateDialog::~TemplateCreateDialog()
{
    delete ui;
}

void TemplateCreateDialog::onConfirm()
{
    if (!m_service) {
        return;
    }

    const QString name = ui->lineEdit->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("无法新增"),
                             QStringLiteral("请先填写模板名称。"));
        return;
    }

    TemplateInfo info;
    info.name = name;
    info.type = TemplateType::Scan;   // 只录名称：类型按扫描建（默认策略与条目由服务端补齐）

    if (!m_service->saveTemplate(info)) {
        QMessageBox::warning(this, QStringLiteral("新增失败"),
                             QStringLiteral("模板创建失败，请检查数据库连接。"));
        return;
    }

    accept();
}