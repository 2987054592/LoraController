#ifndef LORADEBUG_H
#define LORADEBUG_H

#include "globalconfig.h"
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
#define LORA_TASK_DEBUG GlobalConfig::kTaskDebug
#endif

#if LORA_TASK_DEBUG
#  define LORA_DBG(...) qDebug() << __VA_ARGS__
#else
#  define LORA_DBG(...) do {} while (0)
#endif

// ChipRef 列表 → "d1/c1,d1/c5"，便于一行打印候选/弹性芯片
QString loraChipsText(const QList<ChipRef> &refs);

// chipKey 集合（驻守核心）→ "d1/c1,d2/c5"
QString loraKeysText(const QSet<quint64> &keys);

#endif // LORADEBUG_H