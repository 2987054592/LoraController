#ifndef LORASERVICE_H
#define LORASERVICE_H

#include <QObject>
#include <QByteArray>
#include <QSet>
#include <QMap>
#include <QDateTime>
#include <functional>
#include <cstring>

#include "loracommonstruct.h"
#include "lorapayload.h"
#include "tcptransport.h"

// 协议层：组帧/拆帧 + 会话能力(监听/设备管理/握手换绑)
// 单向持有底层 TcpTransport；manager 与 UI 都不直接碰 transport
class LoraService : public QObject
{
    Q_OBJECT
private:
    // 一次性拆帧产物: 路由看 type/seq, 消费看 payload。
    // 约束: payload 指针仅在当前调用栈内有效, 消费必须立即 memcpy, 不可缓存
    struct PendingFrame {
        ap_lora_packet_type_t type;
        quint16  seq;
        uint8_t  isOk;
        uint8_t  mcuId;
        uint8_t  errorCode;
        const void *payload;
        int      payloadLen;
    };

public:
    explicit LoraService(QObject *parent = nullptr);

    // ---- 会话能力（转发给 transport，上层不需要知道传输细节）----
    bool startListen(quint16 port);
    void stopListen();
    bool isListening() const;
    int  clientCount() const;
    QList<loraDeviceStruct> devices() const;

    // 通用发送薄壳：模板留 .h，真正组帧逻辑在 cpp 的 sendPacket
    // 只用于不需要 ACK 的裸发送；有应答的命令走 sendQuery / startChannelTask
    template<typename T>
    bool sendData(const loraDeviceStruct &device, const Request<T> &r)
    {
        const quint16 seq = allocSeq();
        if (seq == 0) {
            return false;
        }
        return sendPacket(device, r.type, &r.data, static_cast<int>(sizeof(T)), seq);
    }

    // 主动查询设备信息：只查询资料，不绑定设备 ID。
    bool queryDeviceInfo(const loraDeviceStruct &device,
                         std::function<void(const Result<loraDeviceInfo> &)> cb = nullptr);

    // 启动一条芯片任务：分配 seq、记录芯片运行态、登记 ACK、发送。
    // 前提：固件保证同 seq 的 ACK 先于本任务任何上报。
    template<typename RspT>
    bool startChannelTask(const loraDeviceStruct &device, quint8 chip,
                          ap_lora_packet_type_t reqType,
                          const void *payload, int payloadLen,
                          std::function<void(const Result<RspT> &)> onAck = nullptr)
    {
        const quint16 seq = allocSeq();
        if (seq == 0) {
            return false;
        }

        const quint32 ck = chipKey(device.id, chip);

        // 同芯片新任务：固件会抢占旧任务，且旧任务不补 TASK_FINISHED
        auto old = m_chipStates.find(ck);
        if (old != m_chipStates.end() && old->running) {
            m_pendingResultCbs.remove(seqKey(device.id, old->activeSeq));
            emit chipTaskAborted(device, chip,
                                 static_cast<int>(old->reqType), 1);
        }

        // 先写芯片状态，再发：即使第一帧命中紧跟着 ACK 到达也能归属
        ChipRuntime rt;
        rt.running = true;
        rt.activeSeq = seq;
        rt.reqType = reqType;
        rt.startedAtMs = QDateTime::currentMSecsSinceEpoch();
        m_chipStates.insert(ck, rt);

        // ACK：一次性回调，按 (device, seq) 认领
        m_pendingResultCbs.insert(seqKey(device.id, seq), PendingEntry{
            device,
            [this, device, chip, reqType, seq, ck, onAck](const PendingFrame &frame) {
                Result<RspT> res;
                if (!decodeResult(frame, &res)) {
                    res = Result<RspT>{};
                }

                emit chipTaskAck(device, chip, static_cast<int>(reqType),
                                 res.isOk != 0, res.errorCode);

                if (!res.isOk) {
                    auto it = m_chipStates.find(ck);
                    if (it != m_chipStates.end() && it->activeSeq == seq) {
                        m_chipStates.erase(it);
                    }
                    emit chipTaskAborted(device, chip,
                                         static_cast<int>(reqType), res.errorCode);
                }

                if (onAck) {
                    onAck(res);
                }
            }
        });

        if (!sendPacket(device, reqType, payload, payloadLen, seq)) {
            m_pendingResultCbs.remove(seqKey(device.id, seq));
            m_chipStates.remove(ck);
            return false;
        }

        emit chipTaskStarted(device, chip, static_cast<int>(reqType));
        return true;
    }

    // 停止某颗芯片的任务（STOP 的 seq 与任务 seq 无关）
    bool stopChip(const loraDeviceStruct &device, quint8 chip);

    // ---- 通用命令通道（查询类使用）----
    // 应答到达 → 闭包按 T 解码成 Result<T> → 回调（一次性）
    template<typename T>
    bool sendQuery(const loraDeviceStruct &device,
                   ap_lora_packet_type_t reqType,
                   const void *payload, int payloadLen,
                   std::function<void(const Result<T> &)> cb)
    {
        const quint16 seq = allocSeq();
        if (seq == 0) {
            return false;
        }

        if (cb) {
            m_pendingResultCbs.insert(seqKey(device.id, seq), PendingEntry{
                device,
                [this, cb](const PendingFrame &frame) {
                    Result<T> res;
                    if (!decodeResult(frame, &res)) {
                        res = Result<T>{};
                    }
                    if (cb) {
                        cb(res);
                    }
                }
            });
        }

        return sendPacket(device, reqType, payload, payloadLen, seq);
    }

