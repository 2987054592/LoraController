#include "utils.h"
#include "globalconfig.h"
#include "historypage.h"
#include "ui_historypage.h"

#include "commonoperation.h"
#include "ctable.h"
#include "dataservice.h"
#include "monitorhistoryfilterbar.h"
#include "pagehelper.h"
#include "templatemonitorhistorydetaildialog.h"
#include "templatemonitorhistorymodel.h"
#include "tasksearchpage.h"

#include <optional>

HistoryPage::HistoryPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::HistoryPage)
{
    ui->setupUi(this);

    // 右侧内容区：顶部搜索栏占 2 份，下方（表格 + 分页条）占 8 份
    ui->splitter_2->setStretchFactor(0, 2);
    ui->splitter_2->setStretchFactor(1, 8);
    ui->splitter_2->setCollapsible(0, false);
    ui->splitter_2->setCollapsible(1, false);

    // 表格与分页条：表格占 8 份，分页条占 1 份
    ui->splitter->setStretchFactor(0, 8);
    ui->splitter->setStretchFactor(1, 1);
    ui->splitter->setCollapsible(0, false);
    ui->splitter->setCollapsible(1, false);

    initTable();
    initFilterBar();
    initPageHelper();
}

HistoryPage::~HistoryPage()
{
    delete ui;
}

/* 服务注入：左侧任务搜索页与后面的查询都依赖它；注入后即按默认条件加载一次 */
void HistoryPage::setDataService(DataService *service)
{
    if (m_service) {
        return;
    }
    m_service = service;
    // 全局历史视图：不限模板，三种来源（扫描/重点监测/控守）的任务都能勾选
    ui->widget->setCheckBoxScale(1.5);   // 任务复选框放大倍率；须先于 setService
    ui->widget->setTemplateId(-1);
    ui->widget->setAllowedTypes({ TemplateType::Scan,
                                  TemplateType::Primary,
                                  TemplateType::DMRx });
    ui->widget->setService(m_service);
    // 勾选任务变化 → 以这些任务的主表行重查第一页；不勾选则表格留空
    connect(ui->widget, &TaskSearchPage::tasksChecked,
            this, [this](const QList<qint64> &taskIds) {
        m_taskIds = taskIds;
        m_page = 1;                     // 过滤条件变了，回到第一页
        loadPage();
    });
}

/* 每次切到本页都重查一遍库（任务列表里可能有新会话落库） */
void HistoryPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_service) {
        loadPage();
    }
}

/* 历史记录表：一行 = 主表里的一条信号（单值 SF），末尾挂操作按钮；逐次明细在详情弹窗展开 */
void HistoryPage::initTable()
{
    m_model = new templatemonitorhistorymodel(this);
    ui->tableView->bindModel(m_model);

    // 列宽/行高由 CTable 按内容自动算（显示、缩放、翻页都会重算），这里只声明时间列
    ui->tableView->setTimeColumns({ templatemonitorhistorymodel::FirstCaptureColumn,
                                    templatemonitorhistorymodel::LastCaptureColumn });

    // Tag 是命中帧的 IRQ 位图，只在详情弹窗里展示（主列表列已经很宽，不再多一列）
    ui->tableView->setColumnHidden(templatemonitorhistorymodel::TagColumn, true);

    // 全局历史页没有"当前模板"语境，"添加到模板"无从谈起，只留查看/删除
    ui->tableView->setOperations({
        { commonoperation::Detail, QStringLiteral("查看详情") },
        { commonoperation::Delete, QStringLiteral("删除") },
    }, templatemonitorhistorymodel::OperationColumn);

    connect(ui->tableView, &CTable::operationClicked,
            this, &HistoryPage::onOperationClicked);
}

/* 顶部筛选条：复用 MonitorHistoryFilterBar（数据类型/频率/带宽/SF + 筛选/全部）。
 * 全局历史视图三种来源都纳进来，因此 includeScan=true（数据类型含"扫描"）。 */
