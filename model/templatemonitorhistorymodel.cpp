#include "utils.h"
#include "templatemonitorhistorymodel.h"

#include <algorithm>
#include <QDateTime>
#include <QStringList>

namespace {
QString sfText(quint8 sf)
{
    return sf == 0 ? QString() : QString::number(sf);
}

QString typeText(int dataType)
{
    switch (dataType) {
    case 0:  return QStringLiteral("扫描");
    case 1:  return QStringLiteral("重点监测");
    default: return QStringLiteral("控守");
    }
}
} // namespace

QString templatemonitorhistorymodel::payloadText(const QByteArray &payload)
{
    if (payload.isEmpty()) {
        return QString();
    }
    return QString::fromLatin1(payload.toHex(' ')).toUpper();
}

templatemonitorhistorymodel::templatemonitorhistorymodel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int templatemonitorhistorymodel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_rows.size();
}

int templatemonitorhistorymodel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return ColumnCount;
}

QVariant templatemonitorhistorymodel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
        return QVariant();
    }
    const monitorHistoryRow &row = m_rows.at(index.row());

    if (role == Qt::DisplayRole) {
        // 扫描分两种：见过 RX 确认（参数实测，有啥显示啥）与仅 CAD 疑似（无帧，
        // 参数未知）。只有后者才按"未知"处理——同步头/网络/可选头/检测次数均无实测值 → "-"
        const bool unknown = (row.dataType == 0 && !row.rx_confirmed);
        switch (index.column()) {
        case DataTypeColumn:      return typeText(row.dataType);
        case FreqColumn:          return QString::number(row.freq_hz / 1000000.0, 'f', 3) + " MHz";
        case BwColumn:            return Utils::bwText(row.bw);
        case SfColumn:            return sfText(row.sf);
        case LevelColumn:         return row.rssi;
        case FirstCaptureColumn:  return Utils::formatTimestamp(row.first_capture_time);
        case LastCaptureColumn:   return Utils::formatTimestamp(row.last_capture_time);
        case CaptureCountColumn:  return row.capture_count;
        case DetectCountColumn:   return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(row.detect_count);
        case SyncWordColumn:      return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(Utils::hex4(row.sync_word));
        case NetworkColumn:       return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(Utils::networkText(row.sync_word, row.network));
        case HeaderColumn:        return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(Utils::headerText(row.header));
        case TagColumn:           return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(Utils::tagText(row.tag));
        default:                  return QVariant();
        }
    }
    if (role == Qt::TextAlignmentRole) {
        return QVariant(Qt::AlignCenter);
    }
    return QVariant();
}

QVariant templatemonitorhistorymodel::headerData(int section, Qt::Orientation orientation,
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
    case DataTypeColumn:     return "数据类型";
    case FreqColumn:         return "频率";
    case BwColumn:           return "带宽";
    case SfColumn:           return "SF";
    case LevelColumn:        return "电平";
    case FirstCaptureColumn: return "首次捕获";
    case LastCaptureColumn:  return "最后捕获";
    case CaptureCountColumn: return "捕获次数";
    case DetectCountColumn:  return "检测次数";
    case SyncWordColumn:     return "同步头";
    case NetworkColumn:      return "网络";
    case HeaderColumn:       return "可选头";
    case TagColumn:          return "Tag";
    case OperationColumn:    return "操作";
    }
    return QVariant();
}

void templatemonitorhistorymodel::setRows(const QList<monitorHistoryRow> &rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
}

void templatemonitorhistorymodel::clearRows()
{
    if (m_rows.isEmpty()) {
        return;
    }
    beginResetModel();
    m_rows.clear();
    endResetModel();
}

void templatemonitorhistorymodel::removeRow(int row)
{
    if (row < 0 || row >= m_rows.size()) {
        return;
    }
    beginRemoveRows(QModelIndex(), row, row);
    m_rows.removeAt(row);
    endRemoveRows();
}

int templatemonitorhistorymodel::historyCount() const
{
    return m_rows.size();
}

QList<monitorHistoryRow> templatemonitorhistorymodel::rows() const
{
    return m_rows;
}

std::optional<monitorHistoryRow> templatemonitorhistorymodel::rowAt(int row) const
{
    if (row < 0 || row >= m_rows.size()) {
        return std::nullopt;
    }
    return m_rows.at(row);
}

void templatemonitorhistorymodel::sort(int column, Qt::SortOrder order)
{
    if (column < 0 || column >= ColumnCount)
        return;

    beginResetModel();

    std::stable_sort(m_rows.begin(), m_rows.end(),
        [column, order](const monitorHistoryRow &lhs, const monitorHistoryRow &rhs) {
            // 降序时交换比较对象，不能对 less 取反：!less 对相等元素返回 true，
            // 违反严格弱序，std::stable_sort 会越界读写导致闪退
            const monitorHistoryRow &a = order == Qt::AscendingOrder ? lhs : rhs;
            const monitorHistoryRow &b = order == Qt::AscendingOrder ? rhs : lhs;
            switch (column) {
            case FreqColumn:         return a.freq_hz < b.freq_hz;
            case BwColumn:           return a.bw < b.bw;
            case SfColumn:           return a.sf < b.sf;
            case LevelColumn:        return a.rssi < b.rssi;
            case FirstCaptureColumn: return a.first_capture_time < b.first_capture_time;
            case LastCaptureColumn:  return a.last_capture_time < b.last_capture_time;
            case CaptureCountColumn: return a.capture_count < b.capture_count;
            case DetectCountColumn:  return a.detect_count < b.detect_count;
            case SyncWordColumn:     return a.sync_word < b.sync_word;
            case NetworkColumn:      return Utils::networkText(a.sync_word, a.network) < Utils::networkText(b.sync_word, b.network);
            case HeaderColumn:       return a.header < b.header;
            case TagColumn:          return a.tag < b.tag;
            default:                 return false;
            }
        });

    endResetModel();
}