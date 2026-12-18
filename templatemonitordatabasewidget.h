#ifndef TEMPLATEMONITORDATABASEWIDGET_H
#define TEMPLATEMONITORDATABASEWIDGET_H

#include <QWidget>

class DataService;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateMonitorDatabaseWidget;
}
QT_END_NAMESPACE

// 重点监测页的"重点检测数据库"页签（占位骨架，界面布局在 .ui 里自行设计）。
// 与 TemplateMonitorWidget 同一套入口：setTemplateId / reload / save。
class TemplateMonitorDatabaseWidget : public QWidget
{
    Q_OBJECT
public:
    explicit TemplateMonitorDatabaseWidget(DataService *service, qint64 templateId,
                                           QWidget *parent = nullptr);
    ~TemplateMonitorDatabaseWidget() override;

    // 模板切换后重挂模板 id（删除模板时 id 会变成 -1）
    void setTemplateId(qint64 templateId);
    // 每次切到本页 / 打开弹窗都重查一遍库
    void reload();
    // 本页数据落库
    bool save();

private:
    Ui::TemplateMonitorDatabaseWidget *ui = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
};

#endif // TEMPLATEMONITORDATABASEWIDGET_H