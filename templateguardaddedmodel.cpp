#include "templateguardaddedmodel.h"

#include <algorithm>
#include <QStringList>

namespace {

QString freqText(quint32 freqHz)
{
    return QString::number(freqHz / 1000000.0, 'f', 3) + QStringLiteral(" MHz");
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

QString networkText(quint16 syncWord)
{
    switch (syncWord) {
    case 0x3444: return QStringLiteral("公网");
    case 0x1424: return QStringLiteral("私网");
    default:     return QStringLiteral("0x%1").arg(syncWord, 4, 16, QLatin1Char('0'));
    }
}

QString headerText(bool header)
{
    return header ? QStringLiteral("隐式") : QStringLiteral("显式");
}

// CR 掩码：bit0=CR1 … bit3=CR4，多位即任务内逐个遍历，摊成 "1/2/3/4"
QString crMaskText(quint8 crMask)
{
    QStringList parts;
    for (int bit = 0; bit < 4; ++bit) {
        if (crMask & (1u << bit)) {
            parts << QString::number(bit + 1);      // bit0 = CR1
        }
    }
    return parts.isEmpty() ? QStringLiteral("无") : parts.join(QLatin1Char('/'));
}

} // namespace

templateguardaddedmodel::templateguardaddedmodel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int templateguardaddedmodel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_rows.size();
}

int templateguardaddedmodel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return ColumnCount;
}

QVariant templateguardaddedmodel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
        return QVariant();
    }
    const TemplateGuardItem &row = m_rows.at(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case EnableColumn:    return QString();
        case FreqColumn:      return freqText(row.freqHz);
        case BwColumn:        return bwText(row.bw);
        case SfColumn:        return row.sf;
        case SizeColumn:      return row.size == 0 ? QStringLiteral("-") : QString::number(row.size);
        case NetworkColumn:   return networkText(m_syncWord);
        case HeaderColumn:    return headerText(row.header);
        case IqColumn:        return row.iqReverse ? QStringLiteral("是") : QStringLiteral("否");
        case LdroColumn:      return row.ldro ? QStringLiteral("是") : QStringLiteral("否");
        case CrColumn:        return crMaskText(row.crMask);
        case CrcColumn:       return row.crcEnable ? QStringLiteral("开启") : QStringLiteral("关闭");
        default:              return QVariant();
        }
    }
    if (role == Qt::CheckStateRole) {
        return (index.column() == EnableColumn)
                ? QVariant(row.isEnable ? Qt::Checked : Qt::Unchecked)
                : QVariant();
    }
    if (role == Qt::TextAlignmentRole) {
        return (index.column() == OperationColumn)
                ? QVariant()
                : QVariant(Qt::AlignCenter);
    }
    return QVariant();
}

bool templateguardaddedmodel::setData(const QModelIndex &index, const QVariant &value,
                                      int role)
{
    if (!index.isValid() || role != Qt::CheckStateRole
            || index.column() != EnableColumn
            || index.row() < 0 || index.row() >= m_rows.size()) {
        return false;
    }
    const bool on = (value.toInt() == Qt::Checked);
    if (m_rows.at(index.row()).isEnable == on) {
        return false;
    }
    m_rows[index.row()].isEnable = on;
    emit dataChanged(index, index, { Qt::CheckStateRole });
    emit enabledToggled(index.row(), on);
    return true;
}

QVariant templateguardaddedmodel::headerData(int section, Qt::Orientation orientation,
                                             int role) const
{
    if (orientation != Qt::Horizontal)
        return QVariant();
    if (role == Qt::TextAlignmentRole)
        return QVariant(Qt::AlignCenter);
    if (role != Qt::DisplayRole)
        return QVariant();

    switch (section) {
    case EnableColumn:    return "是否启用";
    case FreqColumn:      return "频率";
    case BwColumn:        return "带宽";
    case SfColumn:        return "SF";
    case SizeColumn:      return "数据长度";
    case NetworkColumn:   return "网络";
    case HeaderColumn:    return "可选头";
    case IqColumn:        return "IQ 翻转";
    case LdroColumn:      return "LDRO";
    case CrColumn:        return "CR 掩码";
    case CrcColumn:       return "CRC";
    case OperationColumn: return "操作";
    }
    return QVariant();
}

Qt::ItemFlags templateguardaddedmodel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags f = QAbstractTableModel::flags(index);
    if (index.isValid() && index.column() == EnableColumn)
        f |= Qt::ItemIsUserCheckable;
    return f;
}

void templateguardaddedmodel::setSyncWord(quint16 syncWord)
{
    if (m_syncWord == syncWord)
        return;
    m_syncWord = syncWord;
    if (m_rows.isEmpty())
        return;
    emit dataChanged(index(0, NetworkColumn), index(m_rows.size() - 1, NetworkColumn));
}

void templateguardaddedmodel::setRows(const QList<TemplateGuardItem> &rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
}

void templateguardaddedmodel::clearRows()
{
    if (m_rows.isEmpty())
        return;
    beginResetModel();
    m_rows.clear();
    endResetModel();
}

std::optional<TemplateGuardItem> templateguardaddedmodel::rowAt(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return std::nullopt;
    return m_rows.at(row);
}

int templateguardaddedmodel::itemCount() const
{
    return m_rows.size();
}

void templateguardaddedmodel::sort(int column, Qt::SortOrder order)
{
    if (column < 0 || column >= OperationColumn)
        return;

    beginResetModel();
    std::stable_sort(m_rows.begin(), m_rows.end(),
        [column, order](const TemplateGuardItem &lhs, const TemplateGuardItem &rhs) {
            const TemplateGuardItem &a = order == Qt::AscendingOrder ? lhs : rhs;
            const TemplateGuardItem &b = order == Qt::AscendingOrder ? rhs : lhs;
            switch (column) {
            case EnableColumn: return a.isEnable < b.isEnable;
            case FreqColumn:   return a.freqHz < b.freqHz;
            case BwColumn:     return a.bw < b.bw;
            case SfColumn:     return a.sf < b.sf;
            case SizeColumn:   return a.size < b.size;
            case HeaderColumn: return a.header < b.header;
            case IqColumn:     return a.iqReverse < b.iqReverse;
            case LdroColumn:   return a.ldro < b.ldro;
            case CrColumn:     return a.crMask < b.crMask;
            case CrcColumn:    return a.crcEnable < b.crcEnable;
            default:           return false;
            }
        });
    endResetModel();
}