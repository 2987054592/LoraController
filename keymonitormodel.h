#ifndef KEYMONITORMODEL_H
#define KEYMONITORMODEL_H

#include <QAbstractTableModel>
#include <QList>
#include <QString>
#include <QtGlobal>
#include <optional>

// 重点检测页的表格行（UI/模型层）：一条"被检测到的信号"。
// 与协议结构解耦：同（频率, 带宽, SF）的多次上报在模型里合并成一行，
// 合并时刷新电平/最后捕获、累加检测次数，首次捕获保留最早的那次。
struct keyMonitorRow {
    quint32 freq_hz = 0;              // 频率（Hz）
    quint8  bw = 0;                   // 带宽编码：4=125K 5=250K 6=500K
    quint8  sf = 0;                   // SF（单值）
    qint16  level = 0;                // 电平（dBm，取固件上报的 RSSI）
    quint64 first_capture_time = 0;   // 首次捕获（ms 时间戳）
    quint64 finally_capture_time = 0; // 最后捕获（ms 时间戳）
    quint32 detect_count = 0;         // 检测次数（同一信号累计被检测到的帧数）
    quint16 sync_word = 0x3444;       // 同步头（模板级信息，命中帧不带）
    bool    header = false;           // 可选头：false=显式 true=隐式
    // 控守采集要用的解调参数：命中帧已确认的值，原样带着走
    quint8  cr = 1;                   // 编码率（0=4/5 1=4/6 2=4/7 3=4/8）
    quint8  ldro = 0;
    quint8  crc = 1;
    quint8  iq = 0;
    quint8  data_len = 0;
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

    // 收到一条命中：同（频率, 带宽, SF）就合并进已有行，否则追加一行
    void applyHit(const keyMonitorRow &hit);
    void clearRows();
    void removeRowAt(int row);
    std::optional<keyMonitorRow> rowAt(int row) const;

    static QString networkText(const keyMonitorRow &row);

private:
    QList<keyMonitorRow> m_rows;
};

#endif // KEYMONITORMODEL_H