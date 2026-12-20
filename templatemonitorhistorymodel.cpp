#include "templatemonitorhistorymodel.h"

#include <algorithm>
#include <QDateTime>
#include <QStringList>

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

// SF 存的是位图（bit0=SF5 … bit7=SF12，与命中表写库口径一致）：逐位摊成 "6/8/10"
QString sfText(quint16 sfBit)
{
    if (sfBit == 0) {
        return QString();
    }
    QStringList parts;
    for (int bit = 0; bit < 8; ++bit) {
        if (sfBit & (1u << bit)) {
            parts << QString::number(bit + 5);      // bit0 = SF5
        }
    }
    return parts.join(QLatin1Char('/'));
}

// 同步字按 16 进制显示，和模板里填 0x3444 的习惯一致
QString syncText(quint16 syncWord)
{
    return QStringLiteral("0x%1").arg(syncWord, 4, 16, QLatin1Char('0'));
}

// 网络：库里没有独立字段时按同步字惯例推导（0x3444 公网 / 0x1424 私网），
// 上层显式给了 network 就以它为准
QString networkText(const monitorHistoryRow &row)
{
    if (!row.network.isEmpty()) {
        return row.network;
    }
    switch (row.sync_word) {
    case 0x3444: return QStringLiteral("公网");
    case 0x1424: return QStringLiteral("私网");
    default:     return syncText(row.sync_word);
    }
}

// 可选头：库里 0=显式 1=隐式
QString headerText(bool header)
{
    return header ? QStringLiteral("隐式") : QStringLiteral("显式");
}

// tag 是命中帧的 IRQ 位图，按 16 进制展示（与固件寄存器口径一致）
QString tagText(quint16 tag)
{
    return QStringLiteral("0x%1").arg(tag, 4, 16, QLatin1Char('0'));
}

// 数据类型文本（统一历史视图的来源标识）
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
        // 扫描分两种：真命中（confirmed，参数实测，有啥显示啥）与仅 CAD 检出（无帧，
        // 参数未知）。只有后者才按"未知"处理——同步头/网络/可选头/检测次数均无实测值 → "-"
        //（对齐 New signal_model 的展示规则：数据层带全套，界面按来源选择性显示）
        const bool unknown = (row.dataType == 0 && !row.confirmed);
        switch (index.column()) {
        case DataTypeColumn:      return typeText(row.dataType);
        case FreqColumn:          return QString::number(row.freq_hz / 1000000.0, 'f', 3) + " MHz";
        case BwColumn:            return bwText(row.bw);
        case SfColumn:            return sfText(row.sf_bit);
        case LevelColumn:         return row.level;
        case FirstCaptureColumn:  return formatCaptureTime(row.first_capture_time);
        case LastCaptureColumn:   return formatCaptureTime(row.last_capture_time);
        case CaptureCountColumn:  return row.hit_count;
        case DetectCountColumn:   return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(row.detect_count);
        case SyncWordColumn:      return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(syncText(row.sync_word));
        case NetworkColumn:       return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(networkText(row));
        case HeaderColumn:        return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(headerText(row.header));
        case TagColumn:           return unknown ? QVariant(QStringLiteral("-"))
                                                 : QVariant(tagText(row.tag));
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
            case SfColumn:           return a.sf_bit < b.sf_bit;
            case LevelColumn:        return a.level < b.level;
            case FirstCaptureColumn: return a.first_capture_time < b.first_capture_time;
            case LastCaptureColumn:  return a.last_capture_time < b.last_capture_time;
            case CaptureCountColumn: return a.hit_count < b.hit_count;
            case DetectCountColumn:  return a.detect_count < b.detect_count;
            case SyncWordColumn:     return a.sync_word < b.sync_word;
            case NetworkColumn:      return networkText(a) < networkText(b);
            case HeaderColumn:       return a.header < b.header;
            case TagColumn:          return a.tag < b.tag;
            default:                 return false;
            }
        });

    endResetModel();
}