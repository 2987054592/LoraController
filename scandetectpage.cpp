#include "scandetectpage.h"
#include "ui_scandetectpage.h"

#include "ctable.h"
#include "lorascanmodel.h"
#include "appservice.h"
#include "dataservice.h"
#include "devicestatusdialog.h"
#include "templatemanagedialog.h"
#include "toastdialog.h"

#include <QDateTime>
#include <QLayoutItem>
#include <QMessageBox>
#include <QSizePolicy>
#include <QToolButton>
#include <QVBoxLayout>

ScanDetectPage::ScanDetectPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ScanDetectPage)
    , m_scanModel(new lorascanmodel(this))
{
    ui->setupUi(this);
    InitPagehelper();
    InitUi();
    ui->scanTable->bindModel(m_scanModel);
    ui->scanTable->setOperations({
        { commonoperation::Detail, "详情" },
        { commonoperation::Delete, "删除" },
    }, lorascanmodel::OperationColumn);

    connect(ui->scanTable, &CTable::operationClicked,
            this, &ScanDetectPage::operationClicked);

    // 查看设备状态按钮
    connect(ui->pushButton_2, &QPushButton::clicked,
            this, &ScanDetectPage::onQueryDeviceInfoClicked);

    // 预设模板管理按钮 → 打开管理弹窗，关闭后刷新快速启动按钮
    connect(ui->pushButton, &QPushButton::clicked,
            this, &ScanDetectPage::onTemplateManagerClicked);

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
            m_appService->stopSession();
            ToastDialog::showToast(QStringLiteral("已请求停止当前会话"), true, this);
        }
    });
}

ScanDetectPage::~ScanDetectPage()
{
    delete ui;
}

void ScanDetectPage::addScan(const scanStruct &info) { m_scanModel->addScan(info); }
void ScanDetectPage::removeScanAt(int row)          { m_scanModel->removeScanAt(row); }
int ScanDetectPage::scanCount() const               { return m_scanModel->scanCount(); }
std::optional<scanStruct> ScanDetectPage::scanAt(int row) const {
    return m_scanModel->scanAt(row);
}
lorascanmodel *ScanDetectPage::scanModel() const    { return m_scanModel; }

void ScanDetectPage::setAppService(AppService *service)
{
    // 允许重复注入：先断旧的，避免同一命中被加两次
    if (m_appService) {
        disconnect(m_appService, &AppService::hitReceived,
                   this, &ScanDetectPage::onHitReceived);
        disconnect(m_appService, &AppService::sessionChanged, this, nullptr);
    }

    m_appService = service;
    if (!m_appService) {
        return;
    }

    // 固件命中上报（AppService 已把协议结构转成 HitSummary）
    connect(m_appService, &AppService::hitReceived,
            this, &ScanDetectPage::onHitReceived);

    // 新会话开始（任一入口启动模板都会走到这里）→ 清掉上一轮结果，
    // 否则"首次捕获"会沿用上一轮的旧时间戳
    connect(m_appService, &AppService::sessionChanged, this,
            [this](qint64, bool active) {
                if (active) {
                    m_scanModel->clearScans();
                }
            });
}

/* 命中上报 → 扫描结果表：一条命中一行，同频同 SF 合并到已有行 */
void ScanDetectPage::onHitReceived(const HitSummary &hit)
{
    scanStruct info;
    info.freq_hz = hit.freqHz;
    info.sf = hit.sf;
    info.level = hit.level;         // 电平：直接取下位机上报的 RSSI，在 AppService 里填好
    info.capture_count = 1;         // 合并时由模型累加
    info.key_monitoring = 0;        // 重点标记由用户操作决定，上报不置位

    const quint64 now = quint64(QDateTime::currentMSecsSinceEpoch());
    info.first_capture_time = now;      // 新行即首次捕获时刻
    info.finally_capture_time = now;    // 合并时由模型刷新为最新时刻

    const int before = m_scanModel->scanCount();
    m_scanModel->applyScan(info);

    // 只有真的新增了行才滚到底：合并老行时不该打断用户当前浏览位置
    if (m_scanModel->scanCount() != before) {
        ui->scanTable->scrollToBottom();
    }
}

void ScanDetectPage::setDataService(DataService *service)
{
    m_dataService = service;
    refreshQuickTemplates();
}

/* 查看设备状态：打开状态弹窗，按 MCU 分组展示各芯片运行状态 */
void ScanDetectPage::onQueryDeviceInfoClicked()
{
    if (!m_appService) {
        return;
    }

    DeviceStatusDialog dlg(m_appService, window());
    dlg.exec();
}

/* 预设模板管理：弹窗内改完模板（改名/新建/删除/开关快速启动）后立即刷新按钮 */
void ScanDetectPage::onTemplateManagerClicked()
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
void ScanDetectPage::refreshQuickTemplates()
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

/* 一键启动：候选/校验在 AppService，失败原因经 error 透出 */
void ScanDetectPage::startQuickTemplate(qint64 templateId, const QString &templateName)
{
    if (!m_appService) {
        return;
    }

    QString err;
    const qint64 started = m_appService->startTemplateById(templateId, &err);
    if (started <= 0) {
        QMessageBox::warning(this, QStringLiteral("启动失败"),
            err.isEmpty()
                ? QStringLiteral("模板「%1」启动失败：模板不存在、条目为空或当前没有可用芯片。")
                      .arg(templateName)
                : err);
        return;
    }
    // 启动成功给个非阻塞提示，2s 后自动消失，不打断继续操作
    ToastDialog::showToast(QStringLiteral("模板「%1」已启动").arg(templateName), true, this);
}

void ScanDetectPage::InitPagehelper() {
    ui->widget->setComboxItem("10/页", 10);
    ui->widget->setComboxItem("20/页", 20);
    ui->widget->setComboxItem("50/页", 50);
    ui->widget->setComboxItem("100/页", 100);
}
void ScanDetectPage::InitUi() {
    // 垂直 splitter：扫描表格填满剩余空间，分页条按内容高度固定、不参与拉伸
    ui->splitter->setStretchFactor(0, 1);   // scanTable 吃掉所有可伸缩空间
    ui->splitter->setStretchFactor(1, 0);   // pagehelper 保持固有高度
    // 不允许把窗格拖小/拖没，保证比例稳定
    ui->splitter->setCollapsible(0, false);
    ui->splitter->setCollapsible(1, false);
}