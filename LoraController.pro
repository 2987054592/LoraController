QT += core gui widgets network sql printsupport concurrent

CONFIG += c++17 utf8_source

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

# 分目录后把各子目录加入头文件搜索路径，源码中的 #include "xxx.h" 保持平铺写法
INCLUDEPATH += $$PWD $$PWD/3rdparty/qcustomplot \
    $$PWD/common $$PWD/tcp $$PWD/device $$PWD/task $$PWD/page \
    $$PWD/dialog $$PWD/commonwidget $$PWD/data $$PWD/model

SOURCES += \
    main.cpp \
    common/appmanager.cpp \
    common/appservice.cpp \
    common/commonoperation.cpp \
    common/utils.cpp \
    tcp/tcpmanager.cpp \
    tcp/tcpservice.cpp \
    tcp/tcptransport.cpp \
    device/devicemanager.cpp \
    device/deviceservice.cpp \
    device/loracommonstruct.cpp \
    device/loradebug.cpp \
    device/loradevice.cpp \
    task/signaltasktracker.cpp \
    task/taskdispatcher.cpp \
    task/taskmanager.cpp \
    task/tasktypes.cpp \
    page/guardcapturepage.cpp \
    page/historypage.cpp \
    page/keymonitorpage.cpp \
    page/mainwindow.cpp \
    page/reportpage.cpp \
    page/scandetectpage.cpp \
    page/scanpage.cpp \
    page/statisticspage.cpp \
    page/tasksearchpage.cpp \
    dialog/basedialog.cpp \
    dialog/devicestatusdialog.cpp \
    dialog/templatechanneleditdialog.cpp \
    dialog/templatecreatedialog.cpp \
    dialog/templateeditdialog.cpp \
    dialog/templateguardadddialog.cpp \
    dialog/templatemanagedialog.cpp \
    dialog/templatemonitoradddialog.cpp \
    dialog/templatemonitorhistorydetaildialog.cpp \
    dialog/templatemonscanparamdialog.cpp \
    dialog/toastdialog.cpp \
    commonwidget/centeredcheckdelegate.cpp \
    commonwidget/chartgridwidget.cpp \
    commonwidget/ctable.cpp \
    commonwidget/daterangeedit.cpp \
    commonwidget/monitorhistoryfilterbar.cpp \
    commonwidget/navwidget.cpp \
    commonwidget/pagehelper.cpp \
    commonwidget/templateguardaddedwidget.cpp \
    commonwidget/templateguardwidget.cpp \
    commonwidget/templatemonitoraddedwidget.cpp \
    commonwidget/templatemonitordatabasewidget.cpp \
    commonwidget/templatemonitorhistorywidget.cpp \
    commonwidget/templatemonitorwidget.cpp \
    commonwidget/templatescanwidget.cpp \
    data/datamanager.cpp \
    data/datarecords.cpp \
    data/dataservice.cpp \
    data/recordmappers.cpp \
    data/sessionrecordbridge.cpp \
    data/templateservice.cpp \
    model/hitdetailmodel.cpp \
    model/keymonitormodel.cpp \
    model/lorascanmodel.cpp \
    model/templatechannelmodel.cpp \
    model/templateguardaddedmodel.cpp \
    model/templatemodel.cpp \
    model/templatemonitoraddedmodel.cpp \
    model/templatemonitorhistorymodel.cpp \
    3rdparty/qcustomplot/qcustomplot.cpp

