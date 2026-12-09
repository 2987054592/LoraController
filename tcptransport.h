#ifndef TCPTRANSPORT_H
#define TCPTRANSPORT_H

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QMap>

#include "loracommonstruct.h"

// 底层传输层：QTcpServer + socket 连接管理 + 原始字节收发
// 只搬字节，不碰帧格式、不接触业务协议，无上层依赖
class TcpTransport : public QObject
{
    Q_OBJECT
public:
    explicit TcpTransport(QObject *parent = nullptr);

    bool startListen(quint16 port);
    void stopListen();
    bool isListening() const;
    int  clientCount() const;
    // 当前在线设备列表（只读，供上层枚举设备后发命令）
    QList<loraDeviceStruct> devices() const;

    // 原始发送：帧由上层 LoraService 组好，这里只负责写 socket
    bool sendRaw(const loraDeviceStruct &device, const QByteArray &frame);

    void closeClient(const loraDeviceStruct &device);
    void closeAllClients();

    // 握手换绑：把设备的映射 key 从临时编号换成上报的真实 MCU ID
    // 新 ID 已被占用时返回 false（设备身份冲突），不破坏原映射
    bool rebindDevice(const loraDeviceStruct &oldDev, const loraDeviceStruct &newDev);

signals:
    void clientConnected(const loraDeviceStruct &device);
    void clientDisconnected(const loraDeviceStruct &device);
    void dataReceived(const loraDeviceStruct &device, const QByteArray &data);
    void listenError(const QString &errorString);
    // 设备身份绑定完成（握手换绑成功），带旧临时身份与新真实身份
    void deviceRebound(const loraDeviceStruct &oldDev, const loraDeviceStruct &newDev);

private slots:
    void onNewConnection();
    void onClientDisconnect();
    void onClientReadyRead();

private:
    // 取当前未被占用的最小临时编号，防止与换绑后的真实 ID 冲突
    quint8 allocTempId() const;
    QTcpServer *m_server = nullptr;
    QMap<loraDeviceStruct, QTcpSocket *> m_clients;   // 设备 -> 对应连接
};

// 全局单例：唯一 socket 资源持有者
TcpTransport *TcpTransportInstance();

#endif // TCPTRANSPORT_H