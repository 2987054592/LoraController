#ifndef APPMANAGER_H
#define APPMANAGER_H

#include <QObject>
#include <memory>

class TcpManager;
class DeviceManager;
class AppService;
class MainWindow;

// 应用组合根：创建/持有所有管理器与主窗口，main 只创建它。
class AppManager : public QObject
{
    Q_OBJECT
public:
    explicit AppManager(QObject *parent = nullptr);
    ~AppManager() override;

    bool start();

private:
    void loadStyleSheet();

    TcpManager *m_tcpManager = nullptr;
    DeviceManager *m_deviceManager = nullptr;
    AppService *m_appService = nullptr;
    std::unique_ptr<MainWindow> m_window;
};

#endif // APPMANAGER_H
