#include "ctable.h"
#include <QEvent>
#include <QFontMetrics>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPushButton>
#include <QStandardItemModel>
#include <QVector>

namespace {

// 行高兜底值：实际行高按操作列按钮的尺寸量出来
constexpr int kRowHeight = 36;
// 列宽兜底值与单元格左右留白：实际列宽按文字宽度量出来
constexpr int kMinColumnWidth = 90;
constexpr int kCellPadding = 16;
// 操作列宽兜底值：空表时没有按钮可量，按这个给（有行时按按钮尺寸取大）
constexpr int kOperationColumnWidth = 120;
// 时间列的样本文本：与 formatCaptureTime / formatCreatedAt 的格式一致，
// 用来给时间列兜住"装得下完整时间戳"的宽度
const char kTimestampSample[] = "2026-12-17 10:32:05";

} // namespace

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

void CTable::fitToContents(const QList<int> &timeColumns)
{
    QAbstractItemModel *m = model();
    if (!m || m->columnCount() <= 0)
        return;

    QHeaderView *header = horizontalHeader();
    const QFontMetrics fm(font());
    const int rows = m->rowCount();
    const int columns = m->columnCount();

    // 时间列的样本宽度先算一次：它不随当前页数据变化，所以时间列的宽度在翻页时是稳定的
    // （整页时间都为 0 时也不会被压窄，翻到有真实时间的一页不会突然跳宽）
    const int timeSampleWidth = timeColumns.isEmpty()
            ? 0
            : fm.horizontalAdvance(QString::fromLatin1(kTimestampSample));

    QVector<int> widths(columns, kMinColumnWidth);
    for (int c = 0; c < columns; ++c) {
        int width = fm.horizontalAdvance(m->headerData(c, Qt::Horizontal).toString())
                + 2 * kCellPadding;
        for (int r = 0; r < rows; ++r) {
            const QString text = m->index(r, c).data(Qt::DisplayRole).toString();
            width = qMax(width, fm.horizontalAdvance(text) + 2 * kCellPadding);
        }
        if (timeColumns.contains(c))
            width = qMax(width, timeSampleWidth + 2 * kCellPadding);
        widths[c] = qMax(width, kMinColumnWidth);
    }

    // 操作列放的是按钮控件而不是文字，只能问控件自己要多大
    int opWidth = kOperationColumnWidth;
    int rowHeight = kRowHeight;
    if (m_operationColumn >= 0 && m_operationColumn < columns) {
        for (int r = 0; r < rows; ++r) {
            QWidget *cell = indexWidget(m->index(r, m_operationColumn));
            if (!cell)
                continue;
            // 样式表里的字号要 polish 之后才生效，量之前先确保已应用
            cell->ensurePolished();
            opWidth = qMax(opWidth, cell->sizeHint().width());
            rowHeight = qMax(rowHeight, cell->sizeHint().height());
        }
        widths[m_operationColumn] = opWidth;
    }

    // 最后一列数据列（操作列的前一列）留给 Stretch 吃满剩余宽度；没有操作列时就是最后一列
    const int stretchColumn = (m_operationColumn > 0) ? m_operationColumn - 1 : columns - 1;

    header->setMinimumSectionSize(kMinColumnWidth);
    for (int c = 0; c < columns; ++c) {
        if (c == stretchColumn)
            continue;
        const bool isOperation = (c == m_operationColumn);
        header->setSectionResizeMode(c, isOperation ? QHeaderView::Fixed
                                                    : QHeaderView::Interactive);
        header->resizeSection(c, widths.at(c));
    }
    header->setSectionResizeMode(stretchColumn, QHeaderView::Stretch);

    verticalHeader()->setDefaultSectionSize(rowHeight);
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