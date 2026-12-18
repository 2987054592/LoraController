#include "templatemonitoraddedwidget.h"
#include "ui_templatemonitoraddedwidget.h"

#include "ctable.h"
#include "centeredcheckdelegate.h"
#include "commonoperation.h"
#include "dataservice.h"
#include "pagehelper.h"
#include "templatemonitoradddialog.h"
#include "templatemonitoraddedmodel.h"
#include "templateservice.h"

#include <optional>

TemplateMonitorAddedWidget::TemplateMonitorAddedWidget(DataService *service, qint64 templateId,
                                                       QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::TemplateMonitorAddedWidget)
    , m_service(service)
    , m_templateId(templateId)
{
    ui->setupUi(this);
    initTable();
    initPageHelper();
    // 数据不在这里读：由外层弹窗在 showEvent 里调 reload()

    // 手动添加：弹窗确认后条目已落库，这里重查当前页即可
    connect(ui->pushButton, &QPushButton::clicked, this, [this]() {
        if (!m_service || m_templateId <= 0) {
            return;
        }
        TemplateMonitorAddDialog dialog(m_service, m_templateId, this);
        if (dialog.exec() == QDialog::Accepted) {
            reload();
        }
    });
}

TemplateMonitorAddedWidget::~TemplateMonitorAddedWidget()
{
    delete ui;
}

void TemplateMonitorAddedWidget::setTemplateId(qint64 templateId)
{
    m_templateId = templateId;
}

/* 已添加条目表：11 列数据 + 末尾操作列（只有"删除"）。
 * 勾选启用是就地变更，按主键回写库，不必整表重存。 */
void TemplateMonitorAddedWidget::initTable()
{
    m_model = new templatemonitoraddedmodel(this);
    ui->tableView->bindModel(m_model);

    // 列宽与行高由 CTable::fitToContents 按内容量（见 loadPage），
    // 总宽不够时出横向滚动条，而不是把字压成省略号
    ui->tableView->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);

    ui->tableView->setOperations({
        { commonoperation::Delete, QStringLiteral("删除") },
    }, templatemonitoraddedmodel::OperationColumn);

    // 勾选框默认贴单元格左边缘，与居中的表头对不齐；共用委托把指示器画在正中
    ui->tableView->setItemDelegateForColumn(templatemonitoraddedmodel::EnableColumn,
                                            new CenteredCheckDelegate(ui->tableView));

    connect(ui->tableView, &CTable::operationClicked,
            this, &TemplateMonitorAddedWidget::onOperationClicked);

    // 勾选变化立即回写库：单行 UPDATE，不整表重存
    connect(m_model, &templatemonitoraddedmodel::enabledToggled,
            this, [this](int row, bool on) {
        if (!m_service) {
            return;
        }
        const std::optional<TemplateMonitorItem> item = m_model->rowAt(row);
        if (!item.has_value() || item->id < 0) {
            return;
        }
        m_service->setMonitorItemEnabled(item->id, on);
    });
}

/* 分页条：每页条数 / 上一页 / 下一页 / 跳页。翻页一律重查库（LIMIT/OFFSET），
 * 界面只持有当前页，不在内存里存一份全量结果。 */
void TemplateMonitorAddedWidget::initPageHelper()
{
    ui->widget->setComboxItem(QStringLiteral("10/页"), 10);
    ui->widget->setComboxItem(QStringLiteral("20/页"), 20);
    ui->widget->setComboxItem(QStringLiteral("50/页"), 50);
    ui->widget->setComboxItem(QStringLiteral("100/页"), 100);

    connect(ui->widget, &pagehelper::pageSizeChanged, this, [this](int size) {
        if (size <= 0) {
            return;
        }
        m_pageSize = size;
        m_page = 1;                     // 每页条数变了，回到第一页最直观
        loadPage();
    });
    connect(ui->widget, &pagehelper::preVPageRequested,
            this, [this]() { setPage(m_page - 1); });
    connect(ui->widget, &pagehelper::nextPageRequested,
            this, [this]() { setPage(m_page + 1); });
    connect(ui->widget, &pagehelper::pageJumpRequested,
            this, [this](int page) { setPage(page); });
}

int TemplateMonitorAddedWidget::pageCount() const
{
    // 空结果也留一页，避免跳页框出现 1..0 这种非法区间
    return qMax(1, (m_totalCount + m_pageSize - 1) / m_pageSize);
}

void TemplateMonitorAddedWidget::setPage(int page)
{
    const int target = qBound(1, page, pageCount());
    if (target == m_page) {
        return;
    }
    m_page = target;
    loadPage();
}

/* 重新查库：先 COUNT 算总页数，再按当前页取一页数据灌进模型。
 * 只取一页，界面不缓存全量结果。 */
void TemplateMonitorAddedWidget::reload()
{
    m_page = 1;                         // 重新查库后回到第一页
    loadPage();
}

void TemplateMonitorAddedWidget::loadPage()
{
    if (!m_service) {
        m_model->clearRows();
        m_totalCount = 0;
        ui->widget->setPageRange(1, 1);
        // 空表也按表头量一次：否则列宽会停在上一次的取值上，看着像没刷新
        ui->tableView->fitToContents({ templatemonitoraddedmodel::CreatedAtColumn });
        return;
    }

    // "网络"列取模板级信息：同步字决定公网/私网，条目表里不重复存
    if (m_templateId > 0) {
        TemplateInfo info;
        if (m_service->loadTemplate(m_templateId, info)) {
            m_model->setSyncWord(info.syncWord);
        }
    }

    // 模板未落库（新建但还没保存）时没有条目，直接给空表
    m_totalCount = (m_templateId > 0) ? m_service->monitorItemCount(m_templateId) : 0;
    m_page = qBound(1, m_page, pageCount());

    QList<TemplateMonitorItem> rows;
    if (m_totalCount > 0) {
        rows = m_service->monitorItemPage(m_templateId,
                                          (m_page - 1) * m_pageSize, m_pageSize);
    }

    m_model->setRows(rows);
    // 跳页框的取值与总页数跟着走（越界已在这里夹紧）
    ui->widget->setPageRange(m_page, pageCount());
    // 行集合变了，操作列按钮刚被重建，按内容与按钮尺寸重算列宽与行高
    ui->tableView->fitToContents({ templatemonitoraddedmodel::CreatedAtColumn });
}

void TemplateMonitorAddedWidget::onOperationClicked(int row, const commonoperation &operation)
{
    if (operation.action() == commonoperation::Delete) {
        deleteRow(row);
    }
}

/* 删除该行：按库主键删 template_monitor 的那一行，删完重查当前页 */
void TemplateMonitorAddedWidget::deleteRow(int row)
{
    if (!m_service) {
        return;
    }
    const std::optional<TemplateMonitorItem> item = m_model->rowAt(row);
    if (!item.has_value() || item->id < 0) {
        return;
    }

    if (!m_service->removeMonitorItem(item->id)) {
        return;
    }
    // 删掉的可能正好是当前页最后一行，总条数变了页数会跟着缩一页，重查一次即可
    loadPage();
}

/* 勾选与删除都是即时落库，本页没有"待保存"的本地状态 */
bool TemplateMonitorAddedWidget::save()
{
    return true;
}