#ifndef TEMPLATECREATEDIALOG_H
#define TEMPLATECREATEDIALOG_H

#include "basedialog.h"

class DataService;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateCreateContent;
}
QT_END_NAMESPACE

// 新增模板弹窗：只录入模板名称。
// 类型默认按“扫描”建（TemplateService 会在事务里补齐该类默认策略与默认条目，建完即可启动）。
class TemplateCreateDialog : public BaseDialog
{
    Q_OBJECT
public:
    explicit TemplateCreateDialog(DataService *service, QWidget *parent = nullptr);
    ~TemplateCreateDialog() override;

protected:
    void onConfirm() override;   // 校验名称 + 落库，成功才关闭

private:
    Ui::TemplateCreateContent *ui = nullptr;
    DataService *m_service = nullptr;
};

#endif // TEMPLATECREATEDIALOG_H