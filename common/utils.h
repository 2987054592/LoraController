#ifndef UTILS_H
#define UTILS_H

#include <QtGlobal>
#include <QList>
#include <QString>
#include <QVector>

class QLayout;

// 项目内重复工具函数集中处：位图互转、展示格式化、键值与分页。
// 纯函数，不依赖 UI 生成头（ui_*.h）或业务 Service，便于任意层调用。
namespace Utils {

// ===== CR 位图互转：bit0=CR1 … bit3=CR4 =====
inline constexpr quint8 crToBit(quint8 cr)
{
    return (cr >= 1 && cr <= 4) ? static_cast<quint8>(1u << (cr - 1)) : 0;
}
inline constexpr quint8 bitToCr(int bit)
{
    return (bit >= 0 && bit < 4) ? static_cast<quint8>(bit + 1) : 0;
}
QList<quint8> crMaskToList(quint8 crMask);           // 位图 → {1,2,3,4} 子集
quint8 crListToMask(const QList<quint8> &crList);    // 值列表 → 位图
quint8 firstCr(quint8 crMask);                       // 最低位 CR 值，空返 1
QString crMaskToText(quint8 crMask);                 // "1/2/3/4"，空返 "无"

// ===== 通用位图 ↔ 值列表 =====
QList<quint8> maskToValues(quint8 mask, const QList<quint8> &values);
quint16 boolsToMask(const QList<bool> &flags);       // bit i = flags[i]
QVector<quint8> sfBitToList(quint16 sfBit);          // bit0=SF6 … bit6=SF12

// ===== 展示格式化 =====
QString hex4(quint16 value);                         // "0x3444"
quint16 parseSyncWord(const QString &text);          // "0x3444"/"3444"，非法返 0
QString networkText(quint16 syncWord,
                    const QString &overrideName = QString()); // 公网/私网/hex4
QString bwText(quint8 bw);                           // 4=125K 5=250K 6=500K
int bwToKHz(quint8 bw);                              // 4=125  5=250  6=500
QString headerText(bool header);                     // 1=隐式 0=显式
QString freqText(quint32 freqHz);                    // "433.000 MHz"
QString tagText(quint16 tag);                        // hex4
QString formatTimestamp(qint64 ms,
                        const QString &emptyText = QString()); // yyyy-MM-dd HH:mm:ss

// ===== 键值与分页 =====
quint64 chipKey(quint8 deviceId, quint8 chip);       // (deviceId << 8) | chip
int pageCount(int total, int pageSize);              // qMax(1, ceil(total / pageSize))

// ===== 布局 =====
void clearLayout(QLayout *layout);

} // namespace Utils

#endif // UTILS_H
