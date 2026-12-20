#ifndef TEMPLATEGUARDADDDIALOG_H
#define TEMPLATEGUARDADDDIALOG_H

#include "basedialog.h"

class DataService;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateGuardAddContent;
}
QT_END_NAMESPACE

// 控守"已添加"页的"手动添加"弹窗：录入一条控守条目。
// 控守参数都是唯一固定值（单 CR、单数据长度），不能写范围。
class TemplateGuardAddDialog : public BaseDialog
{
    Q_OBJECT
public:
    explicit TemplateGuardAddDialog(DataService *service, qint64 templateId,
                                    QWidget *parent = nullptr);
    ~TemplateGuardAddDialog() override;

protected:
    void onConfirm() override;

private:
    void initUi();

    Ui::TemplateGuardAddContent *ui = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
};

#endif // TEMPLATEGUARDADDDIALOG_H
