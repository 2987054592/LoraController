#include "appmanager.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);

    AppManager app;
    if (!app.start()) {
        return 1;
    }

    return QApplication::exec();
}