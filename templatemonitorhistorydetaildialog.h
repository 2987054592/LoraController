#ifndef TEMPLATEMONITORHISTORYDETAILDIALOG_H
#define TEMPLATEMONITORHISTORYDETAILDIALOG_H

#include "basedialog.h"
#include "hitdetailmodel.h"
#include "templatemonitorhistorymodel.h"

#include <QList>

namespace Ui {
class TemplateMonitorHistoryDetailContent;
}

// 检测记录详情弹窗：展示主表一条信号的摘录 + 该信号对应的逐次命中明细（子表）。
// 明细逐行展开每次上报（Tag/捕获时间/来源/电平/参数），
// 选中哪次上报，下方采集数据区就显示那次自己的 payload（无帧时为空）。
class TemplateMonitorHistoryDetailDialog : public BaseDialog
{
    Q_OBJECT
public:
    TemplateMonitorHistoryDetailDialog(const monitorHistoryRow &row,
                                       const QList<HitDetailRow> &details,
                                       QWidget *parent = nullptr);
    ~TemplateMonitorHistoryDetailDialog() override;

    // 实时页弹窗打开期间继续收到该信号的命中时，追加一行并刷新摘要
    bool matchesKey(quint32 freqHz, quint8 bw, quint8 sf) const;
    void appendDetail(const HitDetailRow &detail);

private:
    void initTable();
    void initSummary();
    void initPayload();
    void showPayload(int row);

    Ui::TemplateMonitorHistoryDetailContent *ui = nullptr;
    HitDetailModel *m_model = nullptr;
    monitorHistoryRow m_row;
    QList<HitDetailRow> m_details;
};

#endif // TEMPLATEMONITORHISTORYDETAILDIALOG_H
