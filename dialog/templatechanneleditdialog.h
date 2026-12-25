#ifndef TEMPLATECHANNELEDITDIALOG_H
#define TEMPLATECHANNELEDITDIALOG_H

#include "basedialog.h"
#include "loracommonstruct.h"
#include "templateservice.h"

#include <QList>

class DataService;
class QCheckBox;
class QSpinBox;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateChannelEditContent;
}
QT_END_NAMESPACE

// 通道（单颗芯片）编辑弹窗：一行 = 一颗芯片的扫描参数（template_scan_channel）。
// 参数落库走全量替换（saveScanChannels），所以确认时由服务层在同一个事务里
// 把该模板的其余通道读出来、只覆盖本芯片这一行再整体写回（不能只写一行，会清掉别的芯片）。
// 关联 SF 是模板级策略（template_scan_profile.isCoverageAssoc），不在通道行里，
// 随本弹窗一起由 DataService::saveScanChannel 在同一事务内读写。
class TemplateChannelEditDialog : public BaseDialog
{
    Q_OBJECT
public:
    explicit TemplateChannelEditDialog(DataService *service, qint64 templateId,
                                       const ChipRef &chip,
                                       QWidget *parent = nullptr);
    ~TemplateChannelEditDialog() override;

protected:
    void onConfirm() override;

private:
    // 一个 BW 组的控件集合：组开关 / 自定义步进 / 步进值 / SF 位图勾选框（SF6..SF12）
    struct BwGroupWidgets {
        QCheckBox *enable = nullptr;
        QCheckBox *custom = nullptr;
        QSpinBox  *step = nullptr;
        QList<QCheckBox *> sf;
    };

    void initUi();
    void initBandwidthGroups();
    void loadChannel();
    void loadProfile();
    void setGroupEnabled(const BwGroupWidgets &group, bool on);
    TemplateScanChannel buildChannel() const;

    Ui::TemplateChannelEditContent *ui = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
    ChipRef m_chip;
    QList<BwGroupWidgets> m_groups;     // 顺序固定：500K / 250K / 125K / 62.5K
    bool m_existedEnable = true;        // 已有行的启用态（编辑不应顺手改掉）
};

#endif // TEMPLATECHANNELEDITDIALOG_H