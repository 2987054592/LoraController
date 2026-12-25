QT += core gui widgets network sql printsupport concurrent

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
    chartgridwidget.cpp \
    commonoperation.cpp \
    ctable.cpp \
    datamanager.cpp \
    datarecords.cpp \
    dataservice.cpp \
    daterangeedit.cpp \
    devicemanager.cpp \
    hitdetailmodel.cpp \
    deviceservice.cpp \
    devicestatusdialog.cpp \
    guardcapturepage.cpp \
    historypage.cpp \
    itaskparamsource.cpp \
    keymonitorpage.cpp \
    keymonitormodel.cpp \
    loracommonstruct.cpp \
    loradebug.cpp \
    loradevice.cpp \
    lorascanmodel.cpp \
    main.cpp \
    mainwindow.cpp \
    monitorhistoryfilterbar.cpp \
    navwidget.cpp \
    pagehelper.cpp \
    recordmappers.cpp \
    reportpage.cpp \
    scandetectpage.cpp \
    scanpage.cpp \
    sessionrecordbridge.cpp \
    signaltasktracker.cpp \
    statisticspage.cpp \
    taskdispatcher.cpp \
    taskmanager.cpp \
    tasksearchpage.cpp \
    tasktypes.cpp \
    templatechanneleditdialog.cpp \
    templatechannelmodel.cpp \
    templatecreatedialog.cpp \
    templateeditdialog.cpp \
    templateguardadddialog.cpp \
    templateguardaddedmodel.cpp \
    templateguardaddedwidget.cpp \
    templateguardwidget.cpp \
    templatemanagedialog.cpp \
    templatemonitoradddialog.cpp \
    templatemonitoraddedmodel.cpp \
    templatemonitoraddedwidget.cpp \
    templatemonitordatabasewidget.cpp \
    templatemonitorhistorydetaildialog.cpp \
    templatemonitorhistorymodel.cpp \
    templatemonitorhistorywidget.cpp \
    templatemonitorwidget.cpp \
    templatemonscanparamdialog.cpp \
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
    chartgridwidget.h \
    commonoperation.h \
    ctable.h \
    datamanager.h \
    datarecords.h \
    dataservice.h \
    daterangeedit.h \
    devicemanager.h \
    hitdetailmodel.h \
    deviceservice.h \
    devicestatusdialog.h \
    guardcapturepage.h \
    itaskcommandport.h \
    itaskcontext.h \
    garrisonmanager.h \
    historypage.h \
    scancoverage.h \
    signaltasktracker.h \
    dbparamsource.h \
    itaskparamsource.h \
    recordmappers.h \
    templatemapper.h \
    keymonitorpage.h \
    keymonitormodel.h \
    loracommonstruct.h \
    loradebug.h \
    loradevice.h \
    lorapayload.h \
    lorascanmodel.h \
    mainwindow.h \
    monitorhistoryfilterbar.h \
    navwidget.h \
    pagehelper.h \
    reportpage.h \
    scandetectpage.h \
    scanpage.h \
    sessionrecordbridge.h \
    statisticspage.h \
    taskdispatcher.h \
    taskmanager.h \
    tasksearchpage.h \
    tasks.h \
    tasktemplate.h \
    tasktypes.h \
    templatechanneleditdialog.h \
    templatechannelmodel.h \
    templatecreatedialog.h \
    templateeditdialog.h \
    templateguardadddialog.h \
    templateguardaddedmodel.h \
    templateguardaddedwidget.h \
    templateguardwidget.h \
    templatemanagedialog.h \
    templatemonitoradddialog.h \
    templatemonitoraddedmodel.h \
    templatemonitoraddedwidget.h \
    templatemonitordatabasewidget.h \
    templatemonitorhistorydetaildialog.h \
    templatemonitorhistorymodel.h \
    templatemonitorhistorywidget.h \
    templatemonitorwidget.h \
    templatemonscanparamdialog.h \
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
    chartgridwidget.ui \
    daterangeedit.ui \
    devicestatusdialog.ui \
    guardcapturepage.ui \
    historypage.ui \
    keymonitorpage.ui \
    mainwindow.ui \
    monitorhistoryfilterbar.ui \
    navwidget.ui \
    pagehelper.ui \
    scandetectpage.ui \
    scanpage.ui \
    statisticspage.ui \
    tasksearchpage.ui \
    templatechanneleditdialog.ui \
    templatecreatedialog.ui \
    templateeditdialog.ui \
    templateguardadddialog.ui \
    templateguardaddedwidget.ui \
    templateguardwidget.ui \
    templatemanagedialog.ui \
    templatemonitoradddialog.ui \
    templatemonitoraddedwidget.ui \
    templatemonitordatabasewidget.ui \
    templatemonitorhistorydetaildialog.ui \
    templatemonitorhistorywidget.ui \
    templatemonscanparamdialog.ui \
    templatemonitorwidget.ui \
    templatescanwidget.ui \
    reportpage.ui

RESOURCES += \
    style.qrc

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target