#ifndef TEMPLATEGUARDADDEDMODEL_H
#define TEMPLATEGUARDADDEDMODEL_H

#include "globalconfig.h"
#include <QAbstractTableModel>
#include <QList>
#include <optional>

#include "templateservice.h"

// 控守页"已添加"的表格模型：一行 = template_guard 的一条控守条目。
// 控守条目参数都是唯一固定值（单 CR / 单数据长度），不显示范围。
class templateguardaddedmodel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        EnableColumn,           // 是否启用（勾选框）
        FreqColumn,             // 频率
        BwColumn,               // 带宽
        SfColumn,               // SF
        SizeColumn,             // 数据长度（唯一值）
        NetworkColumn,          // 网络（按模板同步字推导）
        HeaderColumn,           // 可选头
        IqColumn,               // IQ 翻转
        LdroColumn,             // 低速率优化
        CrColumn,               // CR 掩码（bit0=CR1 … bit3=CR4，多值即任务内遍历）
        CrcColumn,              // CRC
        OperationColumn,        // 操作列
        ColumnCount = OperationColumn + 1
    };

    explicit templateguardaddedmodel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    void sort(int column, Qt::SortOrder order) override;

    void setSyncWord(quint16 syncWord);
    void setRows(const QList<TemplateGuardItem> &rows);
    void clearRows();
    std::optional<TemplateGuardItem> rowAt(int row) const;
    int itemCount() const;

signals:
    void enabledToggled(int row, bool on);

private:
    QList<TemplateGuardItem> m_rows;
    quint16 m_syncWord = GlobalConfig::kDefaultSyncWord;
};

#endif // TEMPLATEGUARDADDEDMODEL_H