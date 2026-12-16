#ifndef TEMPLATEMANAGEDIALOG_H
#define TEMPLATEMANAGEDIALOG_H

#include <QList>

#include "basedialog.h"
#include "commonoperation.h"
#include "templateservice.h"

class DataService;
class templatemodel;

QT_BEGIN_NAMESPACE
namespace Ui {
class contentRoot;
}
QT_END_NAMESPACE

// 预设模板管理弹窗：筛选 + 模板列表（勾选快速启动 / 启动 / 编辑）+ 新增模板
class TemplateManagerDialog : public BaseDialog
{
    Q_OBJECT
public:
    explicit TemplateManagerDialog(DataService *service, QWidget *parent = nullptr);
    ~TemplateManagerDialog() override;

private slots:
    void onFilterClicked();
    void onShowAllClicked();
    void onCreateClicked();
    void onShortcutToggled(int row, bool on);
    void onOperationClicked(int row, const commonoperation &operation);

private:
    void initTable();
    void reload();
    void applyFilter();
    void startTemplateAt(int row);
    void editTemplateAt(int row);

    Ui::contentRoot *ui = nullptr;
    DataService *m_service = nullptr;
    templatemodel *m_model = nullptr;
    QList<TemplateInfo> m_all;   // 全量模板（筛选在弹窗里做，模型只拿筛后的集合）
};

#endif // TEMPLATEMANAGEDIALOG_H