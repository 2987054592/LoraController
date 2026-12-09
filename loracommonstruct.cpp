#include "loracommonstruct.h"

bool operator<(const loraDeviceStruct &a, const loraDeviceStruct &b) {
    return a.id < b.id;
}