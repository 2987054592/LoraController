#include "signaltasktracker.h"

quint64 SignalTaskTracker::scanSignalKey(quint32 freqHz, int rootBwIdx, quint8 rootSf)
{
    return (static_cast<quint64>(freqHz) << 16)
         | (static_cast<quint64>(static_cast<quint8>(rootBwIdx)) << 8)
         | rootSf;
}

/* 命中帧覆盖基底参数（升级组装的公共覆盖规则，实现类不做）；
 * 调用方顺序：base = source->guardBase(templateId) → applyHit(base, hit) → 提交任务。 */
RxTaskRequest SignalTaskTracker::applyHit(RxTaskRequest base,
                                          const HitSummary &hit) const
{
    base.freqHz = hit.freqHz;
    if (hit.sf != 0) {
        base.sf = hit.sf;
    }
    if (hit.bw != 0) {
        base.bw = hit.bw;
    }
    if (hit.kind == 1) {
        if (hit.cr != 0) {
            base.cr = hit.cr;
        }
        base.ldro   = hit.ldro;
        base.crc    = hit.crc;
        base.header = hit.header;
        base.iq     = hit.iq;
    }
    if (hit.dataLen != 0) {
        base.pktLen = hit.dataLen;
    }
    return base;
}