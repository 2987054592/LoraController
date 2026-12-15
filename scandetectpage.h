#ifndef SCANDETECTPAGE_H
#define SCANDETECTPAGE_H

#include <QWidget>
#include <optional>
#include "commonoperation.h"
#include "lorascanmodel.h"
class lorascanmodel;
class AppService;
class DataService;

QT_BEGIN_NAMESPACE
namespace Ui {
class ScanDetectPage;
}
QT_END_NAMESPACE

// 扫描检测页签：扫描结果表格
class ScanDetectPage : public QWidget
{
    Q_OBJECT
public:
    explicit ScanDetectPage(QWidget *parent = nullptr);
    ~ScanDetectPage() override;

    void addScan(const scanStruct &info);
    void removeScanAt(int row);
    int scanCount() const;
    std::optional<scanStruct> scanAt(int row) const;
    lorascanmodel *scanModel() const;

    void setAppService(AppService *service);
    void setDataService(DataService *service);

signals:
    void operationClicked(int row, const commonoperation &operation);

private slots:
    // 查看设备状态/查询设备信息（发给第一个在线设备）
    void onQueryDeviceInfoClicked();

private:
    Ui::ScanDetectPage *ui;
    lorascanmodel *m_scanModel = nullptr;
    AppService *m_appService = nullptr;
    DataService *m_dataService = nullptr;
    void InitPagehelper();
    void InitUi();
};

#endif // SCANDETECTPAGE_H