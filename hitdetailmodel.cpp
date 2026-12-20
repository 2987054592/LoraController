#include "hitdetailmodel.h"

#include <QDateTime>

namespace {

QString formatCaptureTime(qint64 ms)
{
    if (ms <= 0) {
        return QString();
    }
    return QDateTime::fromMSecsSinceEpoch(ms).toString(
        QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

QString tagText(quint16 tag)
{
    return QStringLiteral("0x%1").arg(tag, 4, 16, QLatin1Char('0'));
}

} // namespace

HitDetailModel::HitDetailModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

void HitDetailModel::setRows(const QList<HitDetailRow> &rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
}

const HitDetailRow *HitDetailModel::rowAt(int row) const
{
    if (row < 0 || row >= m_rows.size()) {
        return nullptr;
    }
    return &m_rows.at(row);
}

int HitDetailModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_rows.size();
}

int HitDetailModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return ColumnCount;
}

QVariant HitDetailModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
        return QVariant();
    }
    const HitDetailRow &row = m_rows.at(index.row());
    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case CapturedAtColumn: return formatCaptureTime(row.capturedAtMs);
        case DeviceColumn:     return QStringLiteral("设备%1/芯片%2")
                                      .arg(quint32(row.deviceId))
                                      .arg(row.chip);
        case LevelColumn:      return row.rssi;
        case CrColumn:         return row.cr;
        case SizeColumn:       return row.size;
        case TagColumn:        return tagText(row.tag);
        default:               return QVariant();
        }
    }
    if (role == Qt::TextAlignmentRole) {
        return QVariant(Qt::AlignCenter);
    }
    return QVariant();
}

QVariant HitDetailModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal) {
        return QVariant();
    }
    if (role == Qt::TextAlignmentRole) {
        return QVariant(Qt::AlignCenter);
    }
    if (role != Qt::DisplayRole) {
        return QVariant();
    }
    switch (section) {
    case CapturedAtColumn: return QStringLiteral("捕获时间");
    case DeviceColumn:     return QStringLiteral("设备/芯片");
    case LevelColumn:      return QStringLiteral("电平");
    case CrColumn:         return QStringLiteral("CR");
    case SizeColumn:       return QStringLiteral("数据长度");
    case TagColumn:        return QStringLiteral("Tag");
    default:               return QVariant();
    }
}
