#include "signaltasktracker.h"

quint64 scanSignalKey(quint32 freqHz, int rootBwIdx, quint8 rootSf)
{
    return (static_cast<quint64>(freqHz) << 16)
         | (static_cast<quint64>(static_cast<quint8>(rootBwIdx)) << 8)
         | rootSf;
}