#include "tcpmanager.h"
#include "tcptransport.h"

#include <QMetaObject>

TcpManager::TcpManager(TcpTransport *transport, QObject *parent)
    : QObject(parent)
    , m_transport(transport)
{
    Q_ASSERT(m_transport);

    connect(m_transport, &TcpTransport::listenError,
            this, &TcpManager::listenError);
}

bool TcpManager::startServer(quint16 port)
{
    // 阶段三（§25 T1）：TcpTransport 位于 T1-Net 线程，监听动作排队投递到 T1 执行。
    // 启动期一次性低频调用，Blocking 等 T1 执行完再返回真值（main 启动判定依赖）。
    bool ok = false;
    QMetaObject::invokeMethod(m_transport,
        [this, port, &ok]() { ok = m_transport->startListen(port); },
        Qt::BlockingQueuedConnection);
    return ok;
}

void TcpManager::stopServer()
{
    // 同上排队投递。若 T1 已停（stopThreads 内已用同步段），此处仅保证正常退出路径未被调用。
    QMetaObject::invokeMethod(m_transport,
        [this]() { m_transport->stopListen(); },
        Qt::BlockingQueuedConnection);
}

bool TcpManager::isRunning() const
{
    // 跨线程读 QTcpServer 状态不安全，经 T1 事件循环排队读回。
    // 当前全项目无调用者（保留门面），仅作语义完整的读接口。
    bool running = false;
    QMetaObject::invokeMethod(m_transport,
        [this, &running]() { running = m_transport->isListening(); },
        Qt::BlockingQueuedConnection);
    return running;
}