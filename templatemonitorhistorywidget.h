#ifndef TEMPLATEMONITORHISTORYWIDGET_H
#define TEMPLATEMONITORHISTORYWIDGET_H

#include <QList>
#include <QWidget>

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

// 重点监测页的"历史检测记录"页签（占位骨架，界面布局在 .ui 里自行设计）。
// 与 TemplateMonitorWidget 同一套入口：setTemplateId / reload / save。
class TemplateMonitorHistoryWidget : public QWidget
{
    Q_OBJECT
public:
    explicit TemplateMonitorHistoryWidget(DataService *service, qint64 templateId,
                                          QWidget *parent = nullptr);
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
    // 分页条：每页条数 / 上一页 / 下一页 / 跳页
    void initPageHelper();
    // 按当前页去库里查一页，灌进模型并同步分页条（分页由 SQL 的 LIMIT/OFFSET 完成）
    void loadPage();
    void setPage(int page);
    int pageCount() const;
    // 库行 → 表格行（同步字/网络取模板级信息，可选头按模板条目回填）
    monitorHistoryRow toViewRow(const MonitorHistoryRow &row) const;
    // 可选头按模板里配置的条目取：命中帧的 header 固件固定写显式，
    // 直接信库里的值会与"已添加"页配置的参数对不上
    bool headerFor(const MonitorHistoryRow &row) const;
    // 操作列点击：查看详情 / 添加到模板 / 删除
    void onOperationClicked(int row, const commonoperation &operation);
    // 把该行聚合记录按 SF 拆成"每个 SF 一行"弹窗展示（只读，不改数据）
    void showDetail(int row);
    // 把该行记录作为一条重点监测条目追加进当前模板
    void addToTemplate(int row);
    // 从历史列表里删掉该行（去重后一行对应"同频同 BW 同 SF"的一组库行）
    void deleteRow(int row);

private:
    Ui::TemplateMonitorHistoryWidget *ui = nullptr;
    templatemonitorhistorymodel *m_model = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
    // 分页状态：总条数由 COUNT 查得，行数据每次翻页现查（界面不缓存全量）
    int m_page = 1;
    int m_pageSize = 10;
    int m_totalCount = 0;
    // 模板级信息：同步字（网络列由它推导）与条目集（可选头按它回填）
    quint16 m_syncWord = 0x3444;
    QList<TemplateMonitorItem> m_items;
    // 左侧任务搜索页勾选的任务 id（task_record.id）。
    // 空 = 用户还没选任务，本页不给数据：命中一律以"已选任务"为范围
    QList<qint64> m_taskIds;
};

#endif // TEMPLATEMONITORHISTORYWIDGET_H