void HistoryPage::initFilterBar()
{
    // 全局历史视图：维度下拉与模板录入编码一致，由控件统一负责（选项见 loracommonstruct.h）
    m_filter.includeScan = true;
    m_filter.dataType = -1;
    ui->filterBar->setIncludeScan(true);

    connect(ui->filterBar, &MonitorHistoryFilterBar::filterApplied,
            this, &HistoryPage::onFilterApplied);
    connect(ui->filterBar, &MonitorHistoryFilterBar::filterReset,
            this, &HistoryPage::onFilterReset);
}

void HistoryPage::onFilterApplied()
{
    m_filter = ui->filterBar->filter();
    m_page = 1;                         // 筛选条件变了，回到第一页
    loadPage();
}

void HistoryPage::onFilterReset()
{
    m_filter = MonitorHistoryFilter();
    m_filter.includeScan = ui->filterBar->includeScan();
    m_filter.dataType = -1;
    m_page = 1;
    loadPage();
}

/* 分页条：每页条数 / 上一页 / 下一页 / 跳页。翻页一律重查库（LIMIT/OFFSET），
 * 界面只持有当前页，不在内存里存一份全量结果。 */
void HistoryPage::initPageHelper()
{
    ui->widget_2->setComboxItem(QStringLiteral("10/页"), 10);
    ui->widget_2->setComboxItem(QStringLiteral("20/页"), 20);
    ui->widget_2->setComboxItem(QStringLiteral("50/页"), 50);
    ui->widget_2->setComboxItem(QStringLiteral("100/页"), 100);

    connect(ui->widget_2, &pagehelper::pageSizeChanged, this, [this](int size) {
        if (size <= 0) {
            return;
        }
        m_pageSize = size;
        m_page = 1;                     // 每页条数变了，回到第一页最直观
        loadPage();
    });
    connect(ui->widget_2, &pagehelper::preVPageRequested,
            this, [this]() { setPage(m_page - 1); });
    connect(ui->widget_2, &pagehelper::nextPageRequested,
            this, [this]() { setPage(m_page + 1); });
    connect(ui->widget_2, &pagehelper::pageJumpRequested,
            this, [this](int page) { setPage(page); });
}

int HistoryPage::pageCount() const
{
    // 空结果也留一页，避免跳页框出现 1..0 这种非法区间
    return Utils::pageCount(m_totalCount, m_pageSize);
}

void HistoryPage::setPage(int page)
{
    const int target = qBound(1, page, pageCount());
    if (target == m_page) {
        return;
    }
    m_page = target;
    loadPage();
}

/* 库行 → 表格行。全局历史页没有模板语境：同步字退回公网惯例值 0x3444
 *（网络列由它推导），可选头直接信库里命中的值。 */
monitorHistoryRow HistoryPage::toViewRow(const MonitorHistoryRow &row) const
{
    monitorHistoryRow view;
    view.id                 = row.id;
    view.dataType           = row.dataType;
    view.task_id            = row.taskId;
    view.freq_hz            = row.freqHz;
    view.bw                 = row.bw;
    view.sf                 = row.sf;
    view.rssi               = row.rssi;
    view.snr                = row.snr;
    view.tag                = row.tag;
    view.first_capture_time = quint64(row.firstCaptureMs);
    view.last_capture_time  = quint64(row.lastCaptureMs);
    view.capture_count      = row.captureCount;
    view.detect_count       = row.confirmedCount;
    view.rx_confirmed       = row.rxConfirmed;
    view.sync_word          = GlobalConfig::kDefaultSyncWord;
    view.header             = row.header != 0;
    view.cr                 = row.cr;
    view.size               = row.size;
    view.crc                = row.crc;
    view.iq                 = row.iq;
    view.ldro               = row.ldro;
    return view;
}

