#ifndef TEMPLATEGUARDWIDGET_H
#define TEMPLATEGUARDWIDGET_H

#include <QWidget>

class DataService;
class TemplateGuardAddedWidget;
class TemplateMonitorDatabaseWidget;
class TemplateMonitorHistoryWidget;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateGuardWidget;
}
QT_END_NAMESPACE

// 控守模板的参数面板：与重点监测页同一套形态（顶部策略区 + 历史/数据库/已添加三个页签），
// 区别是控守条目参数都是唯一固定值（无范围）。
class TemplateGuardWidget : public QWidget
{
    Q_OBJECT
public:
    explicit TemplateGuardWidget(DataService *service, qint64 templateId,
                                 QWidget *parent = nullptr);
    ~TemplateGuardWidget() override;

    void setTemplateId(qint64 templateId);
    void reload();
    bool save();

private:
    void initTabs();
    void initStrategy();
    void loadProfile();
    bool saveProfile();

    Ui::TemplateGuardWidget *ui = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
    TemplateMonitorHistoryWidget *m_historyWidget = nullptr;
    TemplateMonitorDatabaseWidget *m_databaseWidget = nullptr;
    TemplateGuardAddedWidget *m_addedWidget = nullptr;
};

#endif // TEMPLATEGUARDWIDGET_H
