#ifndef LORASCANMODEL_H
#define LORASCANMODEL_H

#include "globalconfig.h"
#include <QObject>
#include <QAbstractTableModel>
#include <QList>
#include <optional>
#include <QtGlobal>

#include "loracommonstruct.h"

// 扫描结果主表行（UI/模型层），与协议载荷解耦。
// 一行 = 同任务内同频点同带宽同 SF 的一条信号（主表口径）：
// 快照字段只在 RX 确认（kind=1）时刷新，kind=2 只刷新最后捕获时间并追加明细。
struct scanStruct {
    quint32 freq_hz = 0;            // 频率，单位 Hz
    quint8  bw = 0;                 // 带宽编码：4=125K 5=250K 6=500K
    quint8  sf = 0;                 // SF
    qint16  level = 0;              // 电平(dBm)
    quint64 first_capture_time = 0; // 首次捕获时间
    quint64 finally_capture_time = 0;// 最后捕获时间
    qint8   snr = 0;
    quint8  cr = 0;
    quint8  ldro = 0;
    quint8  crc = 0;
    quint8  header = 0;
    quint8  iq = 0;
    quint16 size = 0;
    quint16 tag = 0;
    quint32 frame_cnt = 0;
    QList<HitDetailRow> details;    // 逐次命中明细（子表；详情弹窗逐次展开）
};

class lorascanmodel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        HzColumn,               // 频率
        BwColumn,               // 带宽
        SfColumn,               // SF
        LevelColumn,            // 电平
        FirstCaptureColumn,     // 首次捕获时间
        FinallyCaptureColumn,   // 最后捕获时间
        DetectCountColumn,      // 检测次数（主表 frame_cnt 快照）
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
    // 上报驱动入口：同一（频率, 带宽, SF）已有行就地合并（任何 kind 刷新末次时间，
    // 仅 kind=1 刷新快照字段），并追加一条明细；没有才新增一行。
    void applyScan(const scanStruct &info, const HitDetailRow &detail);
    // 清空整表：每次启动新扫描前调用
    void clearScans();
    void removeScanAt(int row);
    int scanCount() const;
    // row 为当前页内的视图行号
    std::optional<scanStruct> scanAt(int row) const;

    // 分页：模型持有全量行，视图只展示当前页
    void setPage(int page);
    void setPageSize(int size);
    int page() const;
    int pageSize() const;
    int pageCount() const;
private:
    int pageOffset() const;
    QList<scanStruct> m_scanList;
    int m_page = 1;
    int m_pageSize = GlobalConfig::kDefaultPageSize;
};

#endif // LORASCANMODEL_H
