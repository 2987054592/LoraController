#include "appmanager.h"

#include "appservice.h"
#include "tcpmanager.h"
#include "mainwindow.h"

#include <QApplication>
#include <QFile>

AppManager::AppManager(QObject *parent)
    : QObject(parent)
{
    m_tcpManager = new TcpManager(this);
    m_appService = new AppService(m_tcpManager, this);
}

AppManager::~AppManager() = default;

bool AppManager::start()
{
    loadStyleSheet();

    m_window = std::make_unique<MainWindow>(m_appService);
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
