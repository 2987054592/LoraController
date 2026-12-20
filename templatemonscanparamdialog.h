#ifndef TEMPLATEMONSCANPARAMDIALOG_H
#define TEMPLATEMONSCANPARAMDIALOG_H

#include "basedialog.h"

class DataService;

QT_BEGIN_NAMESPACE
namespace Ui {
class TemplateMonScanParamContent;
}
QT_END_NAMESPACE

// 重点扫描配置（template_monitor_scan_param，模板级 1:1）：
// 本模板派生出的 MonitorScan 任务的遍历矩阵（CR/长度区间/IQ 反转/CRC/同步头）。
// 扫描模板页与重点扫描运行时共读同一模板的这一行（同一时间只运行一个模板）。
class TemplateMonScanParamDialog : public BaseDialog
{
    Q_OBJECT
public:
    explicit TemplateMonScanParamDialog(DataService *service, qint64 templateId,
                                        QWidget *parent = nullptr);
    ~TemplateMonScanParamDialog() override;

protected:
    void onConfirm() override;

private:
    void loadParam();

    Ui::TemplateMonScanParamContent *ui = nullptr;
    DataService *m_service = nullptr;
    qint64 m_templateId = 0;
};

#endif // TEMPLATEMONSCANPARAMDIALOG_H