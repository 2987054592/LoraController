#ifndef HISTORYPAGE_H
#define HISTORYPAGE_H

#include "globalconfig.h"
#include <QList>
#include <QPointer>
#include <QWidget>

#include "dataservice.h"
#include "loracommonstruct.h"
#include "templatemonitorhistorymodel.h"

class DataService;
class commonoperation;

QT_BEGIN_NAMESPACE
namespace Ui {
class HistoryPage;
}
QT_END_NAMESPACE

class HistoryPage : public QWidget
{
    Q_OBJECT
public:
    explicit HistoryPage(QWidget *parent = nullptr);
    ~HistoryPage() override;

    void setDataService(DataService *service);

protected:
    // 每次切到本页都重查一遍库（任务列表里可能有新会话落库）
    void showEvent(QShowEvent *event) override;

private:
    void initTable();
    void initFilterBar();
    void initPageHelper();
    void loadPage();
    // 异步查询回调：token 与当前代际不符的过期结果直接丢弃（防快速翻页覆盖）
    void onHistoryPageReady(const HistoryPageResult &result, quint64 token);
    void setPage(int page);
    int pageCount() const;
    monitorHistoryRow toViewRow(const MonitorHistoryRow &row) const;
    void onOperationClicked(int row, const commonoperation &operation);
    void showDetail(int row);
    void deleteRow(int row);
    // 筛选条件由顶部 MonitorHistoryFilterBar 统一提供，收到信号后同步并重查
    void onFilterApplied();
    void onFilterReset();

private:
    Ui::HistoryPage *ui;
    templatemonitorhistorymodel *m_model = nullptr;
    DataService *m_service = nullptr;
    QList<qint64> m_taskIds;
    MonitorHistoryFilter m_filter;
    int m_page = 1;
    int m_pageSize = GlobalConfig::kDefaultPageSize;
    int m_totalCount = 0;
    quint64 m_queryGen = 0;            // 代际令牌：每次发起查询自增，防过期结果覆盖
    quint64 m_detailGen = 0;           // 详情弹窗代际令牌：明细查询独立代际，防连点弹多窗
};

#endif // HISTORYPAGE_H