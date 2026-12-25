#ifndef DEVICESTATUSDIALOG_H
#define DEVICESTATUSDIALOG_H

#include <QMap>

#include "basedialog.h"
#include "appservice.h"

class QVBoxLayout;

namespace Ui {
class DeviceStatusDialog;
}

// 设备状态弹窗：按 MCU（设备 ID）分组，逐台主动查询芯片运行状态。
// 布局（滚动区域 + 分组容器）由 devicestatusdialog.ui 定义，
// 分组内容在应答到达时由代码填充。
class DeviceStatusDialog : public BaseDialog
{
    Q_OBJECT
public:
    explicit DeviceStatusDialog(AppService *service, QWidget *parent = nullptr);
    ~DeviceStatusDialog() override;

private:
    void buildGroups();
    void populateDevices(const QList<DeviceSummary> &devs);
    void fillChips(DeviceId id, const QList<ChipStatusSummary> &chips);
    void showError(DeviceId id, const QString &text);
    static QString chipText(const ChipStatusSummary &s);

    Ui::DeviceStatusDialog *ui = nullptr;
    AppService *m_service = nullptr;
    QMap<DeviceId, QVBoxLayout *> m_groupBodies;
};

#endif // DEVICESTATUSDIALOG_H