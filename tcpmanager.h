#ifndef TCPMANAGER_H
#define TCPMANAGER_H

#include <QObject>

class TcpTransport;
class TcpService;

// 网络栈管理器：持有 TcpTransport + TcpService，只负责监听/停止。
// 设备与任务分别由 DeviceManager / DeviceService 负责。
class TcpManager : public QObject
{
    Q_OBJECT
public:
    explicit TcpManager(QObject *parent = nullptr);

    bool startServer(quint16 port);
    void stopServer();
    bool isRunning() const;

    // 仅供 AppManager 组装内部模块使用，不暴露给 UI
    TcpTransport *transport() const;
    TcpService *tcpService() const;

signals:
    void listenError(const QString &errorString);

private:
    TcpTransport *m_transport = nullptr;
    TcpService *m_tcpService = nullptr;
};

#endif // TCPMANAGER_H
