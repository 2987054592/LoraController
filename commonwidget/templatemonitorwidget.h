#ifndef TEMPLATEMONITORWIDGET_H
#define TEMPLATEMONITORWIDGET_H

#include <QWidget>

class DataService;
class TemplateMonitorAddedWidget;
class TemplateMonitorDatabaseWidget;
class TemplateMonitorHistoryWidget;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateMonitorWidget;
}
QT_END_NAMESPACE

// 重点监测模板的参数面板（顶部策略区 + 历史/数据库/已添加三个页签）。
// 与 TemplateScanWidget 保持同一套对外入口：setTemplateId / reload / save，
// 供 TemplateEditDialog 切页时统一调用。
// 顶部策略控件与 TemplateMonitorProfile 一一对应：
//   自动控守 checkBox → isAutoGuard，spinBox 分钟 → acTimeMin，
//   spinBox_2 次 → acDetectCount，spinBox_3 数据采集次数 → acCount
class TemplateMonitorWidget : public QWidget
{
    Q_OBJECT
public:
    explicit TemplateMonitorWidget(DataService *service, qint64 templateId,
                                   QWidget *parent = nullptr);
    ~TemplateMonitorWidget() override;

    // 模板切换后重挂模板 id（删除模板时 id 会变成 -1）
    void setTemplateId(qint64 templateId);
    // 每次切到本页 / 打开弹窗都重查一遍库
    void reload();
    // 本页参数落库
    bool save();

private:
    void initTabs();
    // 策略输入区：范围与开关联动（自动控守关掉后阈值输入就没有意义）
    void initStrategy();
    // 策略区回填（template_monitor_profile）
    void loadProfile();
    // 策略落库：以库里现有值为底，只改界面上这几项
    bool saveProfile();

    Ui::TemplateMonitorWidget *ui = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
    TemplateMonitorHistoryWidget *m_historyWidget = nullptr;
    TemplateMonitorDatabaseWidget *m_databaseWidget = nullptr;
    TemplateMonitorAddedWidget *m_addedWidget = nullptr;
};

#endif // TEMPLATEMONITORWIDGET_H