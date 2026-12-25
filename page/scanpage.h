#ifndef SCANPAGE_H
#define SCANPAGE_H

#include <QWidget>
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
class QToolButton;

// 信号检测页（容器）：承载 扫描检测 / 重点检测 / 控守采集 三个页签，
// 以及三个页签共用的「预设模板」侧栏（快速启动按钮 / 模板管理 / 设备状态）。
class ScanPage : public QWidget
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

private:
    // 一键启动：候选芯片留空，由 DataService 内部取在线全集
    void startQuickTemplate(qint64 templateId, const QString &templateName);
    void initQuickPanel();

    Ui::ScanPage *ui;
    AppService *m_appService = nullptr;
    DataService *m_dataService = nullptr;
    QToolButton *m_stopButton = nullptr;   // 停止当前模板会话（唯一停止入口）
};

#endif // SCANPAGE_H