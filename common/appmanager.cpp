#include "globalconfig.h"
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
    if (!m_dataManager->initialize(GlobalConfig::kDbPoolSizePerRole)) {
        qWarning() << "[AppManager] 数据库初始化失败，模板/命中落库不可用:"
                   << m_dataManager->sysDbPath() << m_dataManager->dataDbPath();
    }
    m_dataService = std::make_unique<DataService>(m_dataManager.get());

    m_appService = std::make_unique<AppService>(m_deviceManager.get(), m_tcpManager.get(),
                                                m_taskManager.get(), m_dataService.get());

    // 在线芯片职责回归 AppService（设备层语义）：UI 在线表经 AppService::onlineChipsAsync
    // 两层 queued 投递读取 T4 内 DeviceManager，不再经 DataService 中转。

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
    m_t4Thread->setObjectName(GlobalConfig::realtimeThreadName());

    m_deviceManager->moveToThread(m_t4Thread.get());
    m_taskManager->moveToThread(m_t4Thread.get());
    m_appService->moveToThread(m_t4Thread.get());
    m_signalTracker->moveToThread(m_t4Thread.get());

    m_t4Thread->start();

    // T2 落库单写者（§24）：SessionRecordBridge 搬入独立线程，成为数据域库唯一写者。
    // 连接（sessionChanged/hitReceived → recordBridge）在构造阶段已就位，搬后跨线程
    // 自动退化为 queued；flush 定时器在 T2 事件循环内启（startFlushTimer 跨线程投递执行）。
    m_t2Thread = std::make_unique<QThread>();
    m_t2Thread->setObjectName(GlobalConfig::dbWriterThreadName());
    m_dataService->setWriterThread(m_t2Thread.get());   // T2 专属写入口的亲和路由目标
    m_recordBridge->moveToThread(m_t2Thread.get());
    m_t2Thread->start();
    QMetaObject::invokeMethod(m_recordBridge.get(), "startFlushTimer", Qt::QueuedConnection);

    // T1 网络收发线程（阶段三 §25）：TcpTransport/TcpService 迁入，socket 读/组帧/
    // 拆包/解码只在 T1-Net 事件循环执行，主线程不碰任何 TCP 数据。
    // 注意：本线程在 startServer（main 启动）之前建立，监听才能排队投递到 T1 执行。
    m_t1Thread = std::make_unique<QThread>();
    m_t1Thread->setObjectName(GlobalConfig::netThreadName());

    m_transport->moveToThread(m_t1Thread.get());
    m_tcpService->moveToThread(m_t1Thread.get());
    m_t1Thread->start();
}

void AppManager::stopThreads()
{
    // 先停 T4：实时业务链退出后不再产生新的帧投递 / 跨线程事件。
    if (m_t4Thread && m_t4Thread->isRunning()) {
        m_t4Thread->quit();
        m_t4Thread->wait();
    }

    // 再停 T1 网络收发：BlockingQueued 保证 stopListen（关 server + 撤全部 socket）在
    // T1 事件循环内完整执行完再退出——避免 socket 随 T1 线程销毁；随后 quit+wait。
    if (m_t1Thread && m_t1Thread->isRunning()) {
        QMetaObject::invokeMethod(m_transport.get(), &TcpTransport::stopListen,
                                  Qt::BlockingQueuedConnection);
        m_t1Thread->quit();
        m_t1Thread->wait();
    }

    // 最后停 T2：T4/T1 的落库投递不再发生；T2 同步兜底 flush 一次攒批
    //（BlockingQueuedConnection 在 T2 上执行，清空 >120ms 内未到定时器的尾巴），再停循环。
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

    // [临时测试] 芯片禁派验证：device=2 / chip=1 不参与监测类任务。
    // 放在 startThreads() 之后调用：此刻 AppService 已在 T4，
    // setChipTaskPolicies 的 queued 投递进 T4 队列、在 T4 执行访问 TaskManager。
    // 预期：走调度器下发监测时 firstFreeChip 跳过该芯片，改派其它在线芯片；
    //       若该芯片是唯一在线芯片，任务只排队、不抢占，芯片上的 TX 继续发。
    // 验证完成后删除本段（或调用 clearChipTaskPolicies 恢复）。
    if (m_appService) {
        ChipTaskPolicy policy;
        policy.deviceId = 2;
        policy.chip = 1;
        policy.forbiddenTaskTypes = {
            static_cast<int>(TaskType::MonitorScan),
            static_cast<int>(TaskType::Monitor),
            static_cast<int>(TaskType::Guard),
        };
        m_appService->setChipTaskPolicies(QList<ChipTaskPolicy>{ policy });
        qDebug() << "[TEST] 已禁止 device=2 chip=1 执行监测类任务";
    }

    return m_tcpManager->startServer(23);
}

void AppManager::loadStyleSheet()
{
    QFile qssFile(GlobalConfig::styleSheetPath());
    if (qssFile.open(QFile::ReadOnly | QFile::Text)) {
        qApp->setStyleSheet(GlobalConfig::themeStyleSheet(QString::fromUtf8(qssFile.readAll())));
    }
}