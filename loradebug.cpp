#include "loradebug.h"

// ChipRef 列表 → "d1/c1,d1/c5"，便于一行打印候选/弹性芯片
QString loraChipsText(const QList<ChipRef> &refs)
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
QString loraKeysText(const QSet<quint64> &keys)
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