/* 操作列按钮分派：全局历史页没有模板语境，只保留查看详情与删除 */
void HistoryPage::onOperationClicked(int row, const commonoperation &operation)
{
    switch (operation.action()) {
    case commonoperation::Detail:
        showDetail(row);
        break;
    case commonoperation::Delete:
        deleteRow(row);
        break;
    default:
        break;
    }
}

/* 详情：主表一行对应若干次上报，明细从子表异步查（loraData.db 数据域进专用池），
 * 就绪后回主线程弹窗；代际令牌保证连点时只弹最后那次。 */
void HistoryPage::showDetail(int row)
{
    const std::optional<monitorHistoryRow> record = m_model->rowAt(row);
    if (!record.has_value() || !m_service) {
        return;
    }

    const quint64 token = ++m_detailGen;
    QPointer<HistoryPage> guard(this);
    const monitorHistoryRow snapshot = *record;   // 回调可能在本页重建后触发，先拷贝行
    m_service->queryHistoryDetailsAsync(
        record->id, record->dataType,
        [guard, snapshot](const QList<HitDetailRow> &details, quint64 doneToken) {
            if (!guard || doneToken != guard->m_detailGen) {
                return;
            }
            TemplateMonitorHistoryDetailDialog dialog(snapshot, details, guard);
            dialog.exec();
        },
        token);
}

/* 删除该行：一行 = 主表一条信号，主表行 + 其全部明细一起删，删完重查当前页 */
void HistoryPage::deleteRow(int row)
{
    const std::optional<monitorHistoryRow> record = m_model->rowAt(row);
    if (!record.has_value() || !m_service) {
        return;
    }

    if (!m_service->removeMonitorHistoryGroup(record->id, record->dataType)) {
        return;
    }
    // 删掉的可能正好是当前页最后一行，总条数变了页数会跟着缩一页，重查一次即可
    loadPage();
}

/* 重新查库：先 COUNT 算总页数，再按当前页取一页数据灌进模型。
 * 只取一页，界面不缓存全量结果。阶段二起数据准备放专用线程池（queryHistoryPageAsync），
 * 回调回主线程填充模型，快速翻页/切筛选由代际令牌丢弃过期结果。 */
void HistoryPage::loadPage()
{
    // 没勾选任务就不给数据：tableview 只展示左侧所选任务的主表行，
    // 不做"没选就查全部"的兜底
    if (!m_service || m_taskIds.isEmpty()) {
        ++m_queryGen;                   // 空态也推一代，让在途旧查询结果作废
        m_model->clearRows();
        m_totalCount = 0;
        ui->widget_2->setPageRange(1, 1);
        // 清空也会触发模型 reset，CTable 会自动按表头重算一次列宽，无需手工调用
        return;
    }

    const quint64 token = ++m_queryGen;              // 本轮查询的代际
    QPointer<HistoryPage> guard(this);               // 页面销毁后回调直接返回
    m_service->queryHistoryPageAsync(
        m_taskIds, m_filter, (m_page - 1) * m_pageSize, m_pageSize,
        [guard](const HistoryPageResult &result, quint64 doneToken) {
            if (!guard) {
                return;
            }
            guard->onHistoryPageReady(result, doneToken);
        },
        token);
}

/* 异步查询回调：只接受当前代际的结果，过期直接丢弃（防快速翻页旧页覆盖新页） */
void HistoryPage::onHistoryPageReady(const HistoryPageResult &result, quint64 token)
{
    if (!m_service || token != m_queryGen) {
        return;
    }

    m_totalCount = result.count;
    m_page = qBound(1, m_page, pageCount());

    QList<monitorHistoryRow> rows;
    rows.reserve(result.rows.size());
    for (const MonitorHistoryRow &row : result.rows) {
        rows.append(toViewRow(row));
    }

    m_model->setRows(rows);
    // 跳页框的取值与总页数跟着走（越界已在这里夹紧）
    ui->widget_2->setPageRange(m_page, pageCount());
}