#ifndef SCANSTRUCT_H
#define SCANSTRUCT_H

#include <QtGlobal>

// 扫描结果行数据（UI/模型层），与协议载荷解耦。
struct scanStruct {
    quint32 freq_hz;            // 频率，单位 Hz
    quint8  sf;                 // SF
    qint16  level;              // 电平(dBuV)
    quint64 first_capture_time; // 首次捕获时间
    quint64 finally_capture_time;// 最后捕获时间
    quint32 capture_count;      // 捕获次数
    quint8  key_monitoring;     // 重点检测(0/1)
};

#endif // SCANSTRUCT_H