HEADERS += \
    common/appmanager.h \
    common/appservice.h \
    common/commonoperation.h \
    common/globalconfig.h \
    common/utils.h \
    tcp/tcpmanager.h \
    tcp/tcpservice.h \
    tcp/tcptransport.h \
    device/devicemanager.h \
    device/deviceservice.h \
    device/garrisonmanager.h \
    device/loracommonstruct.h \
    device/loradebug.h \
    device/loradevice.h \
    device/lorapayload.h \
    device/scancoverage.h \
    task/abstracttask.h \
    task/dbparamsource.h \
    task/itaskcommandport.h \
    task/itaskcontext.h \
    task/itaskparamsource.h \
    task/signaltasktracker.h \
    task/taskdispatcher.h \
    task/taskmanager.h \
    task/tasks.h \
    task/tasktemplate.h \
    task/tasktypes.h \
    page/guardcapturepage.h \
    page/historypage.h \
    page/keymonitorpage.h \
    page/mainwindow.h \
    page/reportpage.h \
    page/scandetectpage.h \
    page/scanpage.h \
    page/statisticspage.h \
    page/tasksearchpage.h \
    dialog/basedialog.h \
    dialog/devicestatusdialog.h \
    dialog/templatechanneleditdialog.h \
    dialog/templatecreatedialog.h \
    dialog/templateeditdialog.h \
    dialog/templateguardadddialog.h \
    dialog/templatemanagedialog.h \
    dialog/templatemonitoradddialog.h \
    dialog/templatemonitorhistorydetaildialog.h \
    dialog/templatemonscanparamdialog.h \
    dialog/toastdialog.h \
    commonwidget/centeredcheckdelegate.h \
    commonwidget/chartgridwidget.h \
    commonwidget/ctable.h \
    commonwidget/daterangeedit.h \
    commonwidget/monitorhistoryfilterbar.h \
    commonwidget/navwidget.h \
    commonwidget/pagehelper.h \
    commonwidget/templateguardaddedwidget.h \
    commonwidget/templateguardwidget.h \
    commonwidget/templatemonitoraddedwidget.h \
    commonwidget/templatemonitordatabasewidget.h \
    commonwidget/templatemonitorhistorywidget.h \
    commonwidget/templatemonitorwidget.h \
    commonwidget/templatescanwidget.h \
    data/datamanager.h \
    data/datarecords.h \
    data/dataservice.h \
    data/recordmappers.h \
    data/sessionrecordbridge.h \
    data/templatemapper.h \
    data/templateservice.h \
    model/hitdetailmodel.h \
    model/keymonitormodel.h \
    model/lorascanmodel.h \
    model/templatechannelmodel.h \
    model/templateguardaddedmodel.h \
    model/templatemodel.h \
    model/templatemonitoraddedmodel.h \
    model/templatemonitorhistorymodel.h \
    3rdparty/qcustomplot/qcustomplot.h

FORMS += \
    page/guardcapturepage.ui \
    page/historypage.ui \
    page/keymonitorpage.ui \
    page/mainwindow.ui \
    page/reportpage.ui \
    page/scandetectpage.ui \
    page/scanpage.ui \
    page/statisticspage.ui \
    page/tasksearchpage.ui \
    dialog/basedialog.ui \
    dialog/devicestatusdialog.ui \
    dialog/templatechanneleditdialog.ui \
    dialog/templatecreatedialog.ui \
    dialog/templateeditdialog.ui \
    dialog/templateguardadddialog.ui \
    dialog/templatemanagedialog.ui \
    dialog/templatemonitoradddialog.ui \
    dialog/templatemonitorhistorydetaildialog.ui \
    dialog/templatemonscanparamdialog.ui \
    commonwidget/chartgridwidget.ui \
    commonwidget/daterangeedit.ui \
    commonwidget/monitorhistoryfilterbar.ui \
    commonwidget/navwidget.ui \
    commonwidget/pagehelper.ui \
    commonwidget/templateguardaddedwidget.ui \
    commonwidget/templateguardwidget.ui \
    commonwidget/templatemonitoraddedwidget.ui \
    commonwidget/templatemonitordatabasewidget.ui \
    commonwidget/templatemonitorhistorywidget.ui \
    commonwidget/templatemonitorwidget.ui \
    commonwidget/templatescanwidget.ui

RESOURCES += \
    style.qrc

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target