#ifndef KEYMONITORMODEL_H
#define KEYMONITORMODEL_H

#include <QAbstractTableModel>
#include <QList>
#include <QString>
#include <QtGlobal>
#include <optional>

#include "loracommonstruct.h"

// 重点检测页的主表行（UI/模型层）：一条"被检测到的信号"。
// 与协议结构解耦：同（频率, 带宽, SF）的多次上报合并成一行（主表口径），
// 快照字段只在 RX 确认（kind=1）时刷新，每次上报都追加一条明细（子表）。
struct keyMonitorRow {
    quint32 freq_hz = 0;              // 频率（Hz）
    quint8  bw = 0;                   // 带宽编码：4=125K 5=250K 6=500K
    quint8  sf = 0;                   // SF（单值）
    qint16  level = 0;                // 电平（dBm，取固件上报的 RSSI）
    quint64 first_capture_time = 0;   // 首次捕获（ms 时间戳）
    quint64 finally_capture_time = 0; // 最后捕获（ms 时间戳）
    quint32 frame_cnt = 0;            // 检测次数（命中的 frame_cnt 快照，仅 RX 确认刷新）
    quint16 sync_word = 0x3444;       // 同步头（模板级信息，命中帧不带）
    bool    header = false;           // 可选头：false=显式 true=隐式
    // 解调参数：命中帧已确认的值
    quint8  cr = 1;                   // 编码率（0=4/5 1=4/6 2=4/7 3=4/8）
    quint8  ldro = 0;
    quint8  crc = 1;
    quint8  iq = 0;
    quint8  data_len = 0;
    QList<HitDetailRow> details;      // 逐次命中明细（子表；详情弹窗逐次展开）
};

// 重点检测页模型：只做视图呈现与本地状态维护，不查库。
class keymonitormodel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        FreqColumn = 0,
        BwColumn,
        SfColumn,
        LevelColumn,
        FirstCaptureColumn,
        LastCaptureColumn,
        DetectCountColumn,
        SyncWordColumn,
        NetworkColumn,
        HeaderColumn,
        OperationColumn,
        ColumnCount
    };

    explicit keymonitormodel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;

    // 收到一条命中：同（频率, 带宽, SF）就合并进已有行并追加明细，否则新增一行
    void applyHit(const keyMonitorRow &hit, const HitDetailRow &detail);
    void clearRows();
    void removeRowAt(int row);
    std::optional<keyMonitorRow> rowAt(int row) const;

    static QString networkText(const keyMonitorRow &row);

private:
    QList<keyMonitorRow> m_rows;
};

#endif // KEYMONITORMODEL_H
