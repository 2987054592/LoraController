#ifndef LORACOMMONSTRUCT_H
#define LORACOMMONSTRUCT_H
#include <qglobal.h>
struct LoraCommonStruct{
    quint16 hz; //频率
    quint16 sf; //SF
    qint16 level; //电平(dBuV)
    quint64 first_capture_time; //首次捕获时间
    quint64 finally_capture_time; //最后捕获时间
    quint32 capture_count; //捕获次数
    quint8 key_monitoring; //重点检测(0/1)
};

#endif // LORACOMMONSTRUCT_H
