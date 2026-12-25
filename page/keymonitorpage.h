#ifndef KEYMONITORPAGE_H
#define KEYMONITORPAGE_H

#include "globalconfig.h"
#include <QWidget>
#include <QPointer>

#include "commonoperation.h"

class AppService;
class DataService;
class keymonitormodel;
class TemplateMonitorHistoryDetailDialog;
struct HitSummary;

QT_BEGIN_NAMESPACE
namespace Ui {
class KeyMonitorPage;
}
QT_END_NAMESPACE

// 重点检测页签：重点监测会话的实时命中主表（同频率+带宽+SF 合并成一行信号），
// 操作列只有"详情"，点击弹窗展示该信号逐次命中明细（子表）。
class KeyMonitorPage : public QWidget
{
    Q_OBJECT
public:
    explicit KeyMonitorPage(QWidget *parent = nullptr);
    ~KeyMonitorPage() override;

    // 页面只拿两个门面（任务/数据），由上层统一注入
    void setAppService(AppService *service);
    void setDataService(DataService *service);
    keymonitormodel *model() const;

public slots:
    void reload();                      // 清空列表（新会话开场）

private slots:
    void onHitReceived(const HitSummary &hit);
    void onOperationClicked(int row, const commonoperation &operation);

private:
    void initTable();
    void initPageHelper();              // 底部分页条：页大小/上下页/跳页
    void updatePager();                 // 把模型当前页与总页数同步到分页条
    void showDetail(int row);           // 详情：弹窗展示该主表行的逐次命中明细（子表）
    void refreshSyncWord();             // 同步字是模板级信息，会话开场时取一次

    Ui::KeyMonitorPage *ui;
    keymonitormodel *m_model = nullptr;
    AppService *m_appService = nullptr;
    DataService *m_dataService = nullptr;
    QPointer<TemplateMonitorHistoryDetailDialog> m_detailDialog;   // 实时页打开中的详情弹窗
    quint16 m_syncWord = GlobalConfig::kDefaultSyncWord;        // 当前会话模板的同步字（网络列由此推导）
};

#endif // KEYMONITORPAGE_H