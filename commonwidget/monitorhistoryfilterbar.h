#ifndef MONITORHISTORYFILTERBAR_H
#define MONITORHISTORYFILTERBAR_H

#include <QWidget>

#include "loracommonstruct.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class MonitorHistoryFilterBar;
}
QT_END_NAMESPACE

// 历史/统计页通用的顶部筛选条：数据类型/频率/带宽/SF 四个下拉框 + "筛选/全部"按钮。
// 选项编码与模板录入保持一致（数据类型 -1=全部 0=扫描 1=重点监测 2=控守；
// 频率 0=全部 1=433MHz 2=868MHz；带宽 0=全部 4=125K 5=250K 6=500K；SF 0=全部 6..12）。
// 每项第一个"全部"表示不限；数据类型的"扫描"仅在 includeScan 时出现。
class MonitorHistoryFilterBar : public QWidget
{
    Q_OBJECT
public:
    explicit MonitorHistoryFilterBar(QWidget *parent = nullptr);
    ~MonitorHistoryFilterBar() override;

    // 是否把"扫描"列为可选数据类型（重点监测模板含扫描，控守模板只含重点监测与控守）
    void setIncludeScan(bool include);
    bool includeScan() const;

    // 当前下拉框组合出的筛选条件
    MonitorHistoryFilter filter() const;

    // 所有下拉框回到"全部"
    void reset();

signals:
    // 点"筛选"：下拉框保持当前选中，取 filter() 即可
    void filterApplied();
    // 点"全部"：下拉框已归零，取 filter() 即可
    void filterReset();

private:
    Ui::MonitorHistoryFilterBar *ui;
    bool m_includeScan = false;
};

#endif // MONITORHISTORYFILTERBAR_H