#include "utils.h"
#include "globalconfig.h"
#include "templatemonitorhistorywidget.h"
#include "ui_templatemonitorhistorywidget.h"

#include "commonoperation.h"
#include "ctable.h"
#include "dataservice.h"
#include "monitorhistoryfilterbar.h"
#include "pagehelper.h"
#include "templatemonitorhistorydetaildialog.h"
#include "templatemonitorhistorymodel.h"
#include "tasksearchpage.h"
#include "templateservice.h"

#include <QMessageBox>

#include <optional>

TemplateMonitorHistoryWidget::TemplateMonitorHistoryWidget(DataService *service, qint64 templateId,
                                                           QWidget *parent, HistoryTarget target)
    : QWidget(parent)
    , ui(new Ui::TemplateMonitorHistoryWidget)
    , m_service(service)
    , m_templateId(templateId)
    , m_target(target)
{
    ui->setupUi(this);
    initTable();
    initFilterBar();
    initPageHelper();
    // 左侧任务搜索页：重点监测模板历史可纳入扫描会话，控守模板只从"重点监测 + 控守"里找；
    // 勾选任务后拿到 id 集合，右侧 tableview 展示这些任务的主表命中行
    ui->taskSearchPage->setTemplateId(-1);
    if (m_target == HistoryTarget::Monitor) {
        ui->taskSearchPage->setAllowedTypes({ TemplateType::Scan,
                                              TemplateType::Primary,
                                              TemplateType::DMRx });
    } else {
        ui->taskSearchPage->setAllowedTypes({ TemplateType::Primary, TemplateType::DMRx });
    }
    ui->taskSearchPage->setService(m_service);
    connect(ui->taskSearchPage, &TaskSearchPage::tasksChecked,
            this, [this](const QList<qint64> &taskIds) {
        m_taskIds = taskIds;
        m_page = 1;                     // 过滤条件变了，回到第一页
        loadPage();
    });
    // 数据不在这里读：由外层弹窗在 showEvent 里调 reload()
}

TemplateMonitorHistoryWidget::~TemplateMonitorHistoryWidget()
{
    delete ui;
}

void TemplateMonitorHistoryWidget::setTemplateId(qint64 templateId)
{
    m_templateId = templateId;
    // 任务列表保持"不限模板"（统一历史视图）；换模板只清勾选集，
    // 原来勾选的任务数据不再属于新模板的"添加到模板"语境
    m_taskIds.clear();
    ui->taskSearchPage->setTemplateId(-1);
}

/* 历史记录表：一行 = 主表里的一条信号（单值 SF），末尾挂操作按钮；逐次明细在详情弹窗展开 */
void TemplateMonitorHistoryWidget::initTable()
{
    m_model = new templatemonitorhistorymodel(this);
    ui->tableView->bindModel(m_model);

    // 列宽/行高由 CTable 按内容自动算（显示、缩放、翻页都会重算），这里只声明时间列
    ui->tableView->setTimeColumns({ templatemonitorhistorymodel::FirstCaptureColumn,
                                    templatemonitorhistorymodel::LastCaptureColumn });

    // Tag 是命中帧的 IRQ 位图，只在详情弹窗里展示（主列表列已经很宽，不再多一列）
    ui->tableView->setColumnHidden(templatemonitorhistorymodel::TagColumn, true);

    ui->tableView->setOperations({
        { commonoperation::Detail, QStringLiteral("查看详情") },
        { commonoperation::AddToTemplate, QStringLiteral("添加到模板") },
        { commonoperation::Delete, QStringLiteral("删除") },
    }, templatemonitorhistorymodel::OperationColumn);

    connect(ui->tableView, &CTable::operationClicked,
            this, &TemplateMonitorHistoryWidget::onOperationClicked);
}

/* 顶部筛选条：复用 MonitorHistoryFilterBar（数据类型/频率/带宽/SF + 筛选/全部）。
 * 重点监测模板含扫描会话，控守模板只含重点监测与控守——差在 includeScan。 */
