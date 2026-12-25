#ifndef CTABLE_H
#define CTABLE_H

#include <QList>
#include <QObject>
#include <QPoint>
#include <QTableView>
#include <QStandardItemModel>

#include "commonoperation.h"

class QEvent;
class QResizeEvent;
class QShowEvent;
class QWheelEvent;

class CTable : public QTableView
{
    Q_OBJECT
public:
    explicit CTable(QWidget *parent = nullptr);

    void setOperations(const QList<commonoperation> &operations,int operationColumn);
    void bindModel(QAbstractItemModel *model);

    // 声明"时间列"（首次/最后捕获这类列）：这些列按完整时间戳样本兜宽，
    // 整页时间为 0 时也不会被压窄，翻页不会突然跳宽。其余列按表头 + 单元格内容自适应。
    void setTimeColumns(const QList<int> &timeColumns);

    // 自动列宽开关（默认开启）。列宽会在显示、窗口尺寸变化、模型数据变化时自动重算，
    // 页面不需要自己调 fitToContents；确实要完全自定义表头布局的表才关掉它。
    void setAutoFitColumns(bool enabled);

    // 立即按内容自适应列宽与行高（一般不用手工调，见 setAutoFitColumns）：
    //   · 数据列取"表头 + 当前页单元格文字"的最大宽度，左右留白；
    //   · 操作列按按钮控件的 sizeHint 量（QSS 放大过字号，不能写死）；
    //   · 隐藏列不参与，也不会拿到剩余宽度；
    //   · distributeExtra=true 时把视口剩余宽度按内容宽比例摊给各可见数据列
    //     （列宽均衡、右侧不留白），false 时剩余宽度全给最后一个可见数据列（Stretch）；
    //   · 内容总宽超过视口时保持内容宽，横向滚动查看（本表默认不显示横向滚动条）。
    void fitToContents(const QList<int> &timeColumns = QList<int>(),
                       bool distributeExtra = true);
signals:
    void operationClicked(int row,const commonoperation &operation);
protected:
    void setModel(QAbstractItemModel *model) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    // 横向滚动条不显示；内容超出视口时，在表头上按住左右拖，或用滚轮（Shift + 滚轮 / 触摸板横滑）左右滑动
    void wheelEvent(QWheelEvent *event) override;
private:
    void rebuildOperationCells();
    void onHeaderClicked(int logicalIndex);   // 接管表头点击，实现排序
    void scheduleFit();                       // 合并多次触发，在当前事件循环末尾重算一次列宽
    void updateHeaderCursor();                // 内容超出视口时表头显示抓手，提示可以按住左右拖
    QList<commonoperation> m_operations; // 操作按钮列表
    int m_operationColumn = -1; // 操作按钮列索引
    int m_sortColumn = -1;          // 当前排序列（-1 表示未排）
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder; // 当前排序方向
    QList<int> m_timeColumns;       // 按完整时间戳兜宽的列
    bool m_autoFitColumns = true;   // 自动列宽（默认开启）
    bool m_fitPending = false;      // 已排队一次待执行的自适应
    QPoint m_headerDragStart;        // 表头按下时的全局坐标（左右拖动平移用）
    int m_headerDragStartScroll = 0; // 表头按下时的横向滚动位置
    int m_headerPressedSection = -1; // 按下时命中的列（松开时判断是否为原地点击）
    bool m_headerDragging = false;   // 已越过阈值，正在左右拖动平移表格
    bool m_canPan = false;           // 内容超出视口，表头可按住左右拖动
};

#endif // CTABLE_H