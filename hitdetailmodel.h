#ifndef HITDETAILMODEL_H
#define HITDETAILMODEL_H

#include <QAbstractTableModel>
#include <QList>

#include "loracommonstruct.h"

// 主表行对应的逐次命中明细表模型：数据来自子表（scan_record / primary_monitor_record /
// guard_record），按 captured_at 升序逐次展开，每次命中一行；命中类型由 Tag 体现。
class HitDetailModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        CapturedAtColumn,   // 捕获时间
        DeviceColumn,       // 来源设备 / 芯片
        LevelColumn,        // 电平（RSSI，dBm）
        CrColumn,           // 编码率
        SizeColumn,         // 数据长度
        TagColumn,          // 命中帧 tag（IRQ 位图）
        ColumnCount
    };

    explicit HitDetailModel(QObject *parent = nullptr);

    void setRows(const QList<HitDetailRow> &rows);
    const HitDetailRow *rowAt(int row) const;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

private:
    QList<HitDetailRow> m_rows;
};

#endif // HITDETAILMODEL_H
