#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "navwidget.h"
#include "scanpage.h"

#include "commonoperation.h"
#include <qDebug>

#include "appservice.h"
#include "dataservice.h"
#include "toastdialog.h"

MainWindow::MainWindow(AppService *appService, DataService *dataService,
                       QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_appService(appService)
    , m_dataService(dataService)
{
    ui->setupUi(this);
    initUi();
    initTcp();
}

MainWindow::~MainWindow()
{
    delete ui;
}
void MainWindow::initUi() {
    //初始化UI
    // stackedWidget 占 90%，导航条占 10%（索引 0 是 stackedWidget，索引 1 是导航条）
    ui->splitter->setStretchFactor(0, 9);   // stackedWidget 拉伸因子 9
    ui->splitter->setStretchFactor(1, 1);   // 导航条拉伸因子 1
    // 不允许把窗格拖小/拖没，保证比例稳定
    ui->splitter->setCollapsible(0, false);
    ui->splitter->setCollapsible(1, false);

    // 底部导航条只发“页面索引”信号，页面切换统一在这里处理
    connect(ui->navWidget, &NavWidget::pageRequested, this, [this](int index) {
        ui->stackedWidget->setCurrentIndex(index);
    });
    connect(ui->page_7,&ScanPage::operationClicked,this,[this](int row,const commonoperation &operation){
        switch(operation.action()){
        case commonoperation::Detail: {
            // 显示详情
            qDebug() << "显示详情";
            break;
        }
        case commonoperation::Edit :{
            // 编辑
            qDebug() << "编辑";
            break;
        }
        default:
            break;
        }
    });

    // 页面只拿两个门面（任务/数据），由 MainWindow 统一注入
    ui->page_7->setAppService(m_appService);
    ui->page_7->setDataService(m_dataService);

    // [临时测试] 芯片禁派验证：device=1 / chip=1 不参与监测类任务。
    // 预期：走调度器下发监测时 firstFreeChip 跳过该芯片，改派其它在线芯片；
    //       若该芯片是唯一在线芯片，任务只排队、不抢占，芯片上的 TX 继续发。
    // 验证完成后删除本段（或调用 clearChipTaskPolicies 恢复）。
    // if (m_appService) {
    //     ChipTaskPolicy policy;
    //     policy.deviceId = 1;
    //     policy.chip = 1;
    //     policy.forbiddenTaskTypes = {
    //         static_cast<int>(TaskType::MonitorScan),
    //         static_cast<int>(TaskType::Monitor),
    //         static_cast<int>(TaskType::Guard),
    //     };
    //     m_appService->setChipTaskPolicies(QList<ChipTaskPolicy>{ policy });
    //     qDebug() << "[TEST] 已禁止 device=1 chip=1 执行监测类任务";
    // }
}

void MainWindow::initTcp() {
    if (!m_appService) {
        return;
    }

    // 设备上线/离线/握手绑定：UI 只做状态呈现。
    // 握手查询由 DeviceManager 在连接后自动下发，UI 不重复发协议命令
    connect(m_appService, &AppService::deviceAdded, this, [](DeviceId id) {
        qDebug() << "设备上线, ID:" << id;
    });
    connect(m_appService, &AppService::deviceRemoved, this, [](DeviceId id) {
        qDebug() << "设备离线, ID:" << id;
    });
    connect(m_appService, &AppService::deviceBound, this, [](DeviceId id) {
        qDebug() << "设备握手完成, 真实ID:" << id;
    });

    // [临时测试] TCP 连接成功（握手拿到真实 ID）后，自动向 device=1 / chip=1 下发一路 TX：
    //   433.125MHz / SF8 / 125K / CR 4/5 / CRC 关 / IQ 正常 / -6dBm / "HELLO" / 间隔 200ms。
    // 走 sendTxDirect（直连下发）：不建任务、不排队、不占会话，
    // 因此模板照常可以启动，两边互不干扰。测完用 stopTxDirect(1, 1) 收尾。
    // 验证完成后删除本段。
    connect(m_appService, &AppService::deviceBound, this, [this](DeviceId id) {
        static bool txTestSent = false;
        if (id != 1 || txTestSent) {
            return;
        }
        txTestSent = true;

        TxRequest req;
        req.chip = 1;
        req.freqHz = 433125000;             // 433.125 MHz
        req.sf = 8;                         // SF8
        req.bw = 0x04;                      // 0x04 = 125K
        req.cr = 1;                         // 1 = 4/5
        req.ldro = 0;
        req.crc = 0;                        // 0 = CRC 关
        req.header = 0;                     // 显式头
        req.iq = 0;                         // 0 = IQ 正常（不反转）
        req.txDbm = -6;                     // 发射功率 -6 dBm
        req.intervalMs = 200;               // 发送间隔 200ms
        req.payload = QByteArray("HELLO");

        qDebug() << "[TEST][TX] 直连下发 device=" << id << "chip=" << req.chip
                 << "freq=" << req.freqHz
                 << "sf=" << req.sf
                 << "bw=" << req.bw << "(125K)"
                 << "cr=" << req.cr << "(4/5)"
                 << "crc=" << req.crc << "(off)"
                 << "iq=" << req.iq << "(normal)"
                 << "txDbm=" << req.txDbm
                 << "intervalMs=" << req.intervalMs
                 << "payload=" << req.payload;

        const bool sent = m_appService->sendTxDirect(id, req,
            [](bool ok, int errorCode) {
                if (ok) {
                    qDebug() << "[TEST][TX] 固件已受理 TX 任务（ACK ok），开始按间隔循环发送";
                } else {
                    qDebug() << "[TEST][TX] 固件拒绝 TX 任务 errorCode=" << errorCode;
                }
            });
        qDebug() << "[TEST][TX] TX_REQ 帧下发" << (sent ? "成功" : "失败（设备未绑定/链路不可用）");
    });

    // 监听失败可见化：此前 listenError 四层转发到 AppService 后无任何消费者
    connect(m_appService, &AppService::listenError, this, [this](const QString &err) {
        ToastDialog::showToast(QStringLiteral("TCP 监听失败：%1").arg(err), false, this);
    });

    // 数据库不可用显式暴露：此前只 qWarning，落库全部静默失败、界面照常运行
    if (m_dataService && !m_dataService->isDbAvailable()) {
        ToastDialog::showToast(
            QStringLiteral("数据库初始化失败：模板/命中落库不可用，请检查程序目录 db 权限"),
            false, this);
    }
}