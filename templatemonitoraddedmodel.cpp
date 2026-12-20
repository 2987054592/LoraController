#include "templatemonitoraddedmodel.h"

#include <algorithm>
#include <QDateTime>
#include <QStringList>

namespace {

// 频率按 MHz 显示，和"历史检测记录"页保持同一种写法
QString freqText(quint32 freqHz)
{
    return QString::number(freqHz / 1000000.0, 'f', 3) + QStringLiteral(" MHz");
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

// 网络：条目表不存网络，按模板的同步字惯例推导（0x3444 公网 / 0x1424 私网）
QString networkText(quint16 syncWord)
{
    switch (syncWord) {
    case 0x3444: return QStringLiteral("公网");
    case 0x1424: return QStringLiteral("私网");
    default:     return QStringLiteral("0x%1").arg(syncWord, 4, 16, QLatin1Char('0'));
    }
}

// 可选头：库里 0=显式 1=隐式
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

// 数据长度：库里存起始/终止两个值。
//   0/0        = 未知（历史导入时命中帧没带长度）→ "-"
//   终止 > 起始 = 范围（如 1-255）
//   终止 <= 起始 = 单值
QString sizeText(quint16 sizeMin, quint16 sizeMax)
{
    if (sizeMin == 0 && sizeMax == 0) {
        return QStringLiteral("-");
    }
    if (sizeMax > sizeMin) {
        return QStringLiteral("%1-%2").arg(sizeMin).arg(sizeMax);
    }
    return QString::number(sizeMin);
}

// 添加时间按毫秒时间戳存，0 表示没有记录（旧库补列前的行）
QString formatCreatedAt(qint64 ms)
{
    if (ms <= 0) {
        return QStringLiteral("—");
    }
    return QDateTime::fromMSecsSinceEpoch(ms).toString(
        QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

} // namespace

templatemonitoraddedmodel::templatemonitoraddedmodel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

int templatemonitoraddedmodel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return m_rows.size();
}

int templatemonitoraddedmodel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent);
    return ColumnCount;
}

QVariant templatemonitoraddedmodel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
        return QVariant();
    }
    const TemplateMonitorItem &row = m_rows.at(index.row());

    if (role == Qt::DisplayRole) {
        // 扫描导入分两种：真命中（historyType=3，参数实测，有啥填啥）与
        // 仅 CAD 检出/无帧（historyType=0，解调参数未知）。后者库里只是下发的兜底
        // 默认值，界面按来源标"未知"，不能拿默认值冒充结论。
        const bool paramsUnknown = (row.historyType == 0);
        switch (index.column()) {
        case EnableColumn:    return QString();   // 只有勾选框，不显示文字
        case FreqColumn:      return freqText(row.freqHz);
        case BwColumn:        return bwText(row.bw);
        case SfColumn:        return row.sf;
        case SizeColumn:      return sizeText(row.size, row.sizeMax);
        case NetworkColumn:   return paramsUnknown ? QStringLiteral("-") : networkText(m_syncWord);
        case HeaderColumn:    return paramsUnknown ? QStringLiteral("-") : headerText(row.header);
        case IqColumn:        return paramsUnknown ? QStringLiteral("-")
                                                  : (row.iqReverse ? QStringLiteral("是")
                                                                   : QStringLiteral("否"));
        case LdroColumn:      return paramsUnknown ? QStringLiteral("-")
                                                  : (row.ldro ? QStringLiteral("是")
                                                              : QStringLiteral("否"));
        case CrColumn:        return paramsUnknown ? QStringLiteral("-") : crMaskText(row.crMask);
        case CrcColumn:       return paramsUnknown ? QStringLiteral("-")
                                                  : (row.crcEnable ? QStringLiteral("开启")
                                                                   : QStringLiteral("关闭"));
        case CreatedAtColumn: return formatCreatedAt(row.createdAt);
        default:              return QVariant();
        }
    }
    if (role == Qt::CheckStateRole) {
        // 只有启用列带勾选框，其余列不返回勾选态
        return (index.column() == EnableColumn)
                ? QVariant(row.isEnable ? Qt::Checked : Qt::Unchecked)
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

bool templatemonitoraddedmodel::setData(const QModelIndex &index, const QVariant &value,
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

QVariant templatemonitoraddedmodel::headerData(int section, Qt::Orientation orientation,
                                               int role) const
{
    if (orientation != Qt::Horizontal)
        return QVariant();

    // 表头与单元格内容一样居中，启用列表头正对勾选框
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
    case CreatedAtColumn: return "添加时间";
    case OperationColumn: return "操作";
    }
    return QVariant();
}

Qt::ItemFlags templatemonitoraddedmodel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags f = QAbstractTableModel::flags(index);
    // 只有启用列可勾选；其余列一律不可就地编辑（改参数走手动添加/编辑弹窗）
    if (index.isValid() && index.column() == EnableColumn)
        f |= Qt::ItemIsUserCheckable;
    return f;
}

void templatemonitoraddedmodel::setSyncWord(quint16 syncWord)
{
    if (m_syncWord == syncWord)
        return;
    m_syncWord = syncWord;
    if (m_rows.isEmpty())
        return;
    emit dataChanged(index(0, NetworkColumn), index(m_rows.size() - 1, NetworkColumn));
}

void templatemonitoraddedmodel::setRows(const QList<TemplateMonitorItem> &rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
}

void templatemonitoraddedmodel::clearRows()
{
    if (m_rows.isEmpty())
        return;
    beginResetModel();
    m_rows.clear();
    endResetModel();
}

std::optional<TemplateMonitorItem> templatemonitoraddedmodel::rowAt(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return std::nullopt;
    return m_rows.at(row);
}

int templatemonitoraddedmodel::itemCount() const
{
    return m_rows.size();
}

void templatemonitoraddedmodel::sort(int column, Qt::SortOrder order)
{
    // 操作列不参与排序（与 templatechannelmodel / templatemonitorhistorymodel 一致）
    if (column < 0 || column >= OperationColumn)
        return;

    beginResetModel();

    std::stable_sort(m_rows.begin(), m_rows.end(),
        [column, order](const TemplateMonitorItem &lhs, const TemplateMonitorItem &rhs) {
            // 降序时交换比较对象，不能对 less 取反：!less 对相等元素返回 true，
            // 违反严格弱序，std::stable_sort 会越界读写导致闪退
            const TemplateMonitorItem &a = order == Qt::AscendingOrder ? lhs : rhs;
            const TemplateMonitorItem &b = order == Qt::AscendingOrder ? rhs : lhs;
            switch (column) {
            case EnableColumn:
                return a.isEnable < b.isEnable;
            case FreqColumn:
                return a.freqHz < b.freqHz;
            case BwColumn:
                return a.bw < b.bw;
            case SfColumn:
                return a.sf < b.sf;
            case SizeColumn:
                // 起始相同再按终止比，保证范围行与单值行的先后稳定
                return a.size != b.size ? a.size < b.size : a.sizeMax < b.sizeMax;
            case HeaderColumn:
                return a.header < b.header;
            case IqColumn:
                return a.iqReverse < b.iqReverse;
            case LdroColumn:
                return a.ldro < b.ldro;
            case CrColumn:
                return a.crMask < b.crMask;
            case CrcColumn:
                return a.crcEnable < b.crcEnable;
            case CreatedAtColumn:
                return a.createdAt < b.createdAt;
            default:
                return false;
            }
        });

    endResetModel();
}