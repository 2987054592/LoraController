#ifndef LORASCANMODEL_H
#define LORASCANMODEL_H

#include <QObject>
#include <QAbstractTableModel>
#include <optional>
#include "loracommonstruct.h"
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
    void removeScanAt(int row);
    int scanCount() const;
    std::optional<scanStruct> scanAt(int row) const;
private:
    QList<scanStruct> m_scanList;
};

#endif // LORASCANMODEL_H