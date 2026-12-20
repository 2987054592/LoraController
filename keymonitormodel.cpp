#include "keymonitormodel.h"

#include <algorithm>
#include <QDateTime>

namespace {

// 捕获时间按毫秒时间戳存，展示时格式化成可读时间；0 表示还没有记录
QString formatCaptureTime(quint64 ms)
{
    if (ms == 0) {
        return QString();
    }
    return QDateTime::fromMSecsSinceEpoch(qint64(ms)).toString(
        QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

// 带宽编码与固件 lora_bw_t 一致：4=125K 5=250K 6=500K
QString bwText(quint8 bw)
{
    switch (bw) {
    case 4:  return QStringLiteral("125K");
    case 5:  return QStringLiteral("250K");
    case 6:  return QStringLiteral("500K");
    default: return QString::number(bw);
    }
}

// 同步字按 16 进制显示，和模板里填 0x3444 的习惯一致
QString syncText(quint16 syncWord)
{
    return QStringLiteral("0x%1").arg(syncWord, 4, 16, QLatin1Char('0'));
}

// 可选头：库里 0=显式 1=隐式
QString headerText(bool header)
{
    return header ? QStringLiteral("隐式") : QStringLiteral("显式");
}

} // namespace

QString keymonitormodel::networkText(const keyMonitorRow &row)
{
    // 库里没有独立字段时按同步字惯例推导（0x3444 公网 / 0x1424 私网）
    switch (row.sync_word) {
    case 0x3444: return QStringLiteral("公网");
    case 0x1424: return QStringLiteral("私网");
    default:     return syncText(row.sync_word);
    }
}

keymonitormodel::keymonitormodel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int keymonitormodel::pageOffset() const
{
    return (m_page - 1) * m_pageSize;
}

int keymonitormodel::page() const
{
    return m_page;
}

int keymonitormodel::pageSize() const
{
    return m_pageSize;
}

int keymonitormodel::pageCount() const
{
    return qMax(1, (m_rows.size() + m_pageSize - 1) / m_pageSize);
}

int keymonitormodel::totalCount() const
{
    return m_rows.size();
}

void keymonitormodel::setPage(int page)
{
    const int target = qBound(1, page, pageCount());
    if (target == m_page) {
        return;
    }
    beginResetModel();
    m_page = target;
    endResetModel();
}

void keymonitormodel::setPageSize(int size)
{
    if (size <= 0 || size == m_pageSize) {
        return;
    }
    beginResetModel();
    m_pageSize = size;
    m_page = qBound(1, m_page, pageCount());
    endResetModel();
}

int keymonitormodel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    const int offset = pageOffset();
    if (offset >= m_rows.size()) {
        return 0;
    }
    return qMin(m_pageSize, m_rows.size() - offset);
}

int keymonitormodel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return ColumnCount;
}

QVariant keymonitormodel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) {
        return QVariant();
    }
    const int absRow = pageOffset() + index.row();
    if (index.row() < 0 || absRow < 0 || absRow >= m_rows.size()) {
        return QVariant();
    }
    const keyMonitorRow &row = m_rows.at(absRow);

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case FreqColumn:         return QString::number(row.freq_hz / 1000000.0, 'f', 3) + " MHz";
        case BwColumn:           return bwText(row.bw);
        case SfColumn:           return row.sf;
        case LevelColumn:        return row.level;
        case FirstCaptureColumn: return formatCaptureTime(row.first_capture_time);
        case LastCaptureColumn:  return formatCaptureTime(row.finally_capture_time);
        case DetectCountColumn:  return row.frame_cnt;
        case SyncWordColumn:     return syncText(row.sync_word);
        case NetworkColumn:      return networkText(row);
        case HeaderColumn:       return headerText(row.header);
        default:                 return QVariant();
        }
    }
    if (role == Qt::TextAlignmentRole) {
        return QVariant(Qt::AlignCenter);
    }
    if (role == Qt::ToolTipRole) {
        // 列宽被均分时时间列会被省略号截断，悬浮时给全文
        switch (index.column()) {
        case FirstCaptureColumn: return formatCaptureTime(row.first_capture_time);
        case LastCaptureColumn:  return formatCaptureTime(row.finally_capture_time);
        default:                 return QVariant();
        }
    }
    return QVariant();
}

QVariant keymonitormodel::headerData(int section, Qt::Orientation orientation,
                                     int role) const
{
    if (orientation != Qt::Horizontal)
        return QVariant();

    // 表头与单元格内容一样居中
    if (role == Qt::TextAlignmentRole)
        return QVariant(Qt::AlignCenter);

    if (role != Qt::DisplayRole)
        return QVariant();

    switch (section) {
    case FreqColumn:         return "频率";
    case BwColumn:           return "带宽";
    case SfColumn:           return "SF";
    case LevelColumn:        return "电平";
    case FirstCaptureColumn: return "首次捕获";
    case LastCaptureColumn:  return "最后捕获";
    case DetectCountColumn:  return "检测次数";
    case SyncWordColumn:     return "同步头";
    case NetworkColumn:      return "网络";
    case HeaderColumn:       return "可选头";
    case OperationColumn:    return "操作";
    }
    return QVariant();
}

