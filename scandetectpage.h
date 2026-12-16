#ifndef SCANDETECTPAGE_H
#define SCANDETECTPAGE_H

#include <QWidget>
#include <optional>
#include "commonoperation.h"
#include "lorascanmodel.h"
class lorascanmodel;
class AppService;
class DataService;
class QToolButton;
struct HitSummary;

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

public slots:
    // 重建"快速启动"按钮列表（is_shortcut=1 的模板各一个按钮）
    void refreshQuickTemplates();

signals:
    void operationClicked(int row, const commonoperation &operation);

private slots:
    // 查看设备状态/查询设备信息
    void onQueryDeviceInfoClicked();
    // 打开预设模板管理弹窗
    void onTemplateManagerClicked();
    // 固件上报的命中 → 扫描结果表（同频同 SF 由模型合并）
    void onHitReceived(const HitSummary &hit);

private:
    // 一键启动：候选芯片留空，由 DataService 内部取在线全集
    void startQuickTemplate(qint64 templateId, const QString &templateName);
    Ui::ScanDetectPage *ui;
    lorascanmodel *m_scanModel = nullptr;
    AppService *m_appService = nullptr;
    DataService *m_dataService = nullptr;
    QToolButton *m_stopButton = nullptr;   // 停止当前模板会话（唯一停止入口）
    void InitPagehelper();
    void InitUi();
};

#endif // SCANDETECTPAGE_H