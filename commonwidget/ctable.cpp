#include "ctable.h"
#include <QEvent>
#include <QFontMetrics>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShowEvent>
#include <QStandardItemModel>
#include <QTimer>
#include <QVector>
#include <QWheelEvent>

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
// 表头上按住后横向移动超过这个像素才算"拖动平移"，否则当作原地点击（触发排序）
constexpr int kHeaderDragThreshold = 8;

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

    // 列宽由本控件按内容自适应（见 fitToContents），各页面不必自己量；
    // 横向内容超出视口时用滚轮左右滑动，所以不显示横向滚动条（也不要拖动条）
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // 纵向滚动条出现/消失会改变视口宽度，列宽跟着重算一次才能继续铺满
    connect(verticalScrollBar(), &QScrollBar::rangeChanged, this, &CTable::scheduleFit);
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
    // 操作列宽要按按钮尺寸量，按钮刚重建，排队重算一次列宽
    scheduleFit();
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
        // 行集合/内容变了，列宽与行高都要跟着内容重算（翻页、排序、清空都会走到这里）
        connect(model, &QAbstractItemModel::rowsInserted, this, &CTable::scheduleFit);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &CTable::scheduleFit);
        connect(model, &QAbstractItemModel::modelReset, this, &CTable::scheduleFit);
        connect(model, &QAbstractItemModel::dataChanged, this, &CTable::scheduleFit);
        connect(model, &QAbstractItemModel::headerDataChanged, this, &CTable::scheduleFit);
    }

}
void CTable::bindModel(QAbstractItemModel *model) {
    setModel(model);
}

void CTable::setTimeColumns(const QList<int> &timeColumns)
{
    m_timeColumns = timeColumns;
    scheduleFit();
}

void CTable::setAutoFitColumns(bool enabled)
{
    m_autoFitColumns = enabled;
    if (enabled)
        scheduleFit();
}

/* 多次触发（模型刷新、窗口缩放、按钮重建）合并成一次：当前事件循环末尾重算，
 * 避免在 modelReset / resize 的同一轮里反复量宽度 */
void CTable::scheduleFit()
{
    if (!m_autoFitColumns || m_fitPending)
        return;
    m_fitPending = true;
    QTimer::singleShot(0, this, [this]() {
        m_fitPending = false;
        if (m_autoFitColumns)
            fitToContents(m_timeColumns, true);
    });
}

/* 首次显示时布局还没激活（视口宽度还是旧值），排队一次就能拿到真实宽度；
 * 构造期页面已把隐藏列、操作按钮都设置好了，所以这里量出来就是最终结果 */
void CTable::showEvent(QShowEvent *event)
{
    QTableView::showEvent(event);
    scheduleFit();
}

void CTable::resizeEvent(QResizeEvent *event)
{
    QTableView::resizeEvent(event);
    scheduleFit();
}

/* 横向滚动条被隐藏，Qt 自己不会再处理横向滚轮：这里接管，
 * 让滚轮（Shift + 滚轮 / 触摸板横滑）在内容超出视口时能左右滑动。
 * 纵向还能滚时，滚轮优先纵向，只有按住 Shift 或触摸板横向分量更大才横滚。 */
void CTable::wheelEvent(QWheelEvent *event)
{
    QScrollBar *hbar = horizontalScrollBar();
    QScrollBar *vbar = verticalScrollBar();
    const QPoint angle = event->angleDelta();
    const QPoint pixel = event->pixelDelta();
    const bool horizontalIntent =
            (event->modifiers() & Qt::ShiftModifier)
            || qAbs(pixel.x()) > qAbs(pixel.y())
            || qAbs(angle.x()) > qAbs(angle.y())
            || vbar->maximum() == 0;

    if (hbar->maximum() > 0 && horizontalIntent) {
        int delta = (angle.x() != 0) ? angle.x() : angle.y();
        if (pixel.x() != 0 || pixel.y() != 0)
            delta = (pixel.x() != 0) ? pixel.x() : pixel.y();
        hbar->setValue(hbar->value() - delta);
        event->accept();
        return;
    }
    QTableView::wheelEvent(event);
}

