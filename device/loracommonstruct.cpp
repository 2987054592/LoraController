#include "utils.h"
#include "loracommonstruct.h"

quint64 chipKey(const ChipRef &ref) {
    return Utils::chipKey(ref.deviceId, ref.chip);
}