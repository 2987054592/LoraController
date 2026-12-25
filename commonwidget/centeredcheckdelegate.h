#ifndef CENTEREDCHECKDELAGATE_H
#define CENTEREDCHECKDELAGATE_H

#include <QStyledItemDelegate>

// 居中勾选框委托：勾选框默认贴在单元格左边缘，和居中的表头对不齐。
// 这里把指示器画在单元格正中，同时把点击命中区也移到正中，
// 保证"看到的框"和"点得到的框"一致。多个表格共用同一实现。
class CenteredCheckDelegate : public QStyledItemDelegate
{
public:
    explicit CenteredCheckDelegate(QObject *parent = nullptr);

protected:
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

private:
    static QRect indicatorRect(QStyle *style, const QStyleOptionViewItem &opt,
                               const QWidget *widget);
};

#endif // CENTEREDCHECKDELAGATE_H