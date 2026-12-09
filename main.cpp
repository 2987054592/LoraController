#include "mainwindow.h"

#include <QApplication>
#include <QFile>
#include "tcpmanager.h"
int main(int argc, char *argv[])
{
    QApplication a(argc, argv);

    // 加载全局样式表（样式统一放在 style.qss 里维护）
    QFile qssFile(":/style.qss");
    if (qssFile.open(QFile::ReadOnly | QFile::Text)) {
        a.setStyleSheet(QString::fromUtf8(qssFile.readAll()));
    }

    MainWindow w;
    w.show();
    TcpInstance()->startServer(23);
    return QApplication::exec();
}