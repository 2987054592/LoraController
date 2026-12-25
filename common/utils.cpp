#include "utils.h"
#include "globalconfig.h"

#include <QDateTime>
#include <QLayout>
#include <QStringList>
#include <QWidget>

namespace Utils {

QList<quint8> crMaskToList(quint8 crMask)
{
    QList<quint8> out;
    for (int bit = 0; bit < 4; ++bit) {
        if (crMask & (1u << bit)) {
            out.append(bitToCr(bit));
        }
    }
    return out;
}

quint8 crListToMask(const QList<quint8> &crList)
{
    quint8 mask = 0;
    for (quint8 cr : crList) {
        mask |= crToBit(cr);
    }
    return mask;
}

quint8 firstCr(quint8 crMask)
{
    const QList<quint8> list = crMaskToList(crMask);
    return list.isEmpty() ? static_cast<quint8>(GlobalConfig::kDefaultCr) : list.first();
}

QString crMaskToText(quint8 crMask)
{
    QStringList parts;
    for (quint8 cr : crMaskToList(crMask)) {
        parts << QString::number(cr);
    }
    return parts.isEmpty() ? QStringLiteral("无") : parts.join(QLatin1Char('/'));
}

QList<quint8> maskToValues(quint8 mask, const QList<quint8> &values)
{
    QList<quint8> out;
    for (int i = 0; i < values.size() && i < 8; ++i) {
        if (mask & (1u << i)) {
            out.append(values.at(i));
        }
    }
    return out;
}

quint16 boolsToMask(const QList<bool> &flags)
{
    quint16 mask = 0;
    for (int i = 0; i < flags.size() && i < 16; ++i) {
        if (flags.at(i)) {
            mask |= static_cast<quint16>(1u << i);
        }
    }
    return mask;
}

QVector<quint8> sfBitToList(quint16 sfBit)
{
    QVector<quint8> out;
    for (int n = 0; n < 7; ++n) {
        if (sfBit & (1u << n)) {
            out.append(static_cast<quint8>(n + 6));
        }
    }
    return out;
}

QString hex4(quint16 value)
{
    return QStringLiteral("0x%1").arg(value, 4, 16, QLatin1Char('0'));
}

quint16 parseSyncWord(const QString &text)
{
    QString t = text.trimmed();
    if (t.startsWith(QLatin1String("0x")) || t.startsWith(QLatin1String("0X"))) {
        t = t.mid(2);
    }
    if (t.isEmpty()) {
        return 0;
    }
    bool ok = false;
    const uint value = t.toUInt(&ok, 16);
    if (!ok || value == 0 || value > 0xFFFFu) {
        return 0;
    }
    return static_cast<quint16>(value);
}

QString networkText(quint16 syncWord, const QString &overrideName)
{
    if (!overrideName.isEmpty()) {
        return overrideName;
    }
    switch (syncWord) {
    case GlobalConfig::kPublicSyncWord:  return QStringLiteral("公网");
    case GlobalConfig::kPrivateSyncWord: return QStringLiteral("私网");
    default:                             return hex4(syncWord);
    }
}

QString bwText(quint8 bw)
{
    switch (bw) {
    case 4:  return QStringLiteral("125K");
    case 5:  return QStringLiteral("250K");
    case 6:  return QStringLiteral("500K");
    default: return QString::number(bw);
    }
}

int bwToKHz(quint8 bw)
{
    switch (bw) {
    case 4: return 125;
    case 5: return 250;
    case 6: return 500;
    default: return bw;
    }
}

QString headerText(bool header)
{
    return header ? QStringLiteral("隐式") : QStringLiteral("显式");
}

QString freqText(quint32 freqHz)
{
    return QString::number(freqHz / double(GlobalConfig::kMHz), 'f', 3)
           + QStringLiteral(" MHz");
}

QString tagText(quint16 tag)
{
    return hex4(tag);
}

QString formatTimestamp(qint64 ms, const QString &emptyText)
{
    if (ms <= 0) {
        return emptyText;
    }
    return QDateTime::fromMSecsSinceEpoch(ms).toString(GlobalConfig::timeFormat());
}

quint64 chipKey(quint8 deviceId, quint8 chip)
{
    return (static_cast<quint64>(deviceId) << 8) | chip;
}

int pageCount(int total, int pageSize)
{
    return qMax(1, (total + pageSize - 1) / pageSize);
}

void clearLayout(QLayout *layout)
{
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }
}

} // namespace Utils
