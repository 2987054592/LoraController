#ifndef SESSIONRECORDBRIDGE_H
#define SESSIONRECORDBRIDGE_H

#include <QObject>
#include "loracommonstruct.h"

class AppService;
class DataService;

// 会话/命中落库桥：把"会话生命周期 → task_record"、"命中上报 → 三张命中表"的
// 业务规则从组合根（AppManager）收拢到本类，AppManager 回到纯组装角色。
// recordId 随会话存活：开场记录、收尾即失效——命中不会写进已结束的会话，
// 也不会被上一会话的 id 污染（替代原 DataService::lastRecordId 全局可变字段）。
class SessionRecordBridge : public QObject
{
    Q_OBJECT
public:
    explicit SessionRecordBridge(AppService *apps, DataService *data,
                                 QObject *parent = nullptr);

private:
    void onSessionStarted(qint64 sessionId, bool active);
    void onSessionEnded(qint64 sessionId, int status);
    void onHitReceived(const HitSummary &hit);

    AppService *m_apps = nullptr;    // 使用，不拥有
    DataService *m_data = nullptr;   // 使用，不拥有

    qint64 m_sessionId = 0;   // 当前活跃会话 id
    qint64 m_recordId = -1;   // 当前活跃会话对应的 task_record.id（收尾即失效）
    int m_hitCount = 0;       // 本会话累计命中数（写进 summary）
};

#endif // SESSIONRECORDBRIDGE_H
