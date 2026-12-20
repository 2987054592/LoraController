#include "templatemonitorhistorywidget.h"
#include "ui_templatemonitorhistorywidget.h"

#include "commonoperation.h"
#include "ctable.h"
#include "dataservice.h"
#include "pagehelper.h"
#include "templatemonitorhistorydetaildialog.h"
#include "templatemonitorhistorymodel.h"
#include "tasksearchpage.h"
#include "templateservice.h"

#include <QMessageBox>

#include <optional>

TemplateMonitorHistoryWidget::TemplateMonitorHistoryWidget(DataService *service, qint64 templateId,
                                                           QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TemplateMonitorHistoryWidget)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(this);
    initTable();
    initPageHelper();
    // 左侧任务搜索页：不限模板（-1）——统一历史视图要能勾选扫描/重点监测/控守会话，
    // 按模板过滤会让这些会话根本进不了列表（2026-12-18 用户反馈修正）。
    // 用户勾选任务后拿到 id 集合，再按这些 id 过滤右侧历史表
    ui->taskSearchPage->setTemplateId(-1);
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

/* 历史记录表：11 列数据（SF 列按位图聚合成 "6/7/8" 这样的一行），末尾再挂一列操作按钮 */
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
    return qMax(1, (m_totalCount + m_pageSize - 1) / m_pageSize);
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
    view.freq_hz            = row.freqHz;
    view.bw                 = row.bw;
    view.sf_bit             = row.sfBit;
    view.level              = row.level;
    view.tag                = row.tag;
    view.first_capture_time = quint64(row.firstCaptureMs);
    view.last_capture_time  = quint64(row.lastCaptureMs);
    view.hit_count          = row.hitCount;
    view.detect_count       = row.frameCnt;
    view.confirmed          = row.confirmed;
    view.sync_word          = m_syncWord;
    view.header             = headerFor(row);
    view.cr                 = row.cr;
    view.size               = row.size;
    view.crc                = row.crc;
    view.iq                 = row.iq;
    view.payload            = row.payload;      // 采集数据：右侧面板直接展示原始载荷
    return view;
}

/* 可选头：优先取"同频同带宽且 SF 命中"的那条模板条目，
 * 退一步取同频同带宽的第一条；模板里压根没有这条信号时才用库里的值。 */
bool TemplateMonitorHistoryWidget::headerFor(const MonitorHistoryRow &row) const
{
    bool hasSameFreqBw = false;
    bool headerOfSameFreqBw = false;
    for (const TemplateMonitorItem &item : m_items) {
        if (item.freqHz != row.freqHz || item.bw != row.bw) {
            continue;
        }
        const quint16 sfBit = (item.sf >= 5) ? quint16(1u << (item.sf - 5)) : 0u;
        if (sfBit != 0 && (row.sfBit & sfBit)) {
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

/* 详情：主表一行是"同频同 BW 的多个 SF"聚合来的，这里按位图拆成每个 SF 一行。
 * 库里只有这组 SF 的合并值，拆开后各行的频率/带宽/电平/首末捕获/次数共用同一份，
 * 只有 SF 列不同（纯展示，不重查库）。 */
void TemplateMonitorHistoryWidget::showDetail(int row)
{
    const std::optional<monitorHistoryRow> record = m_model->rowAt(row);
    if (!record.has_value()) {
        return;
    }

    TemplateMonitorHistoryDetailDialog dialog(*record, this);
    dialog.exec();
}

/* 把该行命中记录追加成一条重点监测条目（template_monitor）：
 * 频率/带宽/可选头/解调参数照抄；库里 sf 是位图，条目只收单值，取最低置位的那个 SF。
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

    TemplateMonitorItem item;
    item.templateId = m_templateId;
    item.isEnable = true;
    item.freqHz = record->freq_hz;
    item.bw = record->bw;
    for (int bit = 0; bit < 8; ++bit) {
        if (record->sf_bit & (1u << bit)) {
            item.sf = quint8(bit + 5);      // 命中表位图 bit n = SF(n+5)
            break;
        }
    }

    if (record->dataType == 0) {
        if (record->confirmed) {
            // 扫描真命中（RX 解出帧、参数实测）：按确认值落固定监测条目，只试命中的那一个 CR
            item.historyType = 3;           // 3=扫描命中导入（参数已确认）
            item.crMask = (record->cr >= 1 && record->cr <= 4)
                    ? quint8(1u << (record->cr - 1))
                    : quint8(0x0F);
            item.size = record->size;       // 命中帧带 data_len → 长度实测值
            item.sizeMax = record->size;
        } else {
            // 仅 CAD 检出（无帧，参数未知）→ 待遍历条目
            //（模板启动时该条目建 MonitorScanTask，任务内逐 CR 试收确认）
            item.historyType = 0;
            item.crMask = 0x0F;             // 4 个 CR 全试
            item.size = 0;                  // 没解出帧：长度未知，展示为 "-"
            item.sizeMax = 0;
        }
    } else {
        // 重点监测/控守行导入：参数已确认（命中帧实测）→ 固定监测，只试命中的那一个 CR
        item.historyType = 1;
        item.crMask = (record->cr >= 1 && record->cr <= 4)
                ? quint8(1u << (record->cr - 1))
                : quint8(0x0F);
        // 命中帧没带长度时同样按未知落 0/0（不要拿 255 当哨兵，否则与真实 255 分不开）
        item.size = record->size;
        item.sizeMax = record->size;
    }
    item.crcEnable = record->crc != 0;
    item.iqReverse = record->iq != 0;
    item.header = record->header != 0;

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

/* 删除该行：去重后一行代表"同频同 BW 同 SF"的一组库行，按这组键整组删，删完重查当前页 */
void TemplateMonitorHistoryWidget::deleteRow(int row)
{
    const std::optional<monitorHistoryRow> record = m_model->rowAt(row);
    if (!record.has_value() || m_templateId <= 0) {
        return;
    }

    if (!m_service->removeMonitorHistoryGroup(record->freq_hz, record->bw,
                                              record->sf_bit, m_taskIds,
                                              record->dataType)) {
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
    // 没勾选任务就不给数据：本页的命中一律以"已选任务"为范围，
    // 不做"没选就查整个模板"的兜底（那样用户会误以为数据是这次搜索的结果）
    if (!m_service || m_templateId <= 0 || m_taskIds.isEmpty()) {
        m_model->clearRows();
        m_totalCount = 0;
        ui->widget_2->setPageRange(1, 1);
        // 清空也会触发模型 reset，CTable 会自动按表头重算一次列宽，无需手工调用
        return;
    }

    // 同步字/网络是模板级信息，可选头要按模板条目回填：每页查库前先取一次模板信息
    m_syncWord = 0x3444;                // 取不到就退回公网惯例值
    m_items.clear();
    TemplateInfo info;
    if (m_service->loadTemplate(m_templateId, info)) {
        m_syncWord = info.syncWord;
    }
    m_items = m_service->loadMonitorItems(m_templateId, true);

    // 上面已排除"没选任务"的情况，这里只需按已选任务统计
    m_totalCount = m_service->monitorHistoryCount(m_templateId, m_taskIds);
    m_page = qBound(1, m_page, pageCount());

    QList<monitorHistoryRow> rows;
    if (m_totalCount > 0) {
        const QList<MonitorHistoryRow> dbRows =
                m_service->monitorHistoryPage(m_templateId,
                                              (m_page - 1) * m_pageSize, m_pageSize,
                                              m_taskIds);
        rows.reserve(dbRows.size());
        for (const MonitorHistoryRow &row : dbRows) {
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