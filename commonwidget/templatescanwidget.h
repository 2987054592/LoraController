#ifndef TEMPLATESCANWIDGET_H
#define TEMPLATESCANWIDGET_H

#include <QWidget>

#include "commonoperation.h"

class AppService;
class CTable;
class DataService;
class QModelIndex;
class templatechannelmodel;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateScanWidget;
}
QT_END_NAMESPACE

// 扫描模板的参数面板（从 TemplateEditDialog 内联内容抽出来的独立 widget）。
// 只负责"扫描模板"这一页：自动重点检测 / 自动控守 / 最少 CAD 驻守通道 + 在线表 + 历史表。
// 策略控件与 TemplateScanProfile 的字段一一对应：
//   自动检测 checkBox   → isAutoDetect，spinBox_6 分钟 → adTimeMin，spinBox 次 → adCount
//   自动控守 checkBox_2 → isAutoGuard， spinBox_5 分钟 → acTimeMin，spinBox_2 次 → acDetectCount
//   spinBox_3 数据采集次数 → acCount，spinBox_4 最少CAD驻守通道 → minCadScanChannels
// 两张表：当前在线只做展示（无启用列）；历史数据查库带启用列，是唯一的下发来源。
class TemplateScanWidget : public QWidget
{
    Q_OBJECT
public:
    // 在线表走 AppService 异步门面（设备层职责），历史表/策略走 DataService（纯 DB）。
    explicit TemplateScanWidget(AppService *appService, DataService *service,
                                qint64 templateId, QWidget *parent = nullptr);
    ~TemplateScanWidget() override;

    // 模板切换后重挂模板 id（删除模板时 id 会变成 -1）
    void setTemplateId(qint64 templateId);
    // 每次切到本页 / 打开弹窗都重查一遍库
    void reload();
    // 策略 + 历史表启用态落库（身份与类型由外层弹窗负责）
    bool save();

private:
    void initStrategy();
    void initTable();
    void bindChannelTable(CTable *table, templatechannelmodel *model, bool withEnable);
    void loadProfile();
    void loadOnlineChips();
    void loadHistoryChannels();
    bool saveProfile();
    bool saveHistoryEnabled();

    void openChannelEditor(templatechannelmodel *model, int row);
    void onOnlineOperationClicked(int row, const commonoperation &operation);
    void onHistoryOperationClicked(int row, const commonoperation &operation);
    void onOnlineRowActivated(const QModelIndex &index);
    void onHistoryRowActivated(const QModelIndex &index);

    Ui::TemplateScanWidget *ui = nullptr;
    AppService *m_appService = nullptr;   // 使用，不拥有（在线芯片异步门面）
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
    templatechannelmodel *m_onlineModel = nullptr;
    templatechannelmodel *m_historyModel = nullptr;
};

#endif // TEMPLATESCANWIDGET_H