QT += core gui widgets network sql printsupport

CONFIG += c++17 utf8_source

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

# QCustomPlot 2.1.1（图表），源码随工程编译，不依赖 QtCharts
INCLUDEPATH += $$PWD $$PWD/3rdparty/qcustomplot


SOURCES += \
    appmanager.cpp \
    appservice.cpp \
    basedialog.cpp \
    centeredcheckdelegate.cpp \
    commonoperation.cpp \
    ctable.cpp \
    datamanager.cpp \
    datarecords.cpp \
    dataservice.cpp \
    devicemanager.cpp \
    deviceservice.cpp \
    devicestatusdialog.cpp \
    guardcapturepage.cpp \
    keymonitorpage.cpp \
    loradevice.cpp \
    lorascanmodel.cpp \
    main.cpp \
    mainwindow.cpp \
    navwidget.cpp \
    pagehelper.cpp \
    scandetectpage.cpp \
    scanpage.cpp \
    sessionrecordbridge.cpp \
    taskdispatcher.cpp \
    taskmanager.cpp \
    templatechanneleditdialog.cpp \
    templatechannelmodel.cpp \
    templatecreatedialog.cpp \
    templateeditdialog.cpp \
    templatemanagedialog.cpp \
    templatemodel.cpp \
    templatescanwidget.cpp \
    templateservice.cpp \
    toastdialog.cpp \
    tcptransport.cpp \
    tcpservice.cpp \
    3rdparty/qcustomplot/qcustomplot.cpp \
    tcpmanager.cpp

HEADERS += \
    abstracttask.h \
    appmanager.h \
    appservice.h \
    basedialog.h \
    centeredcheckdelegate.h \
    commonoperation.h \
    ctable.h \
    datamanager.h \
    datarecords.h \
    dataservice.h \
    devicemanager.h \
    deviceservice.h \
    devicestatusdialog.h \
    guardcapturepage.h \
    itaskcommandport.h \
    itaskcontext.h \
    garrisonmanager.h \
    dbparamsource.h \
    itaskparamsource.h \
    recordmappers.h \
    templatemapper.h \
    keymonitorpage.h \
    loracommonstruct.h \
    loradevice.h \
    lorapayload.h \
    lorascanmodel.h \
    mainwindow.h \
    navwidget.h \
    pagehelper.h \
    scandetectpage.h \
    scanpage.h \
    sessionrecordbridge.h \
    taskdispatcher.h \
    taskmanager.h \
    tasks.h \
    tasktemplate.h \
    tasktypes.h \
    templatechanneleditdialog.h \
    templatechannelmodel.h \
    templatecreatedialog.h \
    templateeditdialog.h \
    templatemanagedialog.h \
    templatemodel.h \
    templatescanwidget.h \
    templateservice.h \
    toastdialog.h \
    tcptransport.h \
    tcpservice.h \
    3rdparty/qcustomplot/qcustomplot.h \
    tcpmanager.h

FORMS += \
    basedialog.ui \
    devicestatusdialog.ui \
    guardcapturepage.ui \
    keymonitorpage.ui \
    mainwindow.ui \
    navwidget.ui \
    pagehelper.ui \
    scandetectpage.ui \
    scanpage.ui \
    templatechanneleditdialog.ui \
    templatecreatedialog.ui \
    templateeditdialog.ui \
    templatemanagedialog.ui \
    templatescanwidget.ui

RESOURCES += \
    style.qrc

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target