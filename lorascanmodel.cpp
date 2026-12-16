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

} // namespace

lorascanmodel::lorascanmodel(QObject *parent) : QAbstractTableModel(parent) {}

int lorascanmodel::rowCount(const QModelIndex &parent) const {
    Q_UNUSED(parent);
    return m_scanList.size();
}

int lorascanmodel::columnCount(const QModelIndex &parent) const {
    Q_UNUSED(parent);
    return ColumnCount;
}

QVariant lorascanmodel::data(const QModelIndex &index, int role) const {
    if (!index.isValid()) {
        return QVariant();
    }
    if (role == Qt::DisplayRole) {
        const scanStruct &info = m_scanList.at(index.row());
        switch (index.column()) {
        case HzColumn:
            return QString::number(info.freq_hz / 1000000.0, 'f', 3) + " MHz";
        case SfColumn:
            return info.sf;
        case LevelColumn:
            return info.level;
        case FirstCaptureColumn:
            return formatCaptureTime(info.first_capture_time);
        case FinallyCaptureColumn:
            return formatCaptureTime(info.finally_capture_time);
        case CaptureCountColumn:
            return info.capture_count;
        case KeyMonitorColumn:
            return info.key_monitoring ? "是" : "否";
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
        case SfColumn:             return "SF";
        case LevelColumn:          return "电平";
        case FirstCaptureColumn:   return "首次捕获";
        case FinallyCaptureColumn: return "最后捕获";
        case CaptureCountColumn:   return "次数";
        case KeyMonitorColumn:     return "重点";
        case OperationColumn:      return "操作";
    }
    return QVariant();
}

void lorascanmodel::addScan(const scanStruct &info) {
    beginInsertRows(QModelIndex(), m_scanList.size(), m_scanList.size());
    m_scanList.append(info);
    endInsertRows();
}

void lorascanmodel::applyScan(const scanStruct &info) {
    // 同频同 SF 视为同一条信号：合并而不是追加，避免持续上报把表刷爆
    for (int row = 0; row < m_scanList.size(); ++row) {
        scanStruct &item = m_scanList[row];
        if (item.freq_hz != info.freq_hz || item.sf != info.sf) {
            continue;
        }
        item.level = info.level;
        item.finally_capture_time = info.finally_capture_time;
        item.capture_count += 1;
        emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
        return;
    }
    addScan(info);
}

void lorascanmodel::clearScans() {
    if (m_scanList.isEmpty()) {
        return;
    }
    beginResetModel();
    m_scanList.clear();
    endResetModel();
}

void lorascanmodel::removeScanAt(int row) {
    if (row < 0 || row >= m_scanList.size())
        return;
    beginRemoveRows(QModelIndex(), row, row);
    m_scanList.removeAt(row);
    endRemoveRows();
}

int lorascanmodel::scanCount() const {
    return m_scanList.size();
}

std::optional<scanStruct> lorascanmodel::scanAt(int row) const {
    if (row < 0 || row >= m_scanList.size())
        return std::nullopt;
    return m_scanList.at(row);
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
            case SfColumn:             return a.sf < b.sf;
            case LevelColumn:          return a.level < b.level;
            case FirstCaptureColumn:   return a.first_capture_time < b.first_capture_time;
            case FinallyCaptureColumn: return a.finally_capture_time < b.finally_capture_time;
            case CaptureCountColumn:   return a.capture_count < b.capture_count;
            case KeyMonitorColumn:     return a.key_monitoring < b.key_monitoring;
            default:                   return false;
            }
        });

    endResetModel();
}