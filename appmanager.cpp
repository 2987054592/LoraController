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
#include <QThread>

AppManager::AppManager(QObject *parent)
    : QObject(parent)
{
    m_transport     = std::make_unique<TcpTransport>();
    m_tcpService    = std::make_unique<TcpService>(m_transport.get());
    m_tcpManager    = std::make_unique<TcpManager>(m_transport.get());
    m_deviceManager = std::make_unique<DeviceManager>(m_tcpService.get());
    m_taskManager   = std::make_unique<TaskManager>(m_deviceManager.get());

    // 数据层：连接池 + 业务门面（内部编排各子 Service）。
    // DataService 不再依赖 AppService（依赖方向 app→data 单向下沉），
    // 故先于 AppService 创建。
    m_dataManager = std::make_unique<DataManager>();
    if (!m_dataManager->initialize(4)) {
        qWarning() << "[AppManager] 数据库初始化失败，模板/命中落库不可用:"
                   << m_dataManager->sysDbPath() << m_dataManager->dataDbPath();
    }
    m_dataService = std::make_unique<DataService>(m_dataManager.get());

    m_appService = std::make_unique<AppService>(m_deviceManager.get(), m_tcpManager.get(),
                                                m_taskManager.get(), m_dataService.get());

    // 在线芯片来源注入：数据层不依赖设备层，在线全集由组合根供给（模板在线表展示用）
    m_dataService->setOnlineChipSource([this]() {
        return m_appService ? m_appService->allOnlineChips() : QList<ChipRef>();
    });

    /* 落库接线：会话/命中的落库规则封装在 SessionRecordBridge（组合根只组装，不写业务）。
     * 会话管理类*/
    m_recordBridge = std::make_unique<SessionRecordBridge>(m_appService.get(), m_dataService.get());

    // 升级链（P2.12）：命中聚合/阈值判定/防重复派发。基底与组合表走参数源唯一实现
    // DbParamSource（经 DataService::paramSource()），阈值走 DataService 门面 profile。
    m_signalTracker = std::make_unique<SignalTaskTracker>(m_appService.get(), m_taskManager.get(),
                                                          m_dataService->paramSource(),
                                                          m_dataService.get());

    // 温和停止接线（§16.4 拍板 B）：UI 停止 → TaskManager::stopSession 发断链信号 →
    // tracker 全登记条目打 CreateDown，自然收尾后不再续派（不杀任务）。
    connect(m_taskManager.get(), &TaskManager::sessionGracefulStop,
            m_signalTracker.get(), &SignalTaskTracker::requestGracefulStop);
}

AppManager::~AppManager()
{
    // 先停 T4 事件循环再析构业务成员：避免退场途中仍有队列投递打到已析构对象。
    // 此后成员析构按声明逆序（业务链对象落在主线程被查无遗漏地回收）。
    stopThreads();
}

/* T4 实时业务链搬迁：四个对象 moveToThread 迁入独立工作线程。
 * 全部 connect 在构造阶段已就位，搬后自动按“发出线程 vs 接收线程”选 direct/queued：
 *  - T4 内部互连（deviceManager→taskManager→appService→signalTracker）保持 direct 同步；
 *  - 主线程侧（UI / recordBridge / 切换面）自动退化为 queued，跨线程只传值/有注册的元类型。
 * 子对象（DeviceService/LoraDevice/各 QTimer）随宿主对象一并搬迁，无需逐个 move。 */
void AppManager::startThreads()
{
    // 无 parent 创建：QThread 归 unique_ptr 所有，避免与 QObject 父子链产生双重释放。
    m_t4Thread = std::make_unique<QThread>();
    m_t4Thread->setObjectName(QStringLiteral("T4-Realtime"));

    m_deviceManager->moveToThread(m_t4Thread.get());
    m_taskManager->moveToThread(m_t4Thread.get());
    m_appService->moveToThread(m_t4Thread.get());
    m_signalTracker->moveToThread(m_t4Thread.get());

    m_t4Thread->start();

    // T2 落库单写者（§24）：SessionRecordBridge 搬入独立线程，成为数据域库唯一写者。
    // 连接（sessionChanged/hitReceived → recordBridge）在构造阶段已就位，搬后跨线程
    // 自动退化为 queued；flush 定时器在 T2 事件循环内启（startFlushTimer 跨线程投递执行）。
    m_t2Thread = std::make_unique<QThread>();
    m_t2Thread->setObjectName(QStringLiteral("T2-DbWriter"));
    m_dataService->setWriterThread(m_t2Thread.get());   // T2 专属写入口的亲和路由目标
    m_recordBridge->moveToThread(m_t2Thread.get());
    m_t2Thread->start();
    QMetaObject::invokeMethod(m_recordBridge.get(), "startFlushTimer", Qt::QueuedConnection);
}

void AppManager::stopThreads()
{
    // 先停 T4 再停 T2：T4 停后不再产生新命中投递；T2 同步兜底 flush 一次攒批
    //（BlockingQueuedConnection 在 T2 上执行，清空 >120ms 内未到定时器的尾巴），再停循环。
    if (m_t4Thread && m_t4Thread->isRunning()) {
        m_t4Thread->quit();
        m_t4Thread->wait();
    }
    if (m_t2Thread && m_t2Thread->isRunning()) {
        QMetaObject::invokeMethod(m_recordBridge.get(), "flushPending",
                                  Qt::BlockingQueuedConnection);
        m_t2Thread->quit();
        m_t2Thread->wait();
    }
}

bool AppManager::start()
{
    loadStyleSheet();

    m_window = std::make_unique<MainWindow>(m_appService.get(), m_dataService.get());
    m_window->showFullScreen();

    // 业务链搬进 T4 后再开监听：接包/命中处理从此与 UI 事件循环隔离。
    startThreads();

    return m_tcpManager->startServer(23);
}

void AppManager::loadStyleSheet()
{
    QFile qssFile(":/style.qss");
    if (qssFile.open(QFile::ReadOnly | QFile::Text)) {
        qApp->setStyleSheet(QString::fromUtf8(qssFile.readAll()));
    }
}