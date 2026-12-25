#ifndef TEMPLATEMONITORADDEDMODEL_H
#define TEMPLATEMONITORADDEDMODEL_H

#include "globalconfig.h"
#include <QAbstractTableModel>
#include <QList>
#include <optional>

#include "templateservice.h"

// 重点监测页"已添加"的表格模型：一行 = template_monitor 的一条监测条目。
// 与 templatechannelmodel 同一形态：只做呈现与勾选态维护，不查库、不持有业务状态，
// 数据由上层（TemplateMonitorAddedWidget::loadPage）按页查库后灌进来（只放当前页）。
// 行结构直接用库里那条记录的 TemplateMonitorItem：勾选要按 id 回写、删除要按 id 定位。
class templatemonitoraddedmodel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        EnableColumn,           // 是否启用（勾选框）
        FreqColumn,             // 频率
        BwColumn,               // 带宽
        SfColumn,               // SF
        SizeColumn,             // 数据长度
        NetworkColumn,          // 网络（按模板同步字推导）
        HeaderColumn,           // 可选头
        IqColumn,               // IQ 翻转
        LdroColumn,             // 低速率优化
        CrColumn,               // CR 掩码
        CrcColumn,              // CRC
        CreatedAtColumn,        // 添加时间
        OperationColumn,        // 操作列（视图放按钮用，模型只提供表头）
        ColumnCount = OperationColumn + 1
    };

    explicit templatemonitoraddedmodel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    void sort(int column, Qt::SortOrder order) override;

    // 网络列不落在条目表里：同步字是模板级信息，由上层把模板的同步字传进来
    void setSyncWord(quint16 syncWord);

    // 整页替换（翻页/刷新都走这里；模型只持有当前页）
    void setRows(const QList<TemplateMonitorItem> &rows);
    void clearRows();
    // 按行取原始记录（操作列的删除、勾选回写都靠它拿 id）
    std::optional<TemplateMonitorItem> rowAt(int row) const;
    int itemCount() const;

signals:
    // 勾选变化后通知上层（用于回写库）
    void enabledToggled(int row, bool on);

private:
    QList<TemplateMonitorItem> m_rows;
    quint16 m_syncWord = GlobalConfig::kDefaultSyncWord;
};

#endif // TEMPLATEMONITORADDEDMODEL_H