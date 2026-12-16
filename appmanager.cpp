#include "appmanager.h"

#include "appservice.h"
#include "datamanager.h"
#include "dataservice.h"
#include "devicemanager.h"
#include "taskmanager.h"
#include "tcptransport.h"
#include "tcpservice.h"
#include "tcpmanager.h"
#include "mainwindow.h"

#include <QApplication>
#include <QDateTime>
#include <QDebug>
#include <QFile>

AppManager::AppManager(QObject *parent)
    : QObject(parent)
{
    m_transport     = new TcpTransport(this);
    m_tcpService    = new TcpService(m_transport, this);
    m_tcpManager    = new TcpManager(m_transport, this);
    m_deviceManager = new DeviceManager(m_tcpService, this);
    m_taskManager   = new TaskManager(m_deviceManager, this);
    m_appService    = new AppService(m_deviceManager, m_tcpManager,
                                     m_taskManager, this);

    // 数据层：连接池 + 业务门面（内部编排各子 Service）
    m_dataManager = new DataManager(this);
    if (!m_dataManager->initialize(4)) {
        qWarning() << "[AppManager] 数据库初始化失败，模板/命中落库不可用:"
                   << m_dataManager->sysDbPath() << m_dataManager->dataDbPath();
    }
    m_dataService = new DataService(m_dataManager, m_appService, this);

    // 落库接线：会话生命周期 → task_record；命中上报 → 三张命中表（按会话模板类型路由）。
    connect(m_appService, &AppService::sessionChanged, this,
            [this](qint64, bool active) {
                if (active) {
                    const qint64 tplId = m_appService->currentTemplateId();
                    QString tplName;
                    if (tplId > 0) {
                        TemplateInfo info;
                        if (m_dataService->loadTemplate(tplId, info)) {
                            tplName = info.name;
                        }
                    }
                    m_dataService->recordSession(tplId, tplName,
                                                 m_appService->currentTemplateType(),
                                                 QDateTime::currentMSecsSinceEpoch());
                } else {
                    m_dataService->finishSession(m_dataService->lastRecordId(),
                                                 QDateTime::currentMSecsSinceEpoch(),
                                                 0, QString());
                }
            });

    connect(m_appService, &AppService::hitReceived, this,
            [this](const HitSummary &hit) {
                const qint64 recordId = m_dataService->lastRecordId();
                if (recordId <= 0) {
                    return;   // 会话尚未落库（无 task_record 关联），丢弃
                }
                RecordTableType table = RecordTableType::ScanData;
                switch (m_appService->currentTemplateType()) {
                case TemplateType::Primary:
                    table = RecordTableType::MonitorData;
                    break;
                case TemplateType::DMRx:
                    table = RecordTableType::GuardData;
                    break;
                default:
                    table = RecordTableType::ScanData;
                    break;
                }
                m_dataService->recordHit(table, recordId,
                                         m_appService->currentTemplateId(), hit);
            });
}

AppManager::~AppManager() = default;

bool AppManager::start()
{
    loadStyleSheet();

    m_window = std::make_unique<MainWindow>(m_appService, m_dataService);
    m_window->showFullScreen();

    return m_tcpManager->startServer(23);
}

void AppManager::loadStyleSheet()
{
    QFile qssFile(":/style.qss");
    if (qssFile.open(QFile::ReadOnly | QFile::Text)) {
        qApp->setStyleSheet(QString::fromUtf8(qssFile.readAll()));
    }
}