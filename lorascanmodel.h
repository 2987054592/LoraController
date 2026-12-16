#ifndef LORASCANMODEL_H
#define LORASCANMODEL_H

#include <QObject>
#include <QAbstractTableModel>
#include <optional>
#include <QtGlobal>

// 扫描结果行数据（UI/模型层），与协议载荷解耦。
struct scanStruct {
    quint32 freq_hz;            // 频率，单位 Hz
    quint8  sf;                 // SF
    qint16  level;              // 电平(dBuV)
    quint64 first_capture_time; // 首次捕获时间
    quint64 finally_capture_time;// 最后捕获时间
    quint32 capture_count;      // 捕获次数
    quint8  key_monitoring;     // 重点检测(0/1)
};

class lorascanmodel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        HzColumn,               // 频率
        SfColumn,               // SF
        LevelColumn,            // 电平
        FirstCaptureColumn,     // 首次捕获时间
        FinallyCaptureColumn,   // 最后捕获时间
        CaptureCountColumn,     // 捕获次数
        KeyMonitorColumn,       // 重点检测
        OperationColumn,        // 操作列（视图放按钮用）
        ColumnCount = OperationColumn + 1
    };
    explicit lorascanmodel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    void sort(int column, Qt::SortOrder order) override;

    void addScan(const scanStruct &info);
    // 上报驱动入口：同一（频率, SF）已有行就就地合并（刷新电平/最后捕获/次数），
    // 没有才新增一行。扫描是持续上报的，直接 append 会让同一频点刷出大量重复行。
    void applyScan(const scanStruct &info);
    // 清空整表：每次启动新扫描前调用，保证"首次捕获"是新会话的时间
    void clearScans();
    void removeScanAt(int row);
    int scanCount() const;
    std::optional<scanStruct> scanAt(int row) const;
private:
    QList<scanStruct> m_scanList;
};

#endif // LORASCANMODEL_H