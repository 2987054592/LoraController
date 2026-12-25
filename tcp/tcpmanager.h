#ifndef TCPMANAGER_H
#define TCPMANAGER_H

#include <QObject>

class TcpTransport;

// 网络栈门面：只负责监听/停止，不拥有 TcpTransport/TcpService。
// 设备与任务分别由 DeviceManager / DeviceService 负责。
// 阶段三（§25 T1）：TcpTransport 已在 T1-Net 线程，门面只做排队投递——
// startServer/stopServer/isRunning 一次性的低频调用，同步等待 T1 执行结果。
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