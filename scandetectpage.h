#ifndef SCANDETECTPAGE_H
#define SCANDETECTPAGE_H

#include <QWidget>
#include <optional>
#include "commonoperation.h"
#include "lorascanmodel.h"
class lorascanmodel;
class AppService;
struct HitSummary;

QT_BEGIN_NAMESPACE
namespace Ui {
class ScanDetectPage;
}
QT_END_NAMESPACE

// 扫描检测页签：扫描结果表格（预设模板侧栏由 ScanPage 容器统一承载）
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

signals:
    void operationClicked(int row, const commonoperation &operation);

private slots:
    // 固件上报的命中 → 扫描结果表（同频同 SF 由模型合并）
    void onHitReceived(const HitSummary &hit);

private:
    Ui::ScanDetectPage *ui;
    lorascanmodel *m_scanModel = nullptr;
    AppService *m_appService = nullptr;
    void InitPagehelper();
    void InitUi();
};

#endif // SCANDETECTPAGE_H