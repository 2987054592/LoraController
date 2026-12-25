#ifndef GLOBALCONFIG_H
#define GLOBALCONFIG_H

#include <QtGlobal>
#include <QString>

// 散落在各模块中的全局配置集中在此（仅头文件，C++17 inline constexpr / inline 函数）。
// 注意：只放"多处共用"的配置；与 MCU 结构严格对齐的协议宏仍留在 device/lorapayload.h，
// 帧头/魔数留在 tcp/tcpservice.cpp，避免形成两个真源。
namespace GlobalConfig {

// ===== 同步字（公网/私网惯例）=====
inline constexpr quint16 kPublicSyncWord  = 0x3444;
inline constexpr quint16 kPrivateSyncWord = 0x1424;
inline constexpr quint16 kDefaultSyncWord = kPublicSyncWord;

// ===== 单位换算 =====
inline constexpr quint32 kMHz = 1000000u;
inline constexpr quint32 kKHz = 1000u;

// ===== 默认射频参数 =====
inline constexpr quint8  kDefaultChip        = 1;
inline constexpr quint8  kDefaultBw          = 0x04;   // 125K
inline constexpr quint8  kDefaultSf          = 8;
inline constexpr quint8  kDefaultCr          = 1;
inline constexpr quint8  kAllCrMask          = 0x0F;   // bit0=CR1 … bit3=CR4
inline constexpr int     kCrMin              = 1;
inline constexpr int     kCrMax              = 4;
inline constexpr quint8  kMaxPayloadLen      = 255;
inline constexpr quint32 kDefaultFreqStartHz = 433000000u;
inline constexpr quint32 kDefaultFreqStopHz  = 434000000u;
inline constexpr quint32 kDefaultFreqStepHz  = 100000u;

// ===== 分页 =====
inline constexpr int kDefaultPageSize = 10;

// ===== 时间格式 =====
inline const QString &timeFormat()
{
    static const QString s = QStringLiteral("yyyy-MM-dd HH:mm:ss");
    return s;
}

// ===== 数据库 / 资源路径 =====
inline QString dbDirName()      { return QStringLiteral("db"); }
inline QString sysDbFileName()  { return QStringLiteral("loraSystem.db"); }
inline QString dataDbFileName() { return QStringLiteral("loraData.db"); }
inline QString styleSheetPath() { return QStringLiteral(":/style.qss"); }
inline constexpr int kDbPoolSizePerRole = 4;
inline constexpr int kDbBusyTimeoutMs   = 5000;

// ===== 线程名 =====
inline QString realtimeThreadName() { return QStringLiteral("T4-Realtime"); }
inline QString dbWriterThreadName() { return QStringLiteral("T2-DbWriter"); }
inline QString netThreadName()      { return QStringLiteral("T1-Net"); }

// ===== 弹窗尺寸比例 =====
inline constexpr qreal kDialogRatioSmall   = 0.4;
inline constexpr qreal kDialogRatioDefault = 0.8;
inline constexpr qreal kDialogRatioLarge   = 0.9;
inline constexpr qreal kDialogRatioFull    = 1.0;

// ===== 调试开关（对应原 loradebug.h LORA_TASK_DEBUG）=====
inline constexpr int kTaskDebug = 1;

} // namespace GlobalConfig

#endif // GLOBALCONFIG_H
