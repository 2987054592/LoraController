#include "loracommonstruct.h"

quint64 chipKey(const ChipRef &ref) {
    return (static_cast<quint64>(ref.deviceId) << 8) | ref.chip;
}