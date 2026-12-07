#ifndef CTABLE_H
#define CTABLE_H

#include <QObject>
#include <QTableView>
#include <QStandardItemModel>

#include "commonoperation.h"

class QEvent;

class CTable : public QTableView
{
    Q_OBJECT
public:
    explicit CTable(QWidget *parent = nullptr);

    void setOperations(const QList<commonoperation> &operations,int operationColumn);
    void bindModel(QAbstractItemModel *model);
signals:
    void operationClicked(int row,const commonoperation &operation);
protected:
    void setModel(QAbstractItemModel *model) override;
    bool eventFilter(QObject *watched, QEvent *event) override;   // 吞掉操作列表头的点击
private:
    void rebuildOperationCells();
    void onHeaderClicked(int logicalIndex);   // 接管表头点击，实现排序
    QList<commonoperation> m_operations; // 操作按钮列表
    int m_operationColumn = -1; // 操作按钮列索引
    int m_sortColumn = -1;          // 当前排序列（-1 表示未排）
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder; // 当前排序方向
};

#endif // CTABLE_H