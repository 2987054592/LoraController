#ifndef TEMPLATEMODEL_H
#define TEMPLATEMODEL_H

#include <QAbstractTableModel>
#include <QList>
#include <optional>

#include "templateservice.h"

// 模板管理列表的表格模型（UI 层）：只做数据呈现与勾选态回写，
// 落库/启动由上层（TemplateManagerDialog）经 DataService 完成。
class templatemodel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        ShortcutColumn,     // 快速启动（勾选框）
        NameColumn,         // 模板名称
        TypeColumn,         // 模板类型
        CreatedColumn,      // 创建时间
        UpdatedColumn,      // 最后修改时间
        OperationColumn,    // 操作列（视图放按钮用）
        ColumnCount = OperationColumn + 1
    };

    explicit templatemodel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value,
                 int role = Qt::EditRole) override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    void sort(int column, Qt::SortOrder order) override;

    void setTemplates(const QList<TemplateInfo> &list);   // 全量替换（刷新列表）
    // 勾选态回写：落库成功时带 updatedAtMs（同步"最后修改时间"），失败时只回滚勾选态
    void setShortcut(int row, bool on, qint64 updatedAtMs = 0);
    int templateCount() const;
    std::optional<TemplateInfo> templateAt(int row) const;

signals:
    void shortcutToggled(int row, bool on);   // 用户点了勾选框：由上层负责落库

private:
    static QString typeText(TemplateType type);
    static QString timeText(qint64 ms);

    QList<TemplateInfo> m_templates;
};

#endif // TEMPLATEMODEL_H