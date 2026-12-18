#ifndef TEMPLATEMONITORHISTORYDETAILDIALOG_H
#define TEMPLATEMONITORHISTORYDETAILDIALOG_H

#include "basedialog.h"
#include "templatemonitorhistorymodel.h"

#include <QList>

namespace Ui {
class TemplateMonitorHistoryDetailContent;
}

// 历史检测记录详情弹窗：主表一行是"同频同 BW 的多个 SF"聚合出来的（SF 列显示 "6/7/8"），
// 这里按 sf_bit 位图逐位摊开，每个 SF 单独一行。
// 库里只有这组 SF 的合并值（SUM/MAX），所以拆开后各行的频率/带宽/电平/首末捕获/次数
// 共用同一份聚合值，只有 SF 列不同——纯展示，不重查库。
// 采集数据不属于单个 SF，表格下方单独展示。
class TemplateMonitorHistoryDetailDialog : public BaseDialog
{
    Q_OBJECT
public:
    explicit TemplateMonitorHistoryDetailDialog(const monitorHistoryRow &row,
                                                QWidget *parent = nullptr);
    ~TemplateMonitorHistoryDetailDialog() override;

private:
    void initTable();
    void initPayload();
    // 按位图拆行：每个置位的 SF 一行，其余字段原样复制；位图为空时原样返回一行
    static QList<monitorHistoryRow> splitBySf(const monitorHistoryRow &row);

    Ui::TemplateMonitorHistoryDetailContent *ui = nullptr;
    templatemonitorhistorymodel *m_model = nullptr;
    monitorHistoryRow m_row;
};

#endif // TEMPLATEMONITORHISTORYDETAILDIALOG_H