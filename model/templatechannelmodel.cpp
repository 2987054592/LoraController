#include "templatechannelmodel.h"

#include <algorithm>

templatechannelmodel::templatechannelmodel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int templatechannelmodel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_rows.size();
}

int templatechannelmodel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return ColumnCount;
}

QVariant templatechannelmodel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
        return QVariant();
    }
    // 在线表不显示启用列：该列一律不返回内容
    if (index.column() == EnableColumn && !m_enableVisible) {
        return QVariant();
    }
    const Channel &row = m_rows.at(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case EnableColumn: return QString();   // 只有勾选框，不显示文字
        case McuColumn:    return QString::number(row.chip.deviceId);
        case ChipColumn:   return QString::number(row.chip.chip);
        default:           return QVariant();
        }
    }
    if (role == Qt::CheckStateRole) {
        // 只有启用列带勾选框，其余列不返回勾选态
        return (index.column() == EnableColumn)
                ? QVariant(row.enabled ? Qt::Checked : Qt::Unchecked)
                : QVariant();
    }
    if (role == Qt::TextAlignmentRole) {
        // 数据列内容居中；操作列（按钮）不参与对齐，交给视图
        return (index.column() == OperationColumn)
                ? QVariant()
                : QVariant(Qt::AlignCenter);
    }
    return QVariant();
}

bool templatechannelmodel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || role != Qt::CheckStateRole
            || index.column() != EnableColumn || !m_enableVisible
            || index.row() < 0 || index.row() >= m_rows.size()) {
        return false;
    }

    const bool on = (value.toInt() == Qt::Checked);
    if (m_rows.at(index.row()).enabled == on) {
        return false;
    }

    m_rows[index.row()].enabled = on;
    emit dataChanged(index, index, { Qt::CheckStateRole });
    emit enabledToggled(index.row(), on);
    return true;
}

QVariant templatechannelmodel::headerData(int section, Qt::Orientation orientation,
                                          int role) const
{
    if (orientation != Qt::Horizontal)
        return QVariant();

    // 在线表不显示启用列，表头也不返回文字
    if (section == EnableColumn && !m_enableVisible)
        return QVariant();

    // 表头与单元格内容一样居中，启用列表头正对勾选框
    if (role == Qt::TextAlignmentRole)
        return QVariant(Qt::AlignCenter);

    if (role != Qt::DisplayRole)
        return QVariant();

    switch (section) {
        case EnableColumn:    return "启用";
        case McuColumn:       return "MCU 的 ID";
        case ChipColumn:      return "芯片的 ID";
        case OperationColumn: return "操作";
    }
    return QVariant();
}

Qt::ItemFlags templatechannelmodel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags f = QAbstractTableModel::flags(index);
    // 只有启用列可勾选；ID 列一律不可就地编辑（改参数走编辑弹窗）
    if (index.isValid() && index.column() == EnableColumn && m_enableVisible)
        f |= Qt::ItemIsUserCheckable;
    return f;
}

void templatechannelmodel::setEnableColumnVisible(bool visible)
{
    if (m_enableVisible == visible)
        return;
    m_enableVisible = visible;
    if (m_rows.isEmpty())
        return;
    emit dataChanged(index(0, EnableColumn), index(m_rows.size() - 1, EnableColumn));
}

void templatechannelmodel::sort(int column, Qt::SortOrder order)
{
    // 操作列不参与排序（与 lorascanmodel / templatemodel 一致）
    if (column < 0 || column >= OperationColumn)
        return;

    beginResetModel();

    std::stable_sort(m_rows.begin(), m_rows.end(),
        [column, order](const Channel &lhs, const Channel &rhs) {
            // 降序时交换比较对象，不能对 less 取反：!less 对相等元素返回 true，
            // 违反严格弱序，std::stable_sort 会越界读写导致闪退
            const Channel &a = order == Qt::AscendingOrder ? lhs : rhs;
            const Channel &b = order == Qt::AscendingOrder ? rhs : lhs;
            switch (column) {
            case EnableColumn:
                if (a.enabled != b.enabled)
                    return a.enabled < b.enabled;
                if (a.chip.deviceId != b.chip.deviceId)
                    return a.chip.deviceId < b.chip.deviceId;
                return a.chip.chip < b.chip.chip;
            case McuColumn:
                if (a.chip.deviceId != b.chip.deviceId)
                    return a.chip.deviceId < b.chip.deviceId;
                return a.chip.chip < b.chip.chip;
            case ChipColumn:
                if (a.chip.chip != b.chip.chip)
                    return a.chip.chip < b.chip.chip;
                return a.chip.deviceId < b.chip.deviceId;
            default:
                return false;
            }
        });

    endResetModel();
}

void templatechannelmodel::setChannels(const QList<Channel> &list)
{
    beginResetModel();
    m_rows = list;
    endResetModel();
}

void templatechannelmodel::setChips(const QList<ChipRef> &list)
{
    QList<Channel> rows;
    rows.reserve(list.size());
    for (const ChipRef &chip : list) {
        Channel row;
        row.chip = chip;
        row.enabled = true;
        rows.append(row);
    }
    setChannels(rows);
}

int templatechannelmodel::chipCount() const
{
    return m_rows.size();
}

std::optional<ChipRef> templatechannelmodel::chipAt(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return std::nullopt;
    return m_rows.at(row).chip;
}

bool templatechannelmodel::isEnabled(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return false;
    return m_rows.at(row).enabled;
}

void templatechannelmodel::setEnabled(int row, bool on)
{
    if (row < 0 || row >= m_rows.size())
        return;
    if (m_rows.at(row).enabled == on)
        return;

    m_rows[row].enabled = on;
    const QModelIndex idx = index(row, EnableColumn);
    emit dataChanged(idx, idx, { Qt::CheckStateRole });
    emit enabledToggled(row, on);
}