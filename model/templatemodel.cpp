#include "globalconfig.h"
#include "templatemodel.h"

#include <QDateTime>

#include <algorithm>

templatemodel::templatemodel(QObject *parent) : QAbstractTableModel(parent) {}

int templatemodel::rowCount(const QModelIndex &parent) const {
    Q_UNUSED(parent);
    return m_templates.size();
}

int templatemodel::columnCount(const QModelIndex &parent) const {
    Q_UNUSED(parent);
    return ColumnCount;
}

QVariant templatemodel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_templates.size()) {
        return QVariant();
    }
    const TemplateInfo &info = m_templates.at(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case ShortcutColumn: return QString();
        case NameColumn:     return info.name;
        case TypeColumn:     return typeText(info.type);
        case CreatedColumn:  return timeText(info.createdAt);
        case UpdatedColumn:  return timeText(info.updatedAt);
        default:             return QVariant();
        }
    }
    if (role == Qt::CheckStateRole) {
        // 只有快速启动列带勾选框，其余列不返回勾选态
        return (index.column() == ShortcutColumn)
                ? QVariant(info.isShortcut ? Qt::Checked : Qt::Unchecked)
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

bool templatemodel::setData(const QModelIndex &index, const QVariant &value, int role) {
    if (!index.isValid() || role != Qt::CheckStateRole
        || index.column() != ShortcutColumn
        || index.row() < 0 || index.row() >= m_templates.size()) {
        return false;
    }

    const bool on = (value.toInt() == Qt::Checked);
    if (m_templates.at(index.row()).isShortcut == on) {
        return false;
    }

    m_templates[index.row()].isShortcut = on;
    emit dataChanged(index, index, { Qt::CheckStateRole });
    emit shortcutToggled(index.row(), on);
    return true;
}

QVariant templatemodel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal)
        return QVariant();

    // 表头与单元格内容一样居中，勾选列表头正对勾选框
    if (role == Qt::TextAlignmentRole)
        return QVariant(Qt::AlignCenter);

    if (role != Qt::DisplayRole)
        return QVariant();

    switch (section) {
        case ShortcutColumn:  return "快速启动";
        case NameColumn:      return "模板名称";
        case TypeColumn:      return "模板类型";
        case CreatedColumn:   return "创建时间";
        case UpdatedColumn:   return "最后修改时间";
        case OperationColumn: return "操作";
    }
    return QVariant();
}

Qt::ItemFlags templatemodel::flags(const QModelIndex &index) const {
    Qt::ItemFlags f = QAbstractTableModel::flags(index);
    // 只有快速启动列可勾选；名称等列一律不可就地编辑（改名走编辑页）
    if (index.isValid() && index.column() == ShortcutColumn)
        f |= Qt::ItemIsUserCheckable;
    return f;
}

void templatemodel::setTemplates(const QList<TemplateInfo> &list) {
    beginResetModel();
    m_templates = list;
    endResetModel();
}

void templatemodel::setShortcut(int row, bool on, qint64 updatedAtMs) {
    if (row < 0 || row >= m_templates.size())
        return;

    bool changed = false;
    if (m_templates.at(row).isShortcut != on) {
        m_templates[row].isShortcut = on;
        changed = true;
    }
    if (updatedAtMs > 0 && m_templates.at(row).updatedAt != updatedAtMs) {
        m_templates[row].updatedAt = updatedAtMs;
        changed = true;
    }
    if (!changed)
        return;

    // 勾选态与最后修改时间在同一行，整行刷新一次即可
    emit dataChanged(index(row, 0), index(row, ColumnCount - 1),
                     { Qt::CheckStateRole, Qt::DisplayRole });
}

int templatemodel::templateCount() const {
    return m_templates.size();
}

std::optional<TemplateInfo> templatemodel::templateAt(int row) const {
    if (row < 0 || row >= m_templates.size())
        return std::nullopt;
    return m_templates.at(row);
}

QString templatemodel::typeText(TemplateType type) {
    switch (type) {
    case TemplateType::Scan:    return QStringLiteral("扫描");
    case TemplateType::Primary: return QStringLiteral("重点监测");
    case TemplateType::DMRx:    return QStringLiteral("控守");
    default:                    return QStringLiteral("未知");
    }
}

QString templatemodel::timeText(qint64 ms) {
    if (ms <= 0)
        return QStringLiteral("-");
    return QDateTime::fromMSecsSinceEpoch(ms).toString(GlobalConfig::timeFormat());
}

void templatemodel::sort(int column, Qt::SortOrder order) {
    if (column < 0 || column >= OperationColumn)
        return;

    beginResetModel();

    std::stable_sort(m_templates.begin(), m_templates.end(),
        [column, order](const TemplateInfo &lhs, const TemplateInfo &rhs) {
            // 降序时交换比较对象，不能对 less 取反：!less 对相等元素返回 true，
            // 违反严格弱序，std::stable_sort 会越界读写导致闪退
            const TemplateInfo &a = order == Qt::AscendingOrder ? lhs : rhs;
            const TemplateInfo &b = order == Qt::AscendingOrder ? rhs : lhs;
            switch (column) {
            case ShortcutColumn: return a.isShortcut < b.isShortcut;
            case NameColumn:     return QString::localeAwareCompare(a.name, b.name) < 0;
            case TypeColumn:     return static_cast<int>(a.type) < static_cast<int>(b.type);
            case CreatedColumn:  return a.createdAt < b.createdAt;
            case UpdatedColumn:  return a.updatedAt < b.updatedAt;
            default:             return false;
            }
        });

    endResetModel();
}