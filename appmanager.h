#ifndef APPMANAGER_H
#define APPMANAGER_H

#include <QObject>
#include <memory>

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
    AppService *appService() const { return m_appService; }
    DataService *dataService() const { return m_dataService; }

private:
    void loadStyleSheet();

    TcpTransport *m_transport = nullptr;     // 拥有：传输层
    TcpService *m_tcpService = nullptr;      // 拥有：协议层
    TcpManager *m_tcpManager = nullptr;
    DeviceManager *m_deviceManager = nullptr;
    TaskManager *m_taskManager = nullptr;
    AppService *m_appService = nullptr;
    DataManager *m_dataManager = nullptr;    // 拥有：SQLite 连接池（DataService 编排使用）
    DataService *m_dataService = nullptr;    // 拥有：数据层业务门面
    SessionRecordBridge *m_recordBridge = nullptr;   // 拥有：会话/命中落库桥（组合根只组装）
    SignalTaskTracker *m_signalTracker = nullptr;    // 拥有：升级链（命中聚合/阈值/派发，P2.12）
    std::unique_ptr<MainWindow> m_window;
};

#endif // APPMANAGER_H