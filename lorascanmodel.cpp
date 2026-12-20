#include "lorascanmodel.h"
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

QString bwText(quint8 bw)
{
    switch (bw) {
    case 4:  return QStringLiteral("125K");
    case 5:  return QStringLiteral("250K");
    case 6:  return QStringLiteral("500K");
    default: return QString::number(bw);
    }
}

} // namespace

lorascanmodel::lorascanmodel(QObject *parent) : QAbstractTableModel(parent) {}

int lorascanmodel::pageOffset() const
{
    return (m_page - 1) * m_pageSize;
}

void lorascanmodel::setPage(int page)
{
    const int target = qBound(1, page, pageCount());
    if (target == m_page) {
        return;
    }
    beginResetModel();
    m_page = target;
    endResetModel();
}

void lorascanmodel::setPageSize(int size)
{
    if (size <= 0 || size == m_pageSize) {
        return;
    }
    beginResetModel();
    m_pageSize = size;
    m_page = qBound(1, m_page, pageCount());
    endResetModel();
}

int lorascanmodel::page() const { return m_page; }
int lorascanmodel::pageSize() const { return m_pageSize; }
int lorascanmodel::pageCount() const {
    return qMax(1, (m_scanList.size() + m_pageSize - 1) / m_pageSize);
}

int lorascanmodel::rowCount(const QModelIndex &parent) const {
    Q_UNUSED(parent);
    const int offset = pageOffset();
    if (offset >= m_scanList.size()) {
        return 0;
    }
    return qMin(m_pageSize, m_scanList.size() - offset);
}

int lorascanmodel::columnCount(const QModelIndex &parent) const {
    Q_UNUSED(parent);
    return ColumnCount;
}

QVariant lorascanmodel::data(const QModelIndex &index, int role) const {
    if (!index.isValid()) {
        return QVariant();
    }
    const int absRow = pageOffset() + index.row();
    if (index.row() < 0 || absRow < 0 || absRow >= m_scanList.size()) {
        return QVariant();
    }
    if (role == Qt::DisplayRole) {
        const scanStruct &info = m_scanList.at(absRow);
        switch (index.column()) {
        case HzColumn:
            return QString::number(info.freq_hz / 1000000.0, 'f', 3) + " MHz";
        case BwColumn:
            return bwText(info.bw);
        case SfColumn:
            return info.sf;
        case LevelColumn:
            return info.level;
        case FirstCaptureColumn:
            return formatCaptureTime(info.first_capture_time);
        case FinallyCaptureColumn:
            return formatCaptureTime(info.finally_capture_time);
        case DetectCountColumn:
            return info.frame_cnt;
        default:
            return QVariant();
        }
    }
    if (role == Qt::TextAlignmentRole) {
        // 数据列内容居中；操作列（按钮）不参与对齐，交给视图
        return (index.column() == OperationColumn)
                ? QVariant()
                : QVariant(Qt::AlignCenter);
    }
    return QVariant();
}

QVariant lorascanmodel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QVariant();

    switch (section) {
        case HzColumn:             return "频率";
        case BwColumn:             return "带宽";
        case SfColumn:             return "SF";
        case LevelColumn:          return "电平";
        case FirstCaptureColumn:   return "首次捕获";
        case FinallyCaptureColumn: return "最后捕获";
        case DetectCountColumn:    return "检测次数";
        case OperationColumn:      return "操作";
    }
    return QVariant();
}

void lorascanmodel::addScan(const scanStruct &info) {
    const int oldTotal = m_scanList.size();
    const int oldPageCount = pageCount();
    const int offset = pageOffset();
    const bool onLastPage = (m_page == oldPageCount);
    const bool fitsCurrentPage = (oldTotal >= offset && oldTotal < offset + m_pageSize);
    if (fitsCurrentPage) {
        const int pos = oldTotal - offset;
        beginInsertRows(QModelIndex(), pos, pos);
        m_scanList.append(info);
        endInsertRows();
    } else if (onLastPage) {
        beginResetModel();
        m_scanList.append(info);
        m_page = pageCount();
        endResetModel();
    } else {
        m_scanList.append(info);
    }
}

void lorascanmodel::applyScan(const scanStruct &info, const HitDetailRow &detail) {
    // 同频同带宽同 SF 视为同一条信号（主表口径）：合并而不是追加
    for (int row = 0; row < m_scanList.size(); ++row) {
        scanStruct &item = m_scanList[row];
        if (item.freq_hz != info.freq_hz || item.bw != info.bw || item.sf != info.sf) {
            continue;
        }
        item.finally_capture_time = info.finally_capture_time;
        if (detail.kind == 1) {
            // RX 确认：刷新快照字段；CAD 疑似只刷新末次捕获并追加明细
            item.level = info.level;
            item.snr = info.snr;
            item.cr = info.cr;
            item.ldro = info.ldro;
            item.crc = info.crc;
            item.header = info.header;
            item.iq = info.iq;
            item.size = info.size;
            item.tag = info.tag;
            item.frame_cnt = info.frame_cnt;
        }
        item.details.append(detail);
        const int viewRow = row - pageOffset();
        if (viewRow >= 0 && viewRow < rowCount()) {
            emit dataChanged(index(viewRow, 0), index(viewRow, ColumnCount - 1));
        }
        return;
    }
    scanStruct added = info;
    added.details.clear();
    added.details.append(detail);
    addScan(added);
}

void lorascanmodel::clearScans() {
    if (m_scanList.isEmpty() && m_page == 1) {
        return;
    }
    beginResetModel();
    m_scanList.clear();
    m_page = 1;
    endResetModel();
}

void lorascanmodel::removeScanAt(int row) {
    const int absRow = pageOffset() + row;
    if (row < 0 || absRow < 0 || absRow >= m_scanList.size())
        return;
    beginResetModel();
    m_scanList.removeAt(absRow);
    m_page = qBound(1, m_page, pageCount());
    endResetModel();
}

int lorascanmodel::scanCount() const {
    return m_scanList.size();
}

std::optional<scanStruct> lorascanmodel::scanAt(int row) const {
    const int absRow = pageOffset() + row;
    if (row < 0 || absRow < 0 || absRow >= m_scanList.size())
        return std::nullopt;
    return m_scanList.at(absRow);
}

void lorascanmodel::sort(int column, Qt::SortOrder order) {
    if (column < 0 || column >= OperationColumn)
        return;

    beginResetModel();

    std::stable_sort(m_scanList.begin(), m_scanList.end(),
        [column, order](const scanStruct &lhs, const scanStruct &rhs) {
            // 降序时交换比较对象，不能对 less 取反：!less 对相等元素返回 true，
            // 违反严格弱序，std::stable_sort 会越界读写导致闪退
            const scanStruct &a = order == Qt::AscendingOrder ? lhs : rhs;
            const scanStruct &b = order == Qt::AscendingOrder ? rhs : lhs;
            switch (column) {
            case HzColumn:             return a.freq_hz < b.freq_hz;
            case BwColumn:             return a.bw < b.bw;
            case SfColumn:             return a.sf < b.sf;
            case LevelColumn:          return a.level < b.level;
            case FirstCaptureColumn:   return a.first_capture_time < b.first_capture_time;
            case FinallyCaptureColumn: return a.finally_capture_time < b.finally_capture_time;
            case DetectCountColumn:    return a.frame_cnt < b.frame_cnt;
            default:                   return false;
            }
        });

    endResetModel();
}
