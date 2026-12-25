#ifndef TEMPLATEMONITORHISTORYWIDGET_H
#define TEMPLATEMONITORHISTORYWIDGET_H

#include "globalconfig.h"
#include <QList>
#include <QPointer>
#include <QWidget>

#include "dataservice.h"
#include "loracommonstruct.h"
#include "templatemonitorhistorymodel.h"
#include "templateservice.h"

class DataService;
class commonoperation;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateMonitorHistoryWidget;
}
QT_END_NAMESPACE

// "历史检测记录"页签：重点监测与控守模板共用同一套历史查询；
// 重点监测模板历史可纳入扫描会话（数据类型含扫描），控守模板只含重点监测与控守；
// 区别还在"添加到模板"写入 template_monitor 还是 template_guard。
enum class HistoryTarget {
    Monitor,    // 添加到重点监测条目（template_monitor）
    Guard,      // 添加到控守条目（template_guard，唯一固定参数）
};

class TemplateMonitorHistoryWidget : public QWidget
{
    Q_OBJECT
public:
    explicit TemplateMonitorHistoryWidget(DataService *service, qint64 templateId,
                                          QWidget *parent = nullptr,
                                          HistoryTarget target = HistoryTarget::Monitor);
    ~TemplateMonitorHistoryWidget() override;

    // 模板切换后重挂模板 id（删除模板时 id 会变成 -1）
    void setTemplateId(qint64 templateId);
    // 每次切到本页 / 打开弹窗都重查一遍库
    void reload();
    // 本页数据落库
    bool save();

signals:
    // "添加到模板"已写入 template_monitor：外层据此刷新"已添加"页并切页
    void itemAdded();

private:
    void initTable();
    // 顶部筛选条由 MonitorHistoryFilterBar 统一封装，本项目只需按目标决定是否含"扫描"
    void initFilterBar();
    void onFilterApplied();
    void onFilterReset();
    // 分页条：每页条数 / 上一页 / 下一页 / 跳页
    void initPageHelper();
    // 按当前页去库里查一页，灌进模型并同步分页条（分页由 SQL 的 LIMIT/OFFSET 完成）
    void loadPage();
    // 异步查询回调：token 与当前代际不符的过期结果直接丢弃（防快速翻页覆盖）
    void onHistoryPageReady(const HistoryPageResult &result, quint64 token);
    void setPage(int page);
    int pageCount() const;
    // 库行 → 表格行（同步字/网络取模板级信息，可选头按模板条目回填）
    monitorHistoryRow toViewRow(const MonitorHistoryRow &row) const;
    // 可选头按模板里配置的条目取：命中帧的 header 固件固定写显式，
    // 直接信库里的值会与"已添加"页配置的参数对不上
    bool headerFor(const MonitorHistoryRow &row) const;
    // 操作列点击：查看详情 / 添加到模板 / 删除
    void onOperationClicked(int row, const commonoperation &operation);
    // 弹窗展示该主表行的逐次命中明细（只读，不改数据；子表在弹窗里逐次展开）
    void showDetail(int row);
    // 把该行记录作为一条重点监测条目追加进当前模板
    void addToTemplate(int row);
    // 从历史列表里删掉该行（主表行 + 其全部明细）
    void deleteRow(int row);

private:
    Ui::TemplateMonitorHistoryWidget *ui = nullptr;
    templatemonitorhistorymodel *m_model = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
    HistoryTarget m_target = HistoryTarget::Monitor;
    // 分页状态：总条数由 COUNT 查得，行数据每次翻页现查（界面不缓存全量）
    int m_page = 1;
    int m_pageSize = GlobalConfig::kDefaultPageSize;
    int m_totalCount = 0;
    quint64 m_queryGen = 0;            // 代际令牌：每次发起查询自增，防过期结果覆盖
    quint64 m_detailGen = 0;           // 详情弹窗代际令牌：明细查询独立代际，防连点弹多窗
    // 模板级信息：同步字（网络列由它推导）与条目集（可选头按它回填）
    quint16 m_syncWord = GlobalConfig::kDefaultSyncWord;
    QList<TemplateMonitorItem> m_items;
    // 左侧任务搜索页勾选的任务 id（task_record.id，可多选）。
    // 空 = 用户还没选任务，本页不给数据：tableview 只展示所选任务的主表行
    QList<qint64> m_taskIds;
    // 顶部筛选条当前生效的条件（点"筛选"时按下拉框刷新，点"全部"清空）
    MonitorHistoryFilter m_filter;
};

#endif // TEMPLATEMONITORHISTORYWIDGET_H