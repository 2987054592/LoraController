#include "ctable.h"
#include <QEvent>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPushButton>
#include <QStandardItemModel>
CTable::CTable(QWidget *parent) :
    QTableView(parent)
{
    verticalHeader()->setVisible(false);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    // 手动接管表头点击排序（升/降序切换 + 操作列不排序）
    horizontalHeader()->setSectionsClickable(true);
    horizontalHeader()->setSortIndicatorShown(false);   // 排序后才显示箭头
    // 表头的鼠标事件实际投递给它的 viewport，过滤器必须装在 viewport 上才收得到
    horizontalHeader()->viewport()->installEventFilter(this);   // 拦截操作列表头点击
    connect(horizontalHeader(), &QHeaderView::sectionClicked,
            this, &CTable::onHeaderClicked);
    horizontalHeader()->setStretchLastSection(false);
    horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
}

void CTable::setOperations(const QList<commonoperation> &operations, int operationColumn) {
    m_operations = operations;
    m_operationColumn = operationColumn;

    // 操作列换了位置时，若排序箭头还停在它上面，一并撤掉（操作列永远不带排序态）
    if (m_sortColumn == m_operationColumn) {
        m_sortColumn = -1;
        horizontalHeader()->setSortIndicatorShown(false);
    }

    rebuildOperationCells();
}



void CTable::setModel(QAbstractItemModel *model) {
    if (this->model()) {
        disconnect(this->model(), nullptr, this, nullptr);
    }

    QTableView::setModel(model);

    if (model) {
        connect(model, &QAbstractItemModel::rowsInserted,
                this, [this]() { rebuildOperationCells(); });
        connect(model, &QAbstractItemModel::rowsRemoved,
                this, [this]() { rebuildOperationCells(); });
        connect(model, &QAbstractItemModel::modelReset,
                this, [this]() { rebuildOperationCells(); });
    }

}
void CTable::bindModel(QAbstractItemModel *model) {
    setModel(model);
}

void CTable::rebuildOperationCells()
{
    QAbstractItemModel *m = model();
    if (!m)
        return;
    if (m_operationColumn < 0 || m_operationColumn >= m->columnCount())
        return;

    for (int row = 0; row < m->rowCount(); ++row) {
        const QModelIndex idx = m->index(row, m_operationColumn);

        if (m_operations.isEmpty()) {
            setIndexWidget(idx, nullptr);
            continue;
        }

        QWidget *container = new QWidget(this);
        QHBoxLayout *layout = new QHBoxLayout(container);
        layout->setContentsMargins(2, 2, 2, 2);
        layout->setSpacing(4);

        QPersistentModelIndex persist(idx);
        for (const commonoperation &op : m_operations) {
            QPushButton *btn = new QPushButton(op.text(), container);
            if (!op.icon().isNull())
                btn->setIcon(op.icon());
            layout->addWidget(btn);
            connect(btn, &QPushButton::clicked, this, [this, persist, op]() {
                if (persist.isValid())
                    emit operationClicked(persist.row(), op);
            });
        }
        setIndexWidget(idx, container);
    }
}

void CTable::onHeaderClicked(int logicalIndex)
{
    // 操作列不参与排序；logicalIndex < 0 是表头空白区，同样忽略
    if (logicalIndex < 0 || logicalIndex == m_operationColumn) {
        // 兜底：sectionClicked 之前 QHeaderView 已用 flipSortIndicator 改过内部排序状态，
        // 这里复位回真正的排序列，避免箭头停在操作列
        horizontalHeader()->setSortIndicator(m_sortColumn, m_sortOrder);
        return;
    }

    Qt::SortOrder order;
    if (logicalIndex == m_sortColumn) {
        // 同一列再次点击：升序 ⇄ 降序 翻转
        order = (m_sortOrder == Qt::AscendingOrder)
                    ? Qt::DescendingOrder
                    : Qt::AscendingOrder;
    } else {
        // 切换新列：默认从升序开始
        order = Qt::AscendingOrder;
        m_sortColumn = logicalIndex;
    }

    m_sortOrder = order;
    // 先指定箭头指向，再打开显示：确保打开的瞬间就画在目标列，不会闪到别处
    horizontalHeader()->setSortIndicator(logicalIndex, order);
    horizontalHeader()->setSortIndicatorShown(true);

    if (QAbstractItemModel *m = model())
        m->sort(logicalIndex, order);
}

bool CTable::eventFilter(QObject *watched, QEvent *event)
{
    QHeaderView *header = horizontalHeader();
    if (watched == header->viewport() && m_operationColumn >= 0
            && (event->type() == QEvent::MouseButtonPress
                || event->type() == QEvent::MouseButtonDblClick)) {
        // 事件坐标是相对 viewport 的，换算到表头坐标系再判断列
        const QPoint pos = static_cast<QWidget *>(watched)->mapTo(header,
                static_cast<QMouseEvent *>(event)->pos());
        if (header->logicalIndexAt(pos) == m_operationColumn)
            return true;   // 操作列不可点击：吃掉按下事件，QHeaderView 就不会记录 pressed，也不会翻转排序箭头
    }
    return QTableView::eventFilter(watched, event);
}