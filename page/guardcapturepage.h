#ifndef GUARDCAPTUREPAGE_H
#define GUARDCAPTUREPAGE_H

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
class GuardCapturePage;
}
QT_END_NAMESPACE

// 控守采集页签：与重点检测页一致（实时命中主表 + 底部分页条 + 详情子表），
// 只收控守（DMRx）会话的命中。
class GuardCapturePage : public QWidget
{
    Q_OBJECT
public:
    explicit GuardCapturePage(QWidget *parent = nullptr);
    ~GuardCapturePage() override;

    void setAppService(AppService *service);
    void setDataService(DataService *service);
    keymonitormodel *model() const;

public slots:
    void reload();

private slots:
    void onHitReceived(const HitSummary &hit);
    void onOperationClicked(int row, const commonoperation &operation);

private:
    void initTable();
    void initPageHelper();
    void updatePager();
    void showDetail(int row);
    void refreshSyncWord();

    Ui::GuardCapturePage *ui;
    keymonitormodel *m_model = nullptr;
    AppService *m_appService = nullptr;
    DataService *m_dataService = nullptr;
    QPointer<TemplateMonitorHistoryDetailDialog> m_detailDialog;   // 实时页打开中的详情弹窗
    quint16 m_syncWord = GlobalConfig::kDefaultSyncWord;
};

#endif // GUARDCAPTUREPAGE_H
