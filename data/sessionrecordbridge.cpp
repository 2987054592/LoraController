#include "sessionrecordbridge.h"

#include "appservice.h"
#include "templateservice.h"

#include <QDateTime>
#include <QDebug>
#include <QTimer>

SessionRecordBridge::SessionRecordBridge(AppService *apps, DataService *data,
                                         QObject *parent)
    : QObject(parent)
    , m_apps(apps)
    , m_data(data)
{
    Q_ASSERT(m_apps);
    Q_ASSERT(m_data);

    // 构造函数在主线程执行（T2 只在 startThreads 之后处理本对象事件），
    // 定时器随 moveToThread 搬到 T2；start() 留到 T2 内（startFlushTimer）。
    m_flushTimer = new QTimer(this);
    m_flushTimer->setInterval(120);
    connect(m_flushTimer, &QTimer::timeout, this, &SessionRecordBridge::flushPending);

    connect(m_apps, &AppService::sessionChanged, this, &SessionRecordBridge::onSessionStarted);
    connect(m_apps, &AppService::sessionEnded,   this, &SessionRecordBridge::onSessionEnded);
    connect(m_apps, &AppService::hitReceived,    this, &SessionRecordBridge::onHitReceived);
}

void SessionRecordBridge::startFlushTimer()
{
    // 组合根在 moveToThread 后跨线程投递本槽：此时执行线程即 T2，定时器归属 T2。
    if (m_flushTimer && !m_flushTimer->isActive()) {
        m_flushTimer->start();
    }
}

void SessionRecordBridge::flushPending()
{
    if (m_pending.isEmpty() || m_recordId <= 0) {
        return;   // 无攒批或会话未落库，无事可做
    }

    // Qt 容器隐式共享，拷贝即 O(1)；清空本缓冲待新命中继续攒。
    const QList<PendingHit> batch = m_pending;
    m_pending.clear();

    // T2 线程直调 DataService（跨线程直调函数，锚定 §22.3 已豁免的既有先例）：
    // 批量走单连接单事务，把 N 次提交压成 1 次。
    const int ok = m_data->batchRecordHits(m_recordId, batch);
    m_hitCount += ok;
    if (ok != batch.size()) {
        qWarning() << "[SessionRecordBridge] 批量落库未全成功:"
                   << ok << "/" << batch.size();
    }
}

void SessionRecordBridge::onSessionStarted(qint64 sessionId, bool active,
                                           qint64 templateId, int templateType,
                                           const QString &templateName)
{
    if (!active) {
        return;   // 结束统一走 sessionEnded（携带状态），此处只处理开场
    }

    // 上一会话的攒批理论上已被收尾 flush 干净；为防会话切换竞态再兜底一次
    flushPending();

    m_sessionId = sessionId;
    m_hitCount = 0;
    m_templateId = templateId;
    m_templateType = templateType;
    m_templateName = templateName;

    m_recordId = m_data->recordSession(m_templateId, m_templateName,
                                       static_cast<TemplateType>(m_templateType),
                                       QDateTime::currentMSecsSinceEpoch());
}

void SessionRecordBridge::onSessionEnded(qint64 sessionId, int status)
{
    if (sessionId != m_sessionId || m_recordId <= 0) {
        return;   // 非当前会话或从未落库，直接忽略
    }

    flushPending();   // 先把攒批写干净，再收官 task_record

    const QString summary = QStringLiteral("命中 %1 次").arg(m_hitCount);
    m_data->finishSession(m_recordId, QDateTime::currentMSecsSinceEpoch(), status, summary);

    // 关键：收尾即失效。Stopping 期间迟到的尾巴命中不会再写进已结束的会话，
    // 下一会话也不会继承旧 id（旧实现 m_lastRecordId 从不复位）。
    m_recordId = -1;
    m_sessionId = 0;
}

void SessionRecordBridge::onHitReceived(const HitSummary &hit)
{
    if (m_recordId <= 0) {
        return;   // 会话未落库或已结束：不归属任何会话
    }

    // CR 探测命中照落库（对齐 New APQLoraUtils.cpp:537 "四次 CR 探测也需要保留在
    // 重点监测原始记录中；仅在后续的参数/控守提升路径中把它们排除"）：降格为
    // kind=2 —— 主表只刷 last_capture_time、不覆盖参数快照（等效 New 排除
    // paramSingleUpdateHelper:843 / monitorParamUpdateHelper:804），明细照插，
    // 历史页显示"CAD 疑似"可区分；升级计数已在 SignalTaskTracker 排除 isCrProbe。
    HitSummary stored = hit;
    if (hit.isCrProbe) {
        stored.kind = 2;
    }

    // 按命中帧 phase 路由三张命中表（1=SCAN 2=MONITOR 3=GUARD）——
    // 逐条命中的真实来源，与当前会话类型解耦：手动 submitMonitorScan（会话类型
    // Unknown）产生的 MONITOR 命中也能正确落 primary_monitor_data，不再错落 scan_data。
    PendingHit ph;
    switch (hit.phase) {
    case 2:  ph.table = RecordTableType::MonitorData; break;
    case 3:  ph.table = RecordTableType::GuardData;   break;
    case 1:
    default: ph.table = RecordTableType::ScanData;    break;
    }
    ph.hit = stored;
    ph.payload = stored.payload;
    ph.capturedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_pending.append(ph);

    // 攒批上限触发强制 flush，防止缓存失控；常规频率交给定时器（120ms）。
    if (m_pending.size() >= kBatchMax) {
        flushPending();
    }
}