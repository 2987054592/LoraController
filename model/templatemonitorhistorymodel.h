#ifndef TEMPLATEMONITORHISTORYMODEL_H
#define TEMPLATEMONITORHISTORYMODEL_H

#include "globalconfig.h"
#include <QAbstractTableModel>
#include <QByteArray>
#include <QList>
#include <QString>
#include <QtGlobal>

#include <optional>

// 重点监测页"历史检测记录"的表格模型：一行 = 主表里的一条信号（同任务同频点同带宽同 SF）。
// 数据由上层（TemplateMonitorHistoryWidget）按选中任务分页查询后灌进来（只放当前页）；
// 主表行展示快照，逐次命中明细在详情弹窗里展开（见 templatemonitorhistorydetaildialog）。
// 与 lorascanmodel / templatechannelmodel 一样只做呈现：不查库、不持有业务状态。
struct monitorHistoryRow {
    qint64     id = -1;                 // 主表行 id（所属主表由 dataType 决定）
    int        dataType = 1;            // 数据来源：0=扫描 1=重点监测 2=控守（统一历史视图）
    qint64     task_id = -1;            // 所属任务/会话（task_record.id）
    quint32    freq_hz = 0;             // 频率（Hz）
    quint8     bw = 0;                  // 带宽编码：4=125K 5=250K 6=500K
    quint8     sf = 0;                  // 单值 SF（不再用位图）
    qint16     rssi = 0;                // 电平（dBm，取下位机上报的 RSSI）
    qint8      snr = 0;                 // 信噪比
    quint16    tag = 0;                 // 命中帧 tag（IRQ 位图，详情里按 16 进制展示）
    quint64    first_capture_time = 0;  // 首次捕获（ms 时间戳，0=无记录）
    quint64    last_capture_time = 0;   // 最后捕获（ms 时间戳，0=无记录）
    quint32    capture_count = 0;       // 捕获次数（明细总行数，CAD 疑似 + RX 确认）
    quint32    detect_count = 0;        // 检测次数（明细中 kind=1 的行数，即 RX 确认/命中次数）
    bool       rx_confirmed = false;    // 是否见过 RX 确认（明细中存在 kind=1）
    quint16    sync_word = GlobalConfig::kDefaultSyncWord;      // 同步头（模板级网络同步字，命中帧不带；扫描未确认行显示 "-"）
    QString    network;                 // 网络；留空时按同步字惯例推导（见 networkText）
    bool       header = false;          // 可选头：false=显式头 true=隐式头（扫描未确认行显示 "-"）
    // 解调参数/数据长度不参与展示，只给"添加到模板"复制条目用（条目要完整 RX 参数）
    quint8     cr = 1;                  // 单值 1..4
    quint16    size = 0;                // 数据长度（发送方包长；0=未知）
    quint8     crc = 0;                 // 0=关 1=开
    quint8     iq = 0;                  // 0=不反转 1=反转
    quint8     ldro = 0;                // 低速率优化
};

class templatemonitorhistorymodel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        DataTypeColumn,         // 数据类型（扫描/重点监测/控守——统一历史视图的来源标识）
        FreqColumn,             // 频率
        BwColumn,               // 带宽
        SfColumn,               // SF
        LevelColumn,            // 电平
        FirstCaptureColumn,     // 首次捕获
        LastCaptureColumn,      // 最后捕获
        CaptureCountColumn,     // 捕获次数（明细总行数）
        DetectCountColumn,      // 检测次数（明细 kind=1 行数，RX 命中次数）
        SyncWordColumn,         // 同步头
        NetworkColumn,          // 网络
        HeaderColumn,           // 可选头
        TagColumn,              // 命中帧 tag（IRQ 位图；主列表隐藏，详情里展示）
        OperationColumn,        // 操作列（视图放按钮用，模型只提供表头）
        ColumnCount = OperationColumn + 1
    };

    explicit templatemonitorhistorymodel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    void sort(int column, Qt::SortOrder order) override;

    // 整页替换（翻页/刷新都走这里；模型只持有当前页）
    void setRows(const QList<monitorHistoryRow> &rows);
    // 清空整表（切模板、查询无结果）
    void clearRows();
    // 删掉一行（操作列的"删除"只改视图内存；真正的删库由上层按行 id 调 DataService）
    void removeRow(int row);
    int historyCount() const;
    QList<monitorHistoryRow> rows() const;
    // 按行取原始记录：采集数据不占主表的列，详情弹窗与后续用途都用它取
    std::optional<monitorHistoryRow> rowAt(int row) const;
    // 采集数据的展示文本（HEX，字节间留空格）：详情弹窗按它显示
    static QString payloadText(const QByteArray &payload);

private:
    QList<monitorHistoryRow> m_rows;
};

#endif // TEMPLATEMONITORHISTORYMODEL_H