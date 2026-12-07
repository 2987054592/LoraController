QT += core gui widgets network sql printsupport

CONFIG += c++17 utf8_source

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

# QCustomPlot 2.1.1（图表），源码随工程编译，不依赖 QtCharts
INCLUDEPATH += $$PWD $$PWD/3rdparty/qcustomplot


SOURCES += \
    main.cpp \
    mainwindow.cpp \
    3rdparty/qcustomplot/qcustomplot.cpp

HEADERS += \
    mainwindow.h \
    3rdparty/qcustomplot/qcustomplot.h

FORMS += \
    mainwindow.ui

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
