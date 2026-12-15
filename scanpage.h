#ifndef SCANPAGE_H
#define SCANPAGE_H

#include <QTabWidget>
#include <optional>
#include "commonoperation.h"
#include "lorascanmodel.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class ScanPage;
}
QT_END_NAMESPACE

class AppService;
class DataService;

// 信号检测页（容器）：承载 扫描检测 / 重点检测 / 控守采集 三个页签
class ScanPage : public QTabWidget
{
    Q_OBJECT
public:
    explicit ScanPage(QWidget *parent = nullptr);
    ~ScanPage() override;

    // 由 MainWindow 注入用例入口，向子页签透传
    void setAppService(AppService *service);
    void setDataService(DataService *service);

    // 扫描检测页签数据透传
    void addScan(const scanStruct &info);
    void removeScanAt(int row);
    int scanCount() const;
    std::optional<scanStruct> scanAt(int row) const;

signals:
    void operationClicked(int row, const commonoperation &operation);

private:
    Ui::ScanPage *ui;
};

#endif // SCANPAGE_H