#ifndef APPMANAGER_H
#define APPMANAGER_H

#include <QObject>
#include <memory>

class QThread;
class TcpTransport;
class TcpService;
class TcpManager;
class DeviceManager;
class TaskManager;
class AppService;
class MainWindow;
class DataManager;
class DataService;
class SessionRecordBridge;
class SignalTaskTracker;

// 应用组合根：创建/持有所有管理器与主窗口，main 只创建它。
class AppManager : public QObject
{
    Q_OBJECT
public:
    explicit AppManager(QObject *parent = nullptr);
    ~AppManager() override;

    bool start();

    // 对外两个门面：任务（AppService） / 数据（DataService），外界只拿这两个。
    AppService *appService() const { return m_appService.get(); }
    DataService *dataService() const { return m_dataService.get(); }

private:
    void loadStyleSheet();
    // T4 实时业务链线程：创建线程 + 按序 moveToThread 搬迁，连接在构造阶段已就位。
    void startThreads();
    void stopThreads();

    // 阶段零/一（多线程拆分）：全部业务对象去除 QObject parent 链，改 std::unique_ptr 持有。
    // 依赖关系决定成员声明顺序（析构按声明逆序→被依赖者最后析构）：
    // transport → tcpService/tcpManager → deviceManager → taskManager → dataManager →
    // dataService → appService → recordBridge → signalTracker → window
    std::unique_ptr<TcpTransport> m_transport;     // 拥有：传输层
    std::unique_ptr<TcpService> m_tcpService;      // 拥有：协议层
    std::unique_ptr<TcpManager> m_tcpManager;
    std::unique_ptr<DeviceManager> m_deviceManager;
    std::unique_ptr<TaskManager> m_taskManager;
    std::unique_ptr<DataManager> m_dataManager;    // 拥有：SQLite 连接池（DataService 编排使用）
    std::unique_ptr<DataService> m_dataService;    // 拥有：数据层业务门面
    std::unique_ptr<AppService> m_appService;
    std::unique_ptr<SessionRecordBridge> m_recordBridge;   // 拥有：会话/命中落库桥（组合根只组装）
    std::unique_ptr<SignalTaskTracker> m_signalTracker;    // 拥有：升级链（命中聚合/阈值/派发，P2.12）
    std::unique_ptr<MainWindow> m_window;

    // 阶段一：T4 实时业务链工作线程。持有而不作为父对象（QObject parent 链已解开），
    // 只提供事件循环；run 内成员（DeviceManager/TaskManager/AppService/SignalTaskTracker）
    // 已经 moveToThread 迁入，事件循环退场交给 stopThreads（quit + wait）。
    std::unique_ptr<QThread> m_t4Thread;

    // 阶段一-T2（§24 落库单写者）：会话/命中落库专用线程。SessionRecordBridge 迁入，
    // 成为数据域库唯一写者（攒批 flush + 批量事务）；主线程 UI 查询靠 WAL 与写并行。
    std::unique_ptr<QThread> m_t2Thread;

    // 阶段三（§25T1 网络收发线程）：TcpTransport/TcpService 迁入，socket 读/拆包/
    // 解码全部在 T1-Net 事件循环执行，主线程不再碰 TCP。
    std::unique_ptr<QThread> m_t1Thread;
};

#endif // APPMANAGER_H