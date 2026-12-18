#ifndef TEMPLATEMONITORADDDIALOG_H
#define TEMPLATEMONITORADDDIALOG_H

#include "basedialog.h"

class DataService;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateMonitorAddContent;
}
QT_END_NAMESPACE

// 重点监测"已添加"页的"手动添加"弹窗：录入一条监测条目的 RX 参数。
// 取消/确认按钮在内容区 .ui 里，外壳只保留标题。
class TemplateMonitorAddDialog : public BaseDialog
{
    Q_OBJECT
public:
    explicit TemplateMonitorAddDialog(DataService *service, qint64 templateId,
                                      QWidget *parent = nullptr);
    ~TemplateMonitorAddDialog() override;

protected:
    void onConfirm() override;

private:
    void initUi();
    quint8 buildCrMask() const;         // CR1~CR4 勾选框 → crMask 位图

    Ui::TemplateMonitorAddContent *ui = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
};

#endif // TEMPLATEMONITORADDDIALOG_H