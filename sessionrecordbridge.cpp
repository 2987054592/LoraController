#include "sessionrecordbridge.h"

#include "appservice.h"
#include "dataservice.h"
#include "templateservice.h"

#include <QDateTime>

SessionRecordBridge::SessionRecordBridge(AppService *apps, DataService *data,
                                         QObject *parent)
    : QObject(parent)
    , m_apps(apps)
    , m_data(data)
{
    Q_ASSERT(m_apps);
    Q_ASSERT(m_data);

    connect(m_apps, &AppService::sessionChanged, this, &SessionRecordBridge::onSessionStarted);
    connect(m_apps, &AppService::sessionEnded,   this, &SessionRecordBridge::onSessionEnded);
    connect(m_apps, &AppService::hitReceived,    this, &SessionRecordBridge::onHitReceived);
}

void SessionRecordBridge::onSessionStarted(qint64 sessionId, bool active)
{
    if (!active) {
        return;   // 结束统一走 sessionEnded（携带状态），此处只处理开场
    }

    m_sessionId = sessionId;
    m_hitCount = 0;

    const qint64 tplId = m_apps->currentTemplateId();
    QString tplName;
    if (tplId > 0) {
        TemplateInfo info;
        if (m_data->loadTemplate(tplId, info)) {
            tplName = info.name;
        }
    }
    m_recordId = m_data->recordSession(tplId, tplName,
                                       m_apps->currentTemplateType(),
                                       QDateTime::currentMSecsSinceEpoch());
}

void SessionRecordBridge::onSessionEnded(qint64 sessionId, int status)
{
    if (sessionId != m_sessionId || m_recordId <= 0) {
        return;   // 非当前会话或从未落库，直接忽略
    }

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
    RecordTableType table = RecordTableType::ScanData;
    switch (hit.phase) {
    case 2:  table = RecordTableType::MonitorData; break;
    case 3:  table = RecordTableType::GuardData;   break;
    case 1:
    default: table = RecordTableType::ScanData;    break;
    }
    if (m_data->recordHit(table, m_recordId, stored, stored.payload)) {
        ++m_hitCount;
    }
}