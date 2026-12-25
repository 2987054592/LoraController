#ifndef TEMPLATEMONITORADDEDWIDGET_H
#define TEMPLATEMONITORADDEDWIDGET_H

#include "globalconfig.h"
#include <QWidget>

class DataService;
class commonoperation;
class templatemonitoraddedmodel;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateMonitorAddedWidget;
}
QT_END_NAMESPACE

// 重点监测页的"已添加"页签：template_monitor 的条目列表（勾选启用 / 删除）。
// 与 TemplateMonitorWidget 同一套入口：setTemplateId / reload / save。
// 分页在 SQL 里做（COUNT + LIMIT/OFFSET），本类只持有当前页。
class TemplateMonitorAddedWidget : public QWidget
{
    Q_OBJECT
public:
    explicit TemplateMonitorAddedWidget(DataService *service, qint64 templateId,
                                        QWidget *parent = nullptr);
    ~TemplateMonitorAddedWidget() override;

    // 模板切换后重挂模板 id（删除模板时 id 会变成 -1）
    void setTemplateId(qint64 templateId);
    // 每次切到本页 / 打开弹窗都重查一遍库
    void reload();
    // 本页数据落库
    bool save();

private:
    void initTable();
    // 分页条：每页条数 / 上一页 / 下一页 / 跳页
    void initPageHelper();
    // 按当前页去库里查一页，灌进模型并同步分页条（分页由 SQL 的 LIMIT/OFFSET 完成）
    void loadPage();
    void setPage(int page);
    int pageCount() const;
    // 操作列点击：删除
    void onOperationClicked(int row, const commonoperation &operation);
    void deleteRow(int row);

private:
    Ui::TemplateMonitorAddedWidget *ui = nullptr;
    templatemonitoraddedmodel *m_model = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
    // 分页状态：总条数由 COUNT 查得，行数据每次翻页现查（界面不缓存全量）
    int m_page = 1;
    int m_pageSize = GlobalConfig::kDefaultPageSize;
    int m_totalCount = 0;
};

#endif // TEMPLATEMONITORADDEDWIDGET_H