#include "centeredcheckdelegate.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>

CenteredCheckDelegate::CenteredCheckDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

void CenteredCheckDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                                  const QModelIndex &index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);

    QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();

    // 第一遍：整格画背景/选中态，去掉自带的左侧勾选框
    QStyleOptionViewItem bg = opt;
    bg.text.clear();
    bg.features &= ~QStyleOptionViewItem::HasCheckIndicator;
    style->drawControl(QStyle::CE_ItemViewItem, &bg, painter, opt.widget);

    // 第二遍：只把指示器画在正中，勾选态自己从模型取
    const QRect box = indicatorRect(style, opt, opt.widget);
    if (!box.isValid()) {
        return;
    }

    QStyleOptionViewItem check = opt;
    check.rect = box;
    check.text.clear();
    check.state &= ~(QStyle::State_On | QStyle::State_Off | QStyle::State_NoChange);
    switch (index.data(Qt::CheckStateRole).toInt()) {
    case Qt::Checked:          check.state |= QStyle::State_On;       break;
    case Qt::PartiallyChecked: check.state |= QStyle::State_NoChange; break;
    default:                   check.state |= QStyle::State_Off;      break;
    }
    style->drawPrimitive(QStyle::PE_IndicatorItemViewItemCheck, &check, painter, opt.widget);
}

bool CenteredCheckDelegate::editorEvent(QEvent *event, QAbstractItemModel *model,
                                        const QStyleOptionViewItem &option,
                                        const QModelIndex &index)
{
    const bool isClick = (event->type() == QEvent::MouseButtonRelease
                          || event->type() == QEvent::MouseButtonDblClick);
    if (isClick
            && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton
            && (model->flags(index) & Qt::ItemIsUserCheckable)) {
        QStyle *style = option.widget ? option.widget->style() : QApplication::style();
        const QRect hit = indicatorRect(style, option, option.widget).adjusted(-6, -6, 6, 6);
        if (hit.contains(static_cast<QMouseEvent *>(event)->pos())) {
            const bool checked = (index.data(Qt::CheckStateRole).toInt() == Qt::Checked);
            return model->setData(index,
                                  checked ? Qt::Unchecked : Qt::Checked,
                                  Qt::CheckStateRole);
        }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

QRect CenteredCheckDelegate::indicatorRect(QStyle *style, const QStyleOptionViewItem &opt,
                                           const QWidget *widget)
{
    const int w = style->pixelMetric(QStyle::PM_IndicatorWidth, &opt, widget);
    const int h = style->pixelMetric(QStyle::PM_IndicatorHeight, &opt, widget);
    if (w <= 0 || h <= 0) {
        return QRect();
    }
    return QStyle::alignedRect(opt.direction, Qt::AlignCenter, QSize(w, h), opt.rect);
}