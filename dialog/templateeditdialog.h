#ifndef TEMPLATEEDITDIALOG_H
#define TEMPLATEEDITDIALOG_H

#include "basedialog.h"
#include "tasktemplate.h"

class AppService;
class DataService;
class QShowEvent;
class TemplateGuardWidget;
class TemplateMonitorWidget;
class TemplateScanWidget;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateEditContent;
}
QT_END_NAMESPACE

// 编辑模板弹窗：顶部是模板身份（名称 / 类型 / 三个按钮），下方按类型切页：
//   扫描     → TemplateScanWidget（策略 + 在线表 + 历史表）
//   重点监测 → TemplateMonitorWidget（策略 + 三个页签面板）
//   控守     → TemplateGuardWidget
// 弹窗本身只管身份落库与页面切换，各类型页面的参数读写由各自 widget 负责。
class TemplateEditDialog : public BaseDialog
{
    Q_OBJECT
public:
    explicit TemplateEditDialog(AppService *appService, DataService *service,
                                qint64 templateId, QWidget *parent = nullptr);
    ~TemplateEditDialog() override;

protected:
    // 确认 = 保存模板身份 + 当前类型页面的参数，全部落库后关闭
    void onConfirm() override;
    // 每次打开都重新查库，保证看到的是库里最新状态（弹窗复用也不会看到旧数据）
    void showEvent(QShowEvent *event) override;

private:
    void initPages();
    void initHeaderArea();
    void loadIdentity();
    void reloadAll();
    bool saveIdentity();
    bool saveActivePage();
    bool saveAll();

    // 当前下拉选中的模板类型
    TemplateType currentType() const;
    // 按类型切到对应页面
    void syncTypePage();
    // 重载当前页面的数据（占位页没有数据，直接跳过）
    void reloadActivePage();

    void onRenameClicked();
    void onDeleteClicked();

    Ui::TemplateEditContent *ui = nullptr;
    AppService *m_appService = nullptr;   // 使用，不拥有（在线芯片异步门面）
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
    TemplateScanWidget *m_scanWidget = nullptr;
    TemplateMonitorWidget *m_monitorWidget = nullptr;
    TemplateGuardWidget *m_guardWidget = nullptr;
};

#endif // TEMPLATEEDITDIALOG_H