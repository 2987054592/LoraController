#ifndef REPORTPAGE_H
#define REPORTPAGE_H

#include <QList>
#include <QMap>
#include <QPixmap>
#include <QPointer>
#include <QWidget>

#include "dataservice.h"

class ChartGridWidget;
class DataService;
class QTextDocument;

QT_BEGIN_NAMESPACE
namespace Ui {
class ReportPage;
}
QT_END_NAMESPACE

// 任务报告页：左侧勾选任务，右侧预览完整报告，可导出为 HTML 型 .doc。
// 预览与导出共用同一个 QTextDocument（UI 预览所见即导出所得）；
// 全部图片以 base64 data URI 内嵌文档，单文件自包含。
class ReportPage : public QWidget
{
    Q_OBJECT
public:
    explicit ReportPage(QWidget *parent = nullptr);
    ~ReportPage() override;

    // 注入数据服务（使用，不拥有）。设置后立即按当前条件加载一次
    void setDataService(DataService *service);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void onTasksChecked(const QList<qint64> &taskIds);
    void rebuildReport();
    void onExportClicked();
    // 触发异步数据准备（专用线程池）；完成后回主线程回调 onReportDataReady
    void renderDocument(const QList<qint64> &taskIds);
    // 异步查询回调：代际校验后走渲染；若此刻有待导出标记则续做导出
    void onReportDataReady(const ReportDataSet &data, quint64 token);
    // 数据就绪后的渲染部分：统计摘要 → 生成图 → 拼 HTML → setDocument（始终主线程）
    void renderFromData(const ReportDataSet &data);
    // 导出：文档应已按当前勾选重建；弹保存框并把 m_doc 写盘
    void exportDocument();
    // 报告文本里的 HTML 转义
    static QString escapeHtml(QString text);
    // 整篇报告外层包一个居中表，预览与导出 Word 均在页面内居中
    static QString wrapCentered(const QString &html);

private:
    Ui::ReportPage *ui;
    DataService *m_service = nullptr;
    QList<qint64> m_taskIds;
    ChartGridWidget *m_charts = nullptr;   // 离屏图表层（不加入布局，只用来导出取图）
    QTextDocument *m_doc = nullptr;        // 预览 + 导出共用的文档源
    QMap<QString, QPixmap> m_images;       // 图资源名 → 像素图（导出时编码为 data URI）
    quint64 m_queryGen = 0;                // 代际令牌：每次触发渲染自增，防过期结果覆盖
    bool m_pendingExport = false;          // 快照：数据就绪后若为真则续导出
    QString m_lastTemplateName;            // 渲染时缓存的第一个任务名（导出文件名用，避免二次查库）
};

#endif // REPORTPAGE_H