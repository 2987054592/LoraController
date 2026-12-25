#ifndef TEMPLATEGUARDADDEDWIDGET_H
#define TEMPLATEGUARDADDEDWIDGET_H

#include "globalconfig.h"
#include <QWidget>

class DataService;
class commonoperation;
class templateguardaddedmodel;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateGuardAddedWidget;
}
QT_END_NAMESPACE

// 控守页的"已添加"页签：template_guard 的条目列表（勾选启用 / 删除 / 手动添加）。
class TemplateGuardAddedWidget : public QWidget
{
    Q_OBJECT
public:
    explicit TemplateGuardAddedWidget(DataService *service, qint64 templateId,
                                      QWidget *parent = nullptr);
    ~TemplateGuardAddedWidget() override;

    void setTemplateId(qint64 templateId);
    void reload();
    bool save();

private:
    void initTable();
    void initPageHelper();
    void loadPage();
    void setPage(int page);
    int pageCount() const;
    void onOperationClicked(int row, const commonoperation &operation);
    void deleteRow(int row);

private:
    Ui::TemplateGuardAddedWidget *ui = nullptr;
    templateguardaddedmodel *m_model = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
    int m_page = 1;
    int m_pageSize = GlobalConfig::kDefaultPageSize;
    int m_totalCount = 0;
};

#endif // TEMPLATEGUARDADDEDWIDGET_H