void TemplateMonitorHistoryWidget::initFilterBar()
{
    // 目标类型决定"数据类型"下拉是否含"扫描"项
    const bool includeScan = (m_target == HistoryTarget::Monitor);
    m_filter.includeScan = includeScan;
    m_filter.dataType = -1;
    ui->filterBar->setIncludeScan(includeScan);

    connect(ui->filterBar, &MonitorHistoryFilterBar::filterApplied,
            this, &TemplateMonitorHistoryWidget::onFilterApplied);
    connect(ui->filterBar, &MonitorHistoryFilterBar::filterReset,
            this, &TemplateMonitorHistoryWidget::onFilterReset);
}

void TemplateMonitorHistoryWidget::onFilterApplied()
{
    m_filter = ui->filterBar->filter();
    m_page = 1;                         // 筛选条件变了，回到第一页
    loadPage();
}

void TemplateMonitorHistoryWidget::onFilterReset()
{
    const bool includeScan = m_filter.includeScan;
    m_filter = MonitorHistoryFilter();
    m_filter.includeScan = includeScan;
    m_page = 1;
    loadPage();
}

/* 分页条：每页条数 / 上一页 / 下一页 / 跳页。翻页一律重查库（LIMIT/OFFSET），
 * 界面只持有当前页，不在内存里存一份全量结果。 */
void TemplateMonitorHistoryWidget::initPageHelper()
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

int TemplateMonitorHistoryWidget::pageCount() const
{
    // 空结果也留一页，避免跳页框出现 1..0 这种非法区间
    return Utils::pageCount(m_totalCount, m_pageSize);
}

void TemplateMonitorHistoryWidget::setPage(int page)
{
    const int target = qBound(1, page, pageCount());
    if (target == m_page) {
        return;
    }
    m_page = target;
    loadPage();
}

/* 库行 → 表格行。同步字/网络取模板级信息（命中帧不带），
 * 可选头按模板条目回填（固件命中帧的 header 固定写显式，直接信库会与配置对不上）。 */
monitorHistoryRow TemplateMonitorHistoryWidget::toViewRow(const MonitorHistoryRow &row) const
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
    view.sync_word          = m_syncWord;
    view.header             = headerFor(row);
    view.cr                 = row.cr;
    view.size               = row.size;
    view.crc                = row.crc;
    view.iq                 = row.iq;
    view.ldro               = row.ldro;
    return view;
}

/* 可选头：优先取"同频同带宽且 SF 相同"的那条模板条目，
 * 退一步取同频同带宽的第一条；模板里压根没有这条信号时才用库里的值。 */
bool TemplateMonitorHistoryWidget::headerFor(const MonitorHistoryRow &row) const
{
    bool hasSameFreqBw = false;
    bool headerOfSameFreqBw = false;
    for (const TemplateMonitorItem &item : m_items) {
        if (item.freqHz != row.freqHz || item.bw != row.bw) {
            continue;
        }
        if (item.sf == row.sf) {
            return item.header;             // SF 也对得上：就是这条条目
        }
        if (!hasSameFreqBw) {
            hasSameFreqBw = true;
            headerOfSameFreqBw = item.header;
        }
    }
    return hasSameFreqBw ? headerOfSameFreqBw : (row.header != 0);
}

/* 操作列按钮分派：查看详情走弹窗，其余两项沿用原有逻辑 */
void TemplateMonitorHistoryWidget::onOperationClicked(int row, const commonoperation &operation)
{
    switch (operation.action()) {
    case commonoperation::Detail:
        showDetail(row);
        break;
    case commonoperation::AddToTemplate:
        addToTemplate(row);
        break;
    case commonoperation::Delete:
        deleteRow(row);
        break;
    default:
        break;
    }
}

/* 详情：主表一行对应若干次上报，明细从子表异步查（loraData.db 数据域进专用池），
 * 就绪后回主线程弹窗；代际令牌保证连点时只弹最后那次。
 * 每次都区分 kind（RX 确认 / CAD 疑似），并展示该次自己的采集数据。 */
