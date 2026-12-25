#ifndef TEMPLATECHANNELMODEL_H
#define TEMPLATECHANNELMODEL_H

#include <QAbstractTableModel>
#include <QList>
#include <optional>

#include "loracommonstruct.h"

// 模板详情里的"通道"表格模型（UI 层）：一行 = 一颗芯片。
// 在线表与历史表共用本模型，区别只在灌进来的数据与"启用"列：
//   在线表 → AppService::onlineChipsAsync()，只做在线情况展示，无启用列；
//   历史表 → DataService::loadScanChannels()，带启用列，启用态取自库里的 is_enable。
// 最终下发只认历史表（库里 is_enable=1 的行），在线表不参与落库。
// 本模型只做呈现与勾选态维护，不查库、不持有业务状态。
class templatechannelmodel : public QAbstractTableModel
{
    Q_OBJECT
public:
    // 一行 = 芯片身份 + 该行启用态
    struct Channel {
        ChipRef chip;
        bool    enabled = true;
    };

    enum Column {
        EnableColumn,       // 启用（勾选框）
        McuColumn,          // MCU 的 ID
        ChipColumn,         // 芯片的 ID
        OperationColumn,    // 操作列（视图放按钮用）
        ColumnCount = OperationColumn + 1
    };

    explicit templatechannelmodel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    void sort(int column, Qt::SortOrder order) override;

    // 在线表没有启用列：关掉后该列不再返回任何内容，也不可勾选
    void setEnableColumnVisible(bool visible);
    bool isEnableColumnVisible() const { return m_enableVisible; }

    void setChannels(const QList<Channel> &list);   // 全量替换（刷新列表）
    void setChips(const QList<ChipRef> &list);      // 便捷入口：全部按启用处理
    int chipCount() const;
    std::optional<ChipRef> chipAt(int row) const;
    bool isEnabled(int row) const;
    void setEnabled(int row, bool on);

signals:
    // 勾选变化后通知上层（历史表用于回写库）
    void enabledToggled(int row, bool on);

private:
    QList<Channel> m_rows;
    bool m_enableVisible = true;
};

#endif // TEMPLATECHANNELMODEL_H