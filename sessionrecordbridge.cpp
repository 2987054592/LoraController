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

    // 按会话模板类型路由三张命中表。submit* 手动/升级会话的 templateType
    // 为 Unknown（beginSessionIfNeeded 语义，表设计约定 template_id=-1），
    // default 分支落 scan_data，与 task_record 表注释一致。
    RecordTableType table = RecordTableType::ScanData;
    switch (m_apps->currentTemplateType()) {
    case TemplateType::Primary: table = RecordTableType::MonitorData; break;
    case TemplateType::DMRx:    table = RecordTableType::GuardData;   break;
    default:                    table = RecordTableType::ScanData;    break;
    }
    if (m_data->recordHit(table, m_recordId, m_apps->currentTemplateId(), hit, hit.payload)) {
        ++m_hitCount;
    }
}