#ifndef TEMPLATEGUARDWIDGET_H
#define TEMPLATEGUARDWIDGET_H

#include <QWidget>

class DataService;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateGuardWidget;
}
QT_END_NAMESPACE

// 控守模板的参数面板（占位骨架，界面布局在 templateguardwidget.ui 里自行设计）。
// 与 TemplateScanWidget 保持同一套对外入口：setTemplateId / reload / save，
// 供 TemplateEditDialog 切页时统一调用。
class TemplateGuardWidget : public QWidget
{
    Q_OBJECT
public:
    explicit TemplateGuardWidget(DataService *service, qint64 templateId,
                                 QWidget *parent = nullptr);
    ~TemplateGuardWidget() override;

    // 模板切换后重挂模板 id（删除模板时 id 会变成 -1）
    void setTemplateId(qint64 templateId);
    // 每次切到本页 / 打开弹窗都重查一遍库
    void reload();
    // 本页参数落库
    bool save();

private:
    Ui::TemplateGuardWidget *ui = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
};

#endif // TEMPLATEGUARDWIDGET_H