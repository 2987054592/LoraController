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
inline constexpr int   kDialogDimAlpha     = 150;   // 弹窗景深遮罩透明度（0~255）

// ===== 调试开关（对应原 loradebug.h LORA_TASK_DEBUG）=====
inline constexpr int kTaskDebug = 1;

// ===== 主题颜色 RGB（style.qss 中的 {{XXX}} 占位符由此注入）=====
// 颜色数值只在此处定义，qss 只写样式规则，改配色不需要动两张文件。
struct Rgb {
    int r, g, b;
};
inline constexpr Rgb kThemeBackground { 16, 30, 67 };   // 主色调（背景色）
inline constexpr Rgb kColorBlack      { 0, 0, 0 };      // 输入框 / 模板滚动区 / 预设模板管理按钮
inline constexpr Rgb kColorWhite      { 255, 255, 255 };// 文字
inline constexpr Rgb kButtonBlue      { 32, 102, 214 }; // 按钮蓝底
inline constexpr Rgb kButtonBlueHover { 48, 122, 232 }; // 按钮悬停
inline constexpr Rgb kButtonGray      { 110, 110, 110 };// 灰底（导航 / tab / 编辑按钮）
inline constexpr Rgb kButtonRed       { 200, 40, 40 };  // 红底（删除 / 停止按钮）
inline constexpr Rgb kBorderLight     { 180, 180, 180 };// 浅灰边框（预设模板管理按钮）
inline constexpr Rgb kTableHeaderBg   { 10, 21, 43 };   // 表头底色
inline constexpr Rgb kTableGrid       { 30, 43, 78 };   // 表格数据行间线
inline constexpr Rgb kTableSelectedBg { 80, 81, 89 };   // 表格当前选中行底色
inline constexpr int  kButtonRadiusPx = 10;             // 所有按钮圆角

inline QString rgb(const Rgb &c)
{
    return QStringLiteral("rgb(%1, %2, %3)").arg(c.r).arg(c.g).arg(c.b);
}

inline QString themeStyleSheet(const QString &qss)
{
    QString out = qss;
    out.replace(QStringLiteral("{{THEME_BG}}"),      rgb(kThemeBackground));
    out.replace(QStringLiteral("{{BLACK}}"),         rgb(kColorBlack));
    out.replace(QStringLiteral("{{WHITE}}"),         rgb(kColorWhite));
    out.replace(QStringLiteral("{{BUTTON_BLUE}}"),   rgb(kButtonBlue));
    out.replace(QStringLiteral("{{BUTTON_HOVER}}"),  rgb(kButtonBlueHover));
    out.replace(QStringLiteral("{{BUTTON_GRAY}}"),   rgb(kButtonGray));
    out.replace(QStringLiteral("{{BUTTON_RED}}"),    rgb(kButtonRed));
    out.replace(QStringLiteral("{{BORDER_LIGHT}}"),  rgb(kBorderLight));
    out.replace(QStringLiteral("{{TABLE_HEADER_BG}}"), rgb(kTableHeaderBg));
    out.replace(QStringLiteral("{{TABLE_GRID}}"),    rgb(kTableGrid));
    out.replace(QStringLiteral("{{TABLE_SELECTED_BG}}"), rgb(kTableSelectedBg));
    out.replace(QStringLiteral("{{BUTTON_RADIUS}}"),
                QString::number(kButtonRadiusPx) + QStringLiteral("px"));
    return out;
}

} // namespace GlobalConfig

#endif // GLOBALCONFIG_H
