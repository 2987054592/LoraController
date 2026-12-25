#include "itaskparamsource.h"

RxTaskRequest applyHit(RxTaskRequest base, const HitSummary &hit) {
    base.freqHz = hit.freqHz;
    if (hit.sf != 0) base.sf = hit.sf;
    if (hit.bw != 0) base.bw = hit.bw;
    if (hit.kind == 1) {
        if (hit.cr != 0) base.cr = hit.cr;
        base.ldro   = hit.ldro;
        base.crc    = hit.crc;
        base.header = hit.header;
        base.iq     = hit.iq;
    }
    if (hit.dataLen != 0) base.pktLen = hit.dataLen;
    return base;
}