/* 同一信号再次被检测到就合并（主表口径）：首次捕获只在第一次落值，任何 kind 刷新最后捕获，
 * 快照字段只有 RX 确认（kind=1）才刷新；每次命中都追加一条明细。 */
void keymonitormodel::applyHit(const keyMonitorRow &hit, const HitDetailRow &detail)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        keyMonitorRow &row = m_rows[i];
        if (row.freq_hz != hit.freq_hz || row.bw != hit.bw || row.sf != hit.sf) {
            continue;
        }
        row.finally_capture_time = hit.finally_capture_time;
        if (detail.kind == 1) {
            row.level = hit.level;
            row.frame_cnt = hit.frame_cnt;
            row.header = hit.header;
            row.cr = hit.cr;
            row.ldro = hit.ldro;
            row.crc = hit.crc;
            row.iq = hit.iq;
            row.data_len = hit.data_len;
            row.sync_word = hit.sync_word;
        }
        row.details.append(detail);
        const int viewRow = i - pageOffset();
        if (viewRow >= 0 && viewRow < rowCount()) {
            emit dataChanged(index(viewRow, 0), index(viewRow, ColumnCount - 1));
        }
        return;
    }

    keyMonitorRow added = hit;
    added.details.clear();
    added.details.append(detail);

    const int oldTotal = m_rows.size();
    const int oldPageCount = pageCount();
    const int offset = pageOffset();
    const bool onLastPage = (m_page == oldPageCount);
    const bool fitsCurrentPage = (oldTotal >= offset && oldTotal < offset + m_pageSize);

    if (fitsCurrentPage) {
        // 当前页还有空位：直接在页内末尾插入
        const int pos = oldTotal - offset;
        beginInsertRows(QModelIndex(), pos, pos);
        m_rows.append(added);
        endInsertRows();
    } else if (onLastPage) {
        // 当前页已满且正好在最后一页：翻到新生成的最后一页展示新信号
        beginResetModel();
        m_rows.append(added);
        m_page = pageCount();
        endResetModel();
    } else {
        // 新信号落在后面的页，当前页内容不变（分页条页数由页面刷新）
        m_rows.append(added);
    }
}

void keymonitormodel::clearRows()
{
    if (m_rows.isEmpty() && m_page == 1) {
        return;
    }
    beginResetModel();
    m_rows.clear();
    m_page = 1;
    endResetModel();
}

void keymonitormodel::removeRowAt(int row)
{
    const int absRow = pageOffset() + row;
    if (row < 0 || absRow < 0 || absRow >= m_rows.size()) {
        return;
    }
    beginResetModel();
    m_rows.removeAt(absRow);
    m_page = qBound(1, m_page, pageCount());
    endResetModel();
}

std::optional<keyMonitorRow> keymonitormodel::rowAt(int row) const
{
    const int absRow = pageOffset() + row;
    if (row < 0 || absRow < 0 || absRow >= m_rows.size()) {
        return std::nullopt;
    }
    return m_rows.at(absRow);
}

void keymonitormodel::sort(int column, Qt::SortOrder order)
{
    if (column < 0 || column >= ColumnCount || column == OperationColumn)
        return;

    beginResetModel();

    std::stable_sort(m_rows.begin(), m_rows.end(),
        [column, order](const keyMonitorRow &lhs, const keyMonitorRow &rhs) {
            // 降序时交换比较对象，不能对 less 取反：!less 对相等元素返回 true，
            // 违反严格弱序，std::stable_sort 会越界读写导致闪退
            const keyMonitorRow &a = order == Qt::AscendingOrder ? lhs : rhs;
            const keyMonitorRow &b = order == Qt::AscendingOrder ? rhs : lhs;
            switch (column) {
            case FreqColumn:         return a.freq_hz < b.freq_hz;
            case BwColumn:           return a.bw < b.bw;
            case SfColumn:           return a.sf < b.sf;
            case LevelColumn:        return a.level < b.level;
            case FirstCaptureColumn: return a.first_capture_time < b.first_capture_time;
            case LastCaptureColumn:  return a.finally_capture_time < b.finally_capture_time;
            case DetectCountColumn:  return a.frame_cnt < b.frame_cnt;
            case SyncWordColumn:     return a.sync_word < b.sync_word;
            case NetworkColumn:      return networkText(a) < networkText(b);
            case HeaderColumn:       return a.header < b.header;
            default:                 return false;
            }
        });

    endResetModel();
}
