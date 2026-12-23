#include "appmanager.h"

#include "appservice.h"
#include "datamanager.h"
#include "dataservice.h"
#include "devicemanager.h"
#include "sessionrecordbridge.h"
#include "signaltasktracker.h"
#include "taskmanager.h"
#include "tcptransport.h"
#include "tcpservice.h"
#include "tcpmanager.h"
#include "mainwindow.h"

#include <QApplication>
#include <QDebug>
#include <QFile>

AppManager::AppManager(QObject *parent)
    : QObject(parent)
{
    m_transport     = new TcpTransport(this);
    m_tcpService    = new TcpService(m_transport, this);
    m_tcpManager    = new TcpManager(m_transport, this);
    m_deviceManager = new DeviceManager(m_tcpService, this);
    m_taskManager   = new TaskManager(m_deviceManager, this);

    // 数据层：连接池 + 业务门面（内部编排各子 Service）。
    // DataService 不再依赖 AppService（依赖方向 app→data 单向下沉），
    // 故先于 AppService 创建。
    m_dataManager = new DataManager(this);
    if (!m_dataManager->initialize(4)) {
        qWarning() << "[AppManager] 数据库初始化失败，模板/命中落库不可用:"
                   << m_dataManager->sysDbPath() << m_dataManager->dataDbPath();
    }
    m_dataService = new DataService(m_dataManager, this);

    m_appService = new AppService(m_deviceManager, m_tcpManager,
                                  m_taskManager, m_dataService, this);

    // 在线芯片来源注入：数据层不依赖设备层，在线全集由组合根供给（模板在线表展示用）
    m_dataService->setOnlineChipSource([this]() {
        return m_appService ? m_appService->allOnlineChips() : QList<ChipRef>();
    });

    /* 落库接线：会话/命中的落库规则封装在 SessionRecordBridge（组合根只组装，不写业务）。
     * 会话管理类*/
    m_recordBridge = new SessionRecordBridge(m_appService, m_dataService, this);

    // 升级链（P2.12）：命中聚合/阈值判定/防重复派发。基底与组合表走参数源唯一实现
    // DbParamSource（经 DataService::paramSource()），阈值走 DataService 门面 profile。
    m_signalTracker = new SignalTaskTracker(m_appService, m_taskManager,
                                            m_dataService->paramSource(),
                                            m_dataService, this);

    // 温和停止接线（§16.4 拍板 B）：UI 停止 → TaskManager::stopSession 发断链信号 →
    // tracker 全登记条目打 CreateDown，自然收尾后不再续派（不杀任务）。
    connect(m_taskManager, &TaskManager::sessionGracefulStop,
            m_signalTracker, &SignalTaskTracker::requestGracefulStop);
}

AppManager::~AppManager() = default;

bool AppManager::start()
{
    loadStyleSheet();

    m_window = std::make_unique<MainWindow>(m_appService, m_dataService);
    m_window->showFullScreen();

    return m_tcpManager->startServer(23);
}

void AppManager::loadStyleSheet()
{
    QFile qssFile(":/style.qss");
    if (qssFile.open(QFile::ReadOnly | QFile::Text)) {
        qApp->setStyleSheet(QString::fromUtf8(qssFile.readAll()));
    }
}