void CTable::fitToContents(const QList<int> &timeColumns, bool distributeExtra)
{
    QAbstractItemModel *m = model();
    if (!m || m->columnCount() <= 0)
        return;

    // 样式表里的字号要 polish 之后才生效：弹窗在构造函数里量列宽时还没 polish，
    // 按默认小字号量出的宽度在 14pt 下装不下，表头和数据会被省略号截断，
    // 所以量之前先确保本控件与表头已经应用过样式
    ensurePolished();
    QHeaderView *header = horizontalHeader();
    header->ensurePolished();

    const QFontMetrics fm(font());
    // 表头字号可能与单元格不同（QSS 单独放大表头时），表头文字按表头自己的字体量
    const QFontMetrics headerFm(header->font());
    const int rows = m->rowCount();
    const int columns = m->columnCount();

    // 时间列的样本宽度先算一次：它不随当前页数据变化，所以时间列的宽度在翻页时是稳定的
    // （整页时间都为 0 时也不会被压窄，翻到有真实时间的一页不会突然跳宽）
    const int timeSampleWidth = timeColumns.isEmpty()
            ? 0
            : fm.horizontalAdvance(QString::fromLatin1(kTimestampSample));

    QVector<int> widths(columns, kMinColumnWidth);
    for (int c = 0; c < columns; ++c) {
        int width = headerFm.horizontalAdvance(m->headerData(c, Qt::Horizontal).toString())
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

    // 最后一列数据列（操作列的前一列）留给 Stretch 吃满剩余宽度；没有操作列时就是最后一列。
    // 跳过隐藏列：被隐藏的那列若拿了 Stretch，可见区右侧会空出一片（详情弹窗藏掉操作列即如此）
    const int lastData = (m_operationColumn > 0) ? m_operationColumn - 1 : columns - 1;
    int stretchColumn = -1;
    for (int c = lastData; c >= 0; --c) {
        if (!header->isSectionHidden(c)) {
            stretchColumn = c;
            break;
        }
    }

    if (distributeExtra) {
        // 把视口剩余的宽度按内容宽比例摊给各可见数据列：各列都不小于内容宽、右侧不留白，
        // 也不会像 Stretch 那样把最后一列拉成一根"超宽柱子"。
        // 操作列只放按钮，固定成按钮宽度，不参与分摊。
        int visibleWidth = 0;
        for (int c = 0; c < columns; ++c) {
            if (!header->isSectionHidden(c) && c != m_operationColumn)
                visibleWidth += widths.at(c);
        }
        // 表头宽度与视口宽度同步，直接按表头宽算可用空间
        //（内容总宽不够铺满时 extra > 0 才摊；超出时保持内容宽，横向滑动查看）
        // 操作列只在可见时才占宽度（详情弹窗把操作列藏掉了）
        const int opVisibleWidth = (m_operationColumn >= 0 && !header->isSectionHidden(m_operationColumn))
                ? widths.at(m_operationColumn) : 0;
        const int extra = header->width() - visibleWidth - opVisibleWidth;
        if (extra > 0 && visibleWidth > 0) {
            int assigned = 0;
            int lastVisible = -1;
            for (int c = 0; c < columns; ++c) {
                if (header->isSectionHidden(c) || c == m_operationColumn)
                    continue;
                lastVisible = c;
                // 按比例分，除法取整的零头最后补给最后一列，保证总宽正好铺满视口
                const int share = int(qint64(extra) * widths.at(c) / visibleWidth);
                widths[c] += share;
                assigned += share;
            }
            if (lastVisible >= 0)
                widths[lastVisible] += extra - assigned;
        }
        stretchColumn = -1;     // 已经按视口铺满，不再用 Stretch
    }

    header->setMinimumSectionSize(kMinColumnWidth);
    for (int c = 0; c < columns; ++c) {
        if (c == stretchColumn)
            continue;
        // 宽度由本控件按内容算好，一律 Fixed：表头不出现可拖动的分隔条，列宽也不会被拖乱
        header->setSectionResizeMode(c, QHeaderView::Fixed);
        header->resizeSection(c, widths.at(c));
    }
    if (stretchColumn >= 0)
        header->setSectionResizeMode(stretchColumn, QHeaderView::Stretch);

    verticalHeader()->setDefaultSectionSize(rowHeight);

    // 摊分后正好铺满视口，铺不下就是内容超宽：只有超宽时表头才能按住左右拖
    int totalWidth = 0;
    for (int c = 0; c < columns; ++c) {
        if (!header->isSectionHidden(c))
            totalWidth += widths.at(c);
    }
    m_canPan = totalWidth > header->width();
    updateHeaderCursor();
}

/* 内容超出视口时表头显示抓手（按住左右拖可平移），拖动过程中换成握拳 */
void CTable::updateHeaderCursor()
{
    QWidget *headerViewport = horizontalHeader()->viewport();
    if (m_headerDragging)
        headerViewport->setCursor(Qt::ClosedHandCursor);
    else
        headerViewport->setCursor(m_canPan ? Qt::OpenHandCursor : Qt::ArrowCursor);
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

/* 表头的鼠标事件实际投递给它的 viewport，过滤器装在 viewport 上才收得到。
 * 这里把表头按下整个接管过来，实现两件事：
 *   1) 按住表头左右拖动 = 平移表格（横向滚动条被隐藏了，这是主要的横向浏览方式）；
 *   2) 原地松开 = 点击该列表头，走排序；拖动过就不排序，避免"拖一下顺序就变了"。 */
bool CTable::eventFilter(QObject *watched, QEvent *event)
{
    QHeaderView *header = horizontalHeader();
    if (watched != header->viewport())
        return QTableView::eventFilter(watched, event);

    QWidget *headerViewport = static_cast<QWidget *>(watched);
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        const QMouseEvent *me = static_cast<QMouseEvent *>(event);
        if (me->button() != Qt::LeftButton)
            break;
        // 只记起点：是否点击/是否拖动等松开或移动时再判定
        m_headerDragStart = me->globalPos();
        m_headerDragStartScroll = horizontalScrollBar()->value();
        m_headerPressedSection = header->logicalIndexAt(
                    headerViewport->mapTo(header, me->pos()));
        m_headerDragging = false;
        return true;    // 自己接管：QHeaderView 不会进入"按下"状态，也就不会拉列宽/翻转排序箭头
    }
    case QEvent::MouseMove: {
        const QMouseEvent *me = static_cast<QMouseEvent *>(event);
        if (!(me->buttons() & Qt::LeftButton))
            break;
        const int dx = me->globalPos().x() - m_headerDragStart.x();
        if (!m_headerDragging && qAbs(dx) >= kHeaderDragThreshold) {
            m_headerDragging = true;
            updateHeaderCursor();   // 抓住表格的反馈
        }
        if (m_headerDragging) {
            // 内容跟手：鼠标右移内容右移，即滚动位置往左退
            horizontalScrollBar()->setValue(m_headerDragStartScroll - dx);
            headerViewport->update();   // 拖动期间表头不刷新悬停态，手动重画保持干净
        }
        return true;    // 无论是否越过阈值都吃掉，别让表头把移动理解成别的操作
    }
    case QEvent::MouseButtonRelease: {
        const QMouseEvent *me = static_cast<QMouseEvent *>(event);
        if (me->button() != Qt::LeftButton)
            break;
        const bool dragged = m_headerDragging;
        const int pressedSection = m_headerPressedSection;
        m_headerDragging = false;
        m_headerPressedSection = -1;
        updateHeaderCursor();   // 松开后回到抓手（内容仍超宽）或普通箭头
        if (!dragged && pressedSection >= 0) {
            // 原地松开才算点击：仍按按下的那一列排序（松开时手指偏到别的列不算）
            const int releasedSection = header->logicalIndexAt(
                        headerViewport->mapTo(header, me->pos()));
            if (releasedSection == pressedSection)
                onHeaderClicked(pressedSection);
        }
        return true;
    }
    case QEvent::MouseButtonDblClick:
        // 按下事件已被接管，双击不再交给 QHeaderView（它只会处理列宽拖动）
        return true;
    default:
        break;
    }
    return QTableView::eventFilter(watched, event);
}