void TemplateMonitorHistoryWidget::showDetail(int row)
{
    const std::optional<monitorHistoryRow> record = m_model->rowAt(row);
    if (!record.has_value() || !m_service) {
        return;
    }

    const quint64 token = ++m_detailGen;
    QPointer<TemplateMonitorHistoryWidget> guard(this);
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

/* 把该行命中记录追加成一条重点监测条目（template_monitor）：
 * 频率/带宽/SF/可选头/解调参数照抄（主表 sf 已是单值）。
 * 写完发 itemAdded，由外层刷新"已添加"页并切过去。 */
void TemplateMonitorHistoryWidget::addToTemplate(int row)
{
    if (!m_service || m_templateId <= 0) {
        return;
    }
    const std::optional<monitorHistoryRow> record = m_model->rowAt(row);
    if (!record.has_value()) {
        return;
    }

    // 分流前提：RX 确认（kind=1）过才有实测解调参数；仅 CAD 检出（kind=2）参数
    // 未知，重点监测按"待遍历条目"添加（historyType=0 + crMask=0x0F），模板启动
    // 即建 MonitorScanTask 按 pollParam 组合表四维遍历确认——与升级链口径一致。
    const bool paramsKnown = record->rx_confirmed && record->cr >= 1 && record->cr <= 4;

    if (m_target == HistoryTarget::Guard) {
        // 控守条目：参数必须唯一且固定（单 CR / 单长度），CAD 检出参数未知不能定点守
        if (!paramsKnown) {
            QMessageBox::warning(this, QStringLiteral("无法添加"),
                                 QStringLiteral("该记录没有 RX 确认，解调参数未知，不能添加到控守。"));
            return;
        }
        // 控守条目：参数唯一且固定（单 CR / 单长度），不能写范围
        TemplateGuardItem item;
        item.templateId = m_templateId;
        item.isEnable = true;
        item.freqHz = record->freq_hz;
        item.bw = record->bw;
        item.sf = record->sf;
        item.crMask = Utils::crToBit(record->cr);   // 单 CR 定点点位（bit0=CR1 … bit3=CR4）
        item.size = record->size;
        item.ldro = record->ldro;
        item.crcEnable = record->crc != 0;
        item.iqReverse = record->iq != 0;
        item.header = record->header != 0;
        item.historyType = (record->dataType == 2) ? 2 : 1;
        item.historyId = record->id;

        QList<TemplateGuardItem> items = m_service->loadGuardItems(m_templateId, true);
        items.append(item);
        if (!m_service->saveGuardItems(m_templateId, items)) {
            QMessageBox::warning(this, QStringLiteral("添加失败"),
                                 QStringLiteral("条目写入失败，请检查数据库连接。"));
            return;
        }
        emit itemAdded();
        return;
    }

    // 重点监测条目：freq/bw/sf 为分组键（CAD 检出也带），其余参数按是否确认过分流。
    // RX 确认过 → 固定监测，只试命中的那一个 CR；仅 CAD 检出 → 参数未知，
    // 按"待遍历条目"添加（historyType=0 + crMask=0x0F），模板启动建 MonitorScanTask 确认。
    TemplateMonitorItem item;
    item.templateId = m_templateId;
    item.isEnable = true;
    item.freqHz = record->freq_hz;
    item.bw = record->bw;
    item.sf = record->sf;
    item.historyId = record->id;
    if (paramsKnown) {
        // 历史来源：0=扫描导入 1=重点导入 2=控守导入 3=扫描命中导入
        item.historyType = (record->dataType == 0) ? 3
                         : (record->dataType == 2 ? 2 : 1);
        item.crMask = Utils::crToBit(record->cr);
        // 命中帧没带长度时同样按未知落 0/0（不要拿 255 当哨兵，否则与真实 255 分不开）
        item.size = record->size;
        item.sizeMax = record->size;
        item.ldro = record->ldro;
        item.crcEnable = record->crc != 0;
        item.iqReverse = record->iq != 0;
        item.header = record->header != 0;
    } else {
        // CAD 检出（kind=2）：解调参数未知，不拿库里的兜底默认值冒充结论。
        // crMask 全 0x0F 待遍历，长度未知留 0/0（界面按来源标"-"），
        // 其余字段用安全默认值，开局由 MonitorScanTask 按 pollParam 组合表确认。
        item.historyType = 0;               // 扫描导入（参数未知，待遍历）
        item.crMask = GlobalConfig::kAllCrMask;
        item.size = 0;
        item.sizeMax = 0;
        item.ldro = 0;
        item.crcEnable = false;
        item.iqReverse = false;
        item.header = record->header != 0;
    }

    // 全量替换语义：先取回已有条目，追加后整体落库
    QList<TemplateMonitorItem> items = m_service->loadMonitorItems(m_templateId, true);
    items.append(item);
    if (!m_service->saveMonitorItems(m_templateId, items)) {
        QMessageBox::warning(this, QStringLiteral("添加失败"),
                             QStringLiteral("条目写入失败，请检查数据库连接。"));
        return;
    }

    emit itemAdded();
}

/* 删除该行：一行 = 主表一条信号，主表行 + 其全部明细一起删，删完重查当前页 */
void TemplateMonitorHistoryWidget::deleteRow(int row)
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
 * 只取一页，界面不缓存全量结果。
 * 任务列表不在这里刷：本弹窗是模态的，开着时不会有新会话落库；
 * 每次打开都会重建本控件，构造函数里 setService 已经查过一次任务列表。 */
void TemplateMonitorHistoryWidget::reload()
{
    m_page = 1;                         // 重新查库后回到第一页
    loadPage();
}

void TemplateMonitorHistoryWidget::loadPage()
{
    // 没勾选任务就不给数据：tableview 只展示左侧所选任务的主表行，
    // 不做"没选就查全部/整个模板"的兜底
    if (!m_service || m_templateId <= 0 || m_taskIds.isEmpty()) {
        ++m_queryGen;                   // 空态也推一代，让在途旧查询结果作废
        m_model->clearRows();
        m_totalCount = 0;
        ui->widget_2->setPageRange(1, 1);
        // 清空也会触发模型 reset，CTable 会自动按表头重算一次列宽，无需手工调用
        return;
    }

    // 同步字/网络是模板级信息，可选头要按模板条目回填：每页查库前先取一次模板信息
    m_syncWord = GlobalConfig::kDefaultSyncWord;                // 取不到就退回公网惯例值
    m_items.clear();
    TemplateInfo info;
    if (m_service->loadTemplate(m_templateId, info)) {
        m_syncWord = info.syncWord;
    }
    m_items = m_service->loadMonitorItems(m_templateId, true);

    // 按选中的任务集合查主表（三张主表 UNION ALL，一行 = 同频同带宽同 SF 的信号）。
    // 阶段二：COUNT + 当页数据放专用线程池，回调填充；代际令牌防快速翻页旧结果覆盖
    const quint64 token = ++m_queryGen;
    QPointer<TemplateMonitorHistoryWidget> guard(this);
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
void TemplateMonitorHistoryWidget::onHistoryPageReady(const HistoryPageResult &result, quint64 token)
{
    if (!m_service || token != m_queryGen) {
        return;
    }

    m_totalCount = result.count;
    m_page = qBound(1, m_page, pageCount());

    QList<monitorHistoryRow> rows;
    if (m_totalCount > 0) {
        rows.reserve(result.rows.size());
        for (const MonitorHistoryRow &row : result.rows) {
            rows.append(toViewRow(row));
        }
    }

    m_model->setRows(rows);
    // 跳页框的取值与总页数跟着走（越界已在这里夹紧）
    ui->widget_2->setPageRange(m_page, pageCount());
}

bool TemplateMonitorHistoryWidget::save()
{
    return true;
}