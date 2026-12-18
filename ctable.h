#ifndef CTABLE_H
#define CTABLE_H

#include <QList>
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
    // 按内容自适应列宽与行高（每次整页数据灌进模型后调一次）：
    //   · 数据列取"表头 + 当前页单元格文字"的最大宽度，左右留白；
    //   · 操作列按按钮控件的 sizeHint 量（QSS 放大过字号，不能写死）；
    //   · timeColumns 里的列按完整时间戳样本文本量，整页时间都为 0 时不会被压窄，
    //     翻页遇到真实时间也不会突然跳宽；
    //   · 最后一列数据列 Stretch 吃满剩余宽度，总宽不够时出横向滚动条而不是压字。
    void fitToContents(const QList<int> &timeColumns = QList<int>());
signals:
    void operationClicked(int row,const commonoperation &operation);
protected:
    void setModel(QAbstractItemModel *model) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void rebuildOperationCells();
    void onHeaderClicked(int logicalIndex);   // 接管表头点击，实现排序
    QList<commonoperation> m_operations; // 操作按钮列表
    int m_operationColumn = -1; // 操作按钮列索引
    int m_sortColumn = -1;          // 当前排序列（-1 表示未排）
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder; // 当前排序方向
};

#endif // CTABLE_H