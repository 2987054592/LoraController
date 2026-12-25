#ifndef SESSIONRECORDBRIDGE_H
#define SESSIONRECORDBRIDGE_H

#include <QObject>
#include "loracommonstruct.h"
#include "dataservice.h"

class AppService;
class QTimer;

// 会话/命中落库桥：把"会话生命周期 → task_record"、"命中上报 → 三张命中表"的
// 业务规则从组合根（AppManager）收拢到本类，AppManager 回到纯组装角色。
// recordId 随会话存活：开场记录、收尾即失效——命中不会写进已结束的会话，
// 也不会被上一会话的 id 污染（替代原 DataService::lastRecordId 全局可变字段）。
//
// T2 落库单写者（§24）：
//   - 本对象被 AppManager 搬到 T2 线程，会话/命中全部在 T2 事件循环处理；
//   - 命中不再逐条开事务，先进 m_pending 缓冲，由 flush 攒批一次性提交
//     （120ms 定时 / 阈值 / 会话收尾 / 退出兜底 四个触发点）；
//   - 开场模板信息由 sessionChanged 信号直接携带，不再反向读 AppService/TaskManager。
class SessionRecordBridge : public QObject
{
    Q_OBJECT
public:
    explicit SessionRecordBridge(AppService *apps, DataService *data,
                                 QObject *parent = nullptr);

public slots:
    void startFlushTimer();   // 搬到 T2 后由组合根跨线程投递调用，保证定时器线程归属 T2
    void flushPending();      // 攒批落库：定时器 / 阈值 / 收尾 / 退出前兜底共用

private:
    void onSessionStarted(qint64 sessionId, bool active,
                          qint64 templateId, int templateType,
                          const QString &templateName);
    void onSessionEnded(qint64 sessionId, int status);
    void onHitReceived(const HitSummary &hit);

    AppService *m_apps = nullptr;    // 使用，不拥有（仅收信号）
    DataService *m_data = nullptr;   // 使用，不拥有
    QTimer *m_flushTimer = nullptr;  // T2 内攒批定时器（随本对象搬线程）

    qint64 m_sessionId = 0;   // 当前活跃会话 id
    qint64 m_recordId = -1;   // 当前活跃会话对应的 task_record.id（收尾即失效）
    int m_hitCount = 0;       // 本会话累计落库命中数（写进 summary）

    // 当前会话模板信息（sessionChanged 信号携带，替代逐个反向读）
    qint64 m_templateId = 0;
    int m_templateType = 0;
    QString m_templateName;

    QList<PendingHit> m_pending;      // 攒批缓冲（T2 单写者）
    static constexpr int kBatchMax = 96;   // 攒批上限：到达即强制 flush
};

#endif // SESSIONRECORDBRIDGE_H