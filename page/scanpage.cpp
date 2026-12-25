#include "scanpage.h"
#include "ui_scanpage.h"

#include "scandetectpage.h"
#include "keymonitorpage.h"
#include "guardcapturepage.h"

#include "appservice.h"
#include "dataservice.h"
#include "devicestatusdialog.h"
#include "templatemanagedialog.h"
#include "toastdialog.h"

#include <QLayoutItem>
#include <QMessageBox>
#include <QSizePolicy>
#include <QToolButton>

ScanPage::ScanPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ScanPage)
{
    ui->setupUi(this);
    initQuickPanel();

    // 页签业务信号向上转发：ScanPage 只做“承上启下”的容器
    connect(ui->scanDetectTab, &ScanDetectPage::operationClicked,
            this, &ScanPage::operationClicked);

    // 查看设备状态按钮
    connect(ui->pushButton_2, &QPushButton::clicked,
            this, &ScanPage::onQueryDeviceInfoClicked);

    // 预设模板管理按钮 → 打开管理弹窗，关闭后刷新快速启动按钮
    connect(ui->pushButton, &QPushButton::clicked,
            this, &ScanPage::onTemplateManagerClicked);
}

ScanPage::~ScanPage()
{
    delete ui;
}

/* 预设模板侧栏：三个页签共用的常驻区域，初始化"停止会话"按钮 */
void ScanPage::initQuickPanel()
{
    // 左侧页签区吃掉可伸缩空间，右侧模板栏保持固有宽度（由 ui 里的 minimumSize 定宽）
    ui->splitter->setStretchFactor(0, 1);
    ui->splitter->setStretchFactor(1, 0);
    // 模板栏可拖动调整，但不允许被拖没
    ui->splitter->setCollapsible(1, false);

    // 停止当前模板会话：此前全项目没有任何停止入口，会话只能自然结束或重启进程。
    // 与驻守清账修复配套——手动停会话时 garrison 也会正确释放。
    m_stopButton = new QToolButton(this);
    m_stopButton->setObjectName(QStringLiteral("StopSessionButton"));
    m_stopButton->setText(QStringLiteral("停止会话"));
    m_stopButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_stopButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_stopButton->setMinimumHeight(56);
    m_stopButton->setCursor(Qt::PointingHandCursor);
    ui->quickLayout->addWidget(m_stopButton);
    connect(m_stopButton, &QToolButton::clicked, this, [this] {
        if (m_appService) {
            m_appService->stopSessionAsync();
            ToastDialog::showToast(QStringLiteral("已请求停止当前会话"), true, this);
        }
    });
}

void ScanPage::setAppService(AppService *service)
{
    m_appService = service;

    ui->scanDetectTab->setAppService(service);
    ui->keyMonitorTab->setAppService(service);
    ui->guardTab->setAppService(service);
}

void ScanPage::setDataService(DataService *service)
{
    m_dataService = service;

    ui->keyMonitorTab->setDataService(service);
    ui->guardTab->setDataService(service);
    refreshQuickTemplates();
}

void ScanPage::addScan(const scanStruct &info) { ui->scanDetectTab->addScan(info); }
void ScanPage::removeScanAt(int row)          { ui->scanDetectTab->removeScanAt(row); }
int ScanPage::scanCount() const               { return ui->scanDetectTab->scanCount(); }
std::optional<scanStruct> ScanPage::scanAt(int row) const {
    return ui->scanDetectTab->scanAt(row);
}

/* 查看设备状态：打开状态弹窗，按 MCU 分组展示各芯片运行状态 */
void ScanPage::onQueryDeviceInfoClicked()
{
    if (!m_appService) {
        return;
    }

    DeviceStatusDialog dlg(m_appService, window());
    dlg.exec();
}

/* 预设模板管理：弹窗内改完模板（改名/新建/删除/开关快速启动）后立即刷新按钮 */
void ScanPage::onTemplateManagerClicked()
{
    if (!m_dataService) {
        return;
    }

    // 启动走任务门面（AppService），数据 CRUD 走数据门面（DataService）
    TemplateManagerDialog dlg(m_appService, m_dataService, window());
    dlg.exec();

    refreshQuickTemplates();
}

/* 重建快速启动按钮：一个 is_shortcut=1 的模板对应一个按钮，文字为模板名 */
void ScanPage::refreshQuickTemplates()
{
    // 只清"快速启动"按钮；末尾固定的"停止会话"按钮与 stretch 由下方重建/保留
    while (ui->quickLayout->count() > 1) {
        QLayoutItem *item = ui->quickLayout->takeAt(0);
        if (QWidget *w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }
    // stretch 插在"停止会话"按钮之前：按钮少时模板列表仍顶部对齐
    ui->quickLayout->insertStretch(ui->quickLayout->count() - 1);

    if (!m_dataService) {
        return;
    }

    const QList<TemplateInfo> tpls = m_dataService->quickTemplateList();
    for (const TemplateInfo &tpl : tpls) {
        QToolButton *btn = new QToolButton(this);
        btn->setObjectName(QStringLiteral("QuickTemplateButton"));
        btn->setText(tpl.name);
        btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setMinimumHeight(56);
        btn->setCursor(Qt::PointingHandCursor);
        ui->quickLayout->insertWidget(ui->quickLayout->count() - 2, btn);

        const qint64 id = tpl.id;
        const QString name = tpl.name;
        connect(btn, &QToolButton::clicked, this, [this, id, name] {
            startQuickTemplate(id, name);
        });
    }
}

/* 一键启动：走 AppService 异步门面（T4 执行完整链路，结果回投主线程回调），失败原因经回调透出 */
void ScanPage::startQuickTemplate(qint64 templateId, const QString &templateName)
{
    if (!m_appService) {
        return;
    }

    // 页面只写单层回调：全部在主线程执行（AppService::startTemplateByIdAsync 内部
    // 封装了两层 queued 投递——业务在 T4 跑、done 回主线程，UI 不感知线程）。
    m_appService->startTemplateByIdAsync(
        templateId,
        [this, templateName](qint64 tplId, const QString &error) {
            if (tplId <= 0) {
                QMessageBox::warning(this, QStringLiteral("启动失败"),
                    error.isEmpty()
                        ? QStringLiteral("模板「%1」启动失败：模板不存在、条目为空或当前没有可用芯片。")
                              .arg(templateName)
                        : error);
                return;
            }
            // 启动成功给个非阻塞提示，2s 后自动消失，不打断继续操作
            ToastDialog::showToast(QStringLiteral("模板「%1」已启动").arg(templateName), true, this);
        });
}