#ifndef LORADEVICE_H
#define LORADEVICE_H

#include <QObject>
#include <QMap>
#include <QDateTime>
#include <QList>
#include <functional>

#include "loracommonstruct.h"

// 一台 MCU 设备：身份 + 每芯片运行态 + 在途请求表。
// 芯片是设备内部的纯结构体；设备只做状态维护，不发送任何帧。
// 发送与用例编排由 DeviceService 负责。
class LoraDevice : public QObject
{
    Q_OBJECT
public:
    explicit LoraDevice(ConnectionId connId, QObject *parent = nullptr);

    ConnectionId connectionId() const { return m_connId; }
    DeviceId deviceId() const { return m_deviceId; }
    bool isBound() const { return m_deviceId != 0; }
    const loraDeviceInfo &info() const { return m_info; }
    // 芯片清单以 CH_STATUS 实时回填为准（固件逻辑芯片号，0~3），
    // 上线未回填时为空——不再使用 LORA_CHIP_COUNT 静态默认值。
    int chipCount() const { return m_chipIds.size(); }
    const QList<quint8> &chipIds() const { return m_chipIds; }

    void setInfo(const loraDeviceInfo &info);
    void setChipIds(const QList<quint8> &ids) { m_chipIds = ids; }

    // ---- 状态维护（由 DeviceService 调用，不涉及发送）----
    quint16 allocateSeq();
    void addPending(quint16 seq, std::function<void(const LoraMessage &)> handler);
    void removePending(quint16 seq);

    // 芯片任务状态：抢占旧任务 + 写芯片运行态
    void beginTask(quint8 chip, quint16 seq, ap_lora_packet_type_t type);
    // 发送失败回滚
    void rollbackTask(quint8 chip, quint16 seq);
    // 停止请求状态：登记清芯片/发信号的回调
    void beginStop(quint8 chip, quint16 seq, ap_lora_packet_type_t type);

    // ---- 上报入口（由 DeviceManager 调用）----
    bool onAck(const LoraMessage &msg);
    void onHit(quint16 seq, const lora_ap_hit_t &hit);
    void onTaskFinished(quint16 seq, const lora_ap_stat_t &stat);
    void onTxTimeout(quint16 seq, const lora_ap_tx_stat_t &stat);
    void abortAll(const QString &reason);

    // ACK 超时清扫：设备"在线但不响应"时 pending 只靠 onAck 清理会永久占用 seq
    // （queryDeviceInfo 回调永不触发、seq 逐渐耗尽）。由 DeviceManager 定时驱动。
    void sweepPendingTimeouts(qint64 nowMs, qint64 timeoutMs);

signals:
    void bound(DeviceId id);
    void infoChanged();
    void chipHit(DeviceId id, quint8 chip, const lora_ap_hit_t &hit);
    void chipTaskFinished(DeviceId id, quint8 chip, const lora_ap_stat_t &stat);
    void chipTaskAborted(DeviceId id, quint8 chip, int reqType, int errorCode);

private:
    // 芯片运行态：设备的一部分，纯结构体
    struct ChipRuntime {
        bool running = false;
        quint16 activeSeq = 0;
        ap_lora_packet_type_t reqType = AP_PACKET_UNKNOWN;
        qint64 startedAtMs = 0;
    };

    struct PendingAck {
        std::function<void(const LoraMessage &)> handler;
        qint64 createdAtMs = 0;
    };

    bool isSeqInUse(quint16 seq) const;

    ConnectionId m_connId = 0;
    DeviceId m_deviceId = 0;
    loraDeviceInfo m_info {};
    QList<quint8> m_chipIds;              // 固件逻辑芯片号清单（CH_STATUS 实时回填）

    QMap<quint8, ChipRuntime> m_chips;    // 芯片运行态
    QMap<quint16, PendingAck> m_pending;  // 在途请求表
    quint16 m_nextSeq = 0;
};

#endif // LORADEVICE_H