    // 从已拆好的 PendingFrame 中 memcpy 出 Result<T>
    template<typename T>
    bool decodeResult(const PendingFrame &frame, Result<T> *out)
    {
        out->type      = frame.type;
        out->isOk      = frame.isOk;
        out->mcuId     = frame.mcuId;
        out->errorCode = frame.errorCode;
        if (frame.payloadLen < static_cast<int>(sizeof(T))) {
            return false;
        }
        memcpy(&out->data, frame.payload, sizeof(T));
        return true;
    }

signals:
    // 面向外部的会话事件（与 transport 一一对应，方便 UI 呈现）
    void clientConnected(const loraDeviceStruct &device);
    void clientDisconnected(const loraDeviceStruct &device);
    void listenError(const QString &errorString);
    // 设备信息资料（主动查询 / 自动握手应答解析结果）
    void deviceInfoReceived(const loraDeviceStruct &device, const loraDeviceInfo &info);
    // 自动握手绑定完成（刚连接设备换绑成真实 MCU ID 成功）
    void deviceBound(const loraDeviceStruct &oldDev, const loraDeviceStruct &newDev);
    // 业务数据帧（不含握手帧、ACK、命中/结束等已消费帧）
    void dataArrived(const loraDeviceStruct &device, const QByteArray &raw);

    // ---- 芯片级任务事件 ----
    void chipTaskStarted(const loraDeviceStruct &device, quint8 chip, int reqType);
    void chipTaskAck(const loraDeviceStruct &device, quint8 chip, int reqType,
                     bool ok, int errorCode);
    void chipHit(const loraDeviceStruct &device, quint8 chip,
                 const lora_ap_hit_t &hit);
    void chipTaskFinished(const loraDeviceStruct &device, quint8 chip,
                          const lora_ap_stat_t &stat);
    void chipTaskAborted(const loraDeviceStruct &device, quint8 chip,
                         int reqType, int errorCode);

private slots:
    // 握手第一步：设备上线 → 广播上线事件 + 主动下发带绑定的设备信息查询
    void onClientConnected(const loraDeviceStruct &device);
    // 设备断开：清理待绑定状态、挂起回调、芯片运行态后转发断开事件
    void onClientDisconnected(const loraDeviceStruct &device);
    // 统一收包入口：ACK → 任务上报 → 普通 handler / 透传
    void onDataReceived(const loraDeviceStruct &device, const QByteArray &raw);

private:
    // 挂起回调：只服务 ACK；按 (device, seq) 认领，一次性
    using PendingResultHandler = std::function<void(const PendingFrame &)>;
    struct PendingEntry {
        loraDeviceStruct device;      // 断线时按设备清理
        PendingResultHandler handler;
    };

    // 每芯片协议运行态：命中/结束/TX 超时靠 activeSeq 归属
    struct ChipRuntime {
        bool running = false;
        quint16 activeSeq = 0;
        ap_lora_packet_type_t reqType = AP_PACKET_UNKNOWN;
        qint64 startedAtMs = 0;
    };

    QMap<quint32, PendingEntry> m_pendingResultCbs;   // (deviceId<<16)|seq → ACK
    QMap<quint32, ChipRuntime> m_chipStates;          // (deviceId<<8)|chip → 运行态
    quint16 m_nextSeq = 0;                            // 请求序号分配器(从1开始, 0保留)

    static quint32 seqKey(quint8 deviceId, quint16 seq);
    static quint32 chipKey(quint8 deviceId, quint8 chip);
    quint16 allocSeq();
    bool isSeqInUse(quint16 seq) const;
    // 应答到达时按 (device, seq) 认领：命中 → 触发并移除(一次性) → true
    bool consumePendingCallback(quint32 key, const PendingFrame &frame);

    // 应答处理函数：消费一帧指定 type 的应答
    using RspHandler = std::function<bool(const loraDeviceStruct &, const PendingFrame &)>;
    void registerHandler(ap_lora_packet_type_t type, RspHandler handler);

    // ---- 各应答的具体处理器 ----
    bool handleDevInfoRsp(const loraDeviceStruct &device, const PendingFrame &frame);

    // 组帧主干：AP_HEADER + payload，非模板逻辑在 cpp（payload 可空）
    bool sendPacket(const loraDeviceStruct &device, ap_lora_packet_type_t type,
                    const void *payload, int payloadLen, quint16 seq);

    // 拆帧主干：魔数校验 + 剥 AP_HEADER + ap_result_t, 一次性产出 PendingFrame
    bool parseFrame(const QByteArray &raw, PendingFrame *frame);

    TcpTransport *m_transport = nullptr;              // 持有的底层传输
    QSet<quint8> m_bindPending;                        // 待绑定设备(刚连接自动握手)
    QMap<ap_lora_packet_type_t, RspHandler> m_handlers;  // type → 应答处理器注册表
};

#endif // LORASERVICE_H
