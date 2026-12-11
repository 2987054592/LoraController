#ifndef TCPMANAGER_H
#define TCPMANAGER_H

#include <QObject>

class TcpTransport;

// 网络栈门面：只负责监听/停止，不拥有 TcpTransport/TcpService。
// 设备与任务分别由 DeviceManager / DeviceService 负责。
class TcpManager : public QObject
{
    Q_OBJECT
public:
    explicit TcpManager(TcpTransport *transport, QObject *parent = nullptr);

    bool startServer(quint16 port);
    void stopServer();
    bool isRunning() const;

signals:
    void listenError(const QString &errorString);

private:
    TcpTransport *m_transport = nullptr;   // 使用，不拥有
};

#endif // TCPMANAGER_H