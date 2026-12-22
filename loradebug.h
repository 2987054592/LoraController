#ifndef LORADEBUG_H
#define LORADEBUG_H

#include <QDebug>
#include <QList>
#include <QSet>
#include <QString>

#include "loracommonstruct.h"
#include "tasktypes.h"

/* ==================== 调度诊断日志总开关 ====================
 * 默认关闭（0）：所有 LORA_DBG(...) 展开为空，参数不求值、零开销。
 * 改为 1 并重新编译后，开启全部 [TASK]/[CHIPS]/[SCHED]/[UPGRADE] 打印。
 * 也可用 qmake 传入：DEFINES += LORA_TASK_DEBUG=1
 *
 * 用法：LORA_DBG("[TAG] text=" << value);
 * 注意：quint8 会被 qDebug 当字符打印，数值统一用 int(...) 强转。 */
#ifndef LORA_TASK_DEBUG
#define LORA_TASK_DEBUG 0
#endif

#if LORA_TASK_DEBUG
#  define LORA_DBG(...) qDebug() << __VA_ARGS__
#else
#  define LORA_DBG(...) do {} while (0)
#endif

// ChipRef 列表 → "d1/c1,d1/c5"，便于一行打印候选/弹性芯片
inline QString loraChipsText(const QList<ChipRef> &refs)
{
    QString s;
    for (int i = 0; i < refs.size(); ++i) {
        if (i > 0) {
            s += QLatin1Char(',');
        }
        s += QStringLiteral("d%1/c%2")
                .arg(static_cast<int>(refs.at(i).deviceId))
                .arg(static_cast<int>(refs.at(i).chip));
    }
    return s.isEmpty() ? QStringLiteral("-") : s;
}

// chipKey 集合（驻守核心）→ "d1/c1,d2/c5"
inline QString loraKeysText(const QSet<quint64> &keys)
{
    QString s;
    for (quint64 k : keys) {
        if (!s.isEmpty()) {
            s += QLatin1Char(',');
        }
        s += QStringLiteral("d%1/c%2")
                .arg(static_cast<int>(static_cast<quint8>(k >> 8)))
                .arg(static_cast<int>(static_cast<quint8>(k & 0xFF)));
    }
    return s.isEmpty() ? QStringLiteral("-") : s;
}

#endif // LORADEBUG_H
