#include "globalconfig.h"
#include "reportpage.h"
#include "ui_reportpage.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QImage>
#include <QRegularExpression>
#include <QTextDocument>
#include <QUrl>

#include "chartgridwidget.h"
#include "dataservice.h"
#include "tasksearchpage.h"
#include "toastdialog.h"

namespace {
// 报告里 9 张独立图的标题（行 = 维度），与 ChartGridWidget 的排布一致
const QList<QString> kDimTitles = { QStringLiteral("信号频率分布"),
                                    QStringLiteral("信号带宽分布"),
                                    QStringLiteral("信号SF分布") };
const QList<QString> kSrcTitles = { QStringLiteral("扫描检测"),
                                    QStringLiteral("重点监测"),
                                    QStringLiteral("控守采集") };
} // namespace

ReportPage::ReportPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::ReportPage)
{
    ui->setupUi(this);
    ui->splitter_3->setStretchFactor(0, 0);
    ui->splitter_3->setStretchFactor(1, 1);
    ui->textEdit->setReadOnly(true);

    // 离屏图表层：不加入布局，仅用于把分布图渲染成像素图
    m_charts = new ChartGridWidget(this);
    m_charts->setDarkBackground(false);   // 报告导出/预览的图统一白底黑字
    m_charts->hide();

    // 预览与导出共用一个文档源：QTextEdit 显示它，导出直接 toHtml()
    m_doc = new QTextDocument(this);
    m_doc->setDefaultStyleSheet(QStringLiteral(
        "body, h1, h2, h3, h4, p, td, th { color: #000000; background-color: #ffffff; }"));
    ui->textEdit->setDocument(m_doc);

    connect(ui->pushButton, &QPushButton::clicked,
            this, &ReportPage::onExportClicked);
}

ReportPage::~ReportPage()
{
    delete ui;
}

void ReportPage::setDataService(DataService *service)
{
    if (m_service) {
        return;
    }
    m_service = service;
    ui->widget->setCheckBoxScale(1.5);   // 任务复选框放大倍率（须先于 setService）
    ui->widget->setTemplateId(-1);
    ui->widget->setAllowedTypes({ TemplateType::Scan,
                                  TemplateType::Primary,
                                  TemplateType::DMRx });
    ui->widget->setService(m_service);
    connect(ui->widget, &TaskSearchPage::tasksChecked,
            this, &ReportPage::onTasksChecked);
}

void ReportPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_service) {
        ui->widget->reload();   // 每次进入重新拉最近任务列表，保持勾选
    }
}

void ReportPage::onTasksChecked(const QList<qint64> &taskIds)
{
    m_taskIds = taskIds;
    rebuildReport();
}

QString ReportPage::escapeHtml(QString text)
{
    text.replace(QStringLiteral("&"), QStringLiteral("&amp;"));
    text.replace(QStringLiteral("<"), QStringLiteral("&lt;"));
    text.replace(QStringLiteral(">"), QStringLiteral("&gt;"));
    return text;
}

// 文档页内居中：整篇报告包在一个 text-align:center 的 div 里，
// 让各级标题/段落等文本块随继承居中；表格 width:100% 自动撑满，图片块自身已居中。
QString ReportPage::wrapCentered(const QString &html)
{
    return QStringLiteral("<div style=\"text-align:center; line-height:1.4; "
                          "background-color:#ffffff; color:#000000; padding:12px;\">")
           + html
           + QStringLiteral("</div>");
}

void ReportPage::rebuildReport()
{
    if (!m_service || m_taskIds.isEmpty()) {
        ++m_queryGen;                   // 空态也推一代，让在途旧结果作废
        m_doc->clear();
        m_doc->setHtml(QStringLiteral(
            "<div style=\"text-align:center;\">"
            "<p style=\"color:#888; font-size:12pt;\">"
            "请在左侧勾选要纳入报告的任务；未勾选时报告为空。</p>"
            "</div>"));
        return;
    }
    renderDocument(m_taskIds);
}

void ReportPage::renderDocument(const QList<qint64> &taskIds)
{
    // 阶段二：数据准备（主表全量 + 任务记录）放专用线程池异步加载；
    // 数据就绪回主线程再渲染（取图/拼 HTML 恒在主线程）。代际令牌防快速勾选旧结果覆盖。
    MonitorHistoryFilter filter;
    filter.includeScan = true;      // 报告三种数据源都要：0=扫描 1=重点监测 2=控守

    const quint64 token = ++m_queryGen;
    QPointer<ReportPage> guard(this);
    m_service->queryReportDataAsync(
        taskIds, filter,
        [guard](const ReportDataSet &data, quint64 doneToken) {
            if (!guard) {
                return;
            }
            guard->onReportDataReady(data, doneToken);
        },
        token);
}

void ReportPage::onReportDataReady(const ReportDataSet &data, quint64 token)
{
    if (!m_service || token != m_queryGen) {
        return;                     // 过期结果：页面已发起新一轮渲染，直接丢弃
    }
    renderFromData(data);
    if (m_pendingExport) {
        m_pendingExport = false;    // 导出只在数据就绪后弹框，保证预览与导出一致
        exportDocument();
    }
}

void ReportPage::renderFromData(const ReportDataSet &data)
{
    const QList<MonitorHistoryRow> &rows = data.rows;
    const QList<TaskRecordInfo> &tasks = data.tasks;

    m_lastTemplateName.clear();          // 导出文件名来源：数据域查询结果里现成取，不再反查库
    if (!tasks.isEmpty()) {
        m_lastTemplateName = tasks.first().templateName;
    }

    // 2) 统计口径（与样板 doc 一致）
    int primaryCnt = 0;      // 重点监测（dataType=1）
    int guardCnt = 0;        // 控守采集（dataType=2）
    quint32 minHz = 0, maxHz = 0;
    for (const MonitorHistoryRow &r : rows) {
        if (r.dataType == 1) {
            ++primaryCnt;
        } else if (r.dataType == 2) {
            ++guardCnt;
        }
        if (!minHz || r.freqHz < minHz) {
            minHz = r.freqHz;
        }
        if (r.freqHz > maxHz) {
            maxHz = r.freqHz;
        }
    }
    const int total = rows.size();

    // 3) 离屏渲染分布图
    m_charts->setData(rows);
    const QPixmap overview = m_charts->exportGridPixmap();
    const QList<QPixmap> plots = m_charts->exportIndividualPlots();

    // 4) 拼装 HTML（排版完全对照样板 doc）
    QString band = QStringLiteral("—");
    if (minHz > 0) {
        band = QStringLiteral("%1MHz-%2MHz")
                   .arg(QString::number(qRound(minHz / 1e6)),
                        QString::number(qRound(maxHz / 1e6)));
    }

    QStringList types;
    if (total > primaryCnt + guardCnt)          // 存在扫描数据（dataType=0）
        types << QStringLiteral("扫描");
    if (primaryCnt > 0)
        types << QStringLiteral("重点");
    if (guardCnt > 0)
        types << QStringLiteral("控守");
    const QString typeText = types.isEmpty() ? QStringLiteral("—")
                                             : types.join(QStringLiteral("、"));

    // 任务名称：去重拼接；检测日期：最早开始 ~ 最晚开始
    QStringList names;
    qint64 firstStart = 0, lastStart = 0;
    for (const TaskRecordInfo &t : tasks) {
        if (!names.contains(t.templateName)) {
            names << t.templateName;
        }
        if (!firstStart || t.startedAtMs < firstStart) {
            firstStart = t.startedAtMs;
        }
        if (t.startedAtMs > lastStart) {
            lastStart = t.startedAtMs;
        }
    }
    const QString nameText = names.isEmpty() ? QStringLiteral("—")
                                             : names.join(QStringLiteral("、"));
    QString dateText = QStringLiteral("—");
    if (firstStart > 0) {
        const QString first = QDateTime::fromMSecsSinceEpoch(firstStart)
                                  .toString(GlobalConfig::timeFormat());
        const QString last = QDateTime::fromMSecsSinceEpoch(lastStart)
                                 .toString(GlobalConfig::timeFormat());
        dateText = (first == last) ? first
                                   : QStringLiteral("%1 ~ %2").arg(first, last);
    }

    QString summary = QStringLiteral("本次信号监测任务中，在<b>%1</b>频段范围内"
                                     "共发现LORA信号 <b>%2</b> 个")
                          .arg(band, QString::number(total));
    if (primaryCnt > 0) {
        summary += QStringLiteral("，其中对 <b>%1</b>个信号进行了重点监测")
                       .arg(primaryCnt);
    }
    if (guardCnt > 0) {
        summary += QStringLiteral("，已对 <b>%1</b>个信号进行监控采集")
                       .arg(guardCnt);
    }

    QString html;
    html += QStringLiteral("<div style=\"text-align:center; margin-bottom: 20px;\">");
    html += QStringLiteral("<h1 style=\"font-size: 24pt;\">LoRa 信号监测任务报告</h1>");
    html += QStringLiteral("<p style=\"color: #666; font-size: 10pt;\">生成时间: ")
            + escapeHtml(QDateTime::currentDateTime()
                             .toString(GlobalConfig::timeFormat()))
            + QStringLiteral("</p>");
    html += QStringLiteral("</div><hr>");

    html += QStringLiteral("<h3 style=\"font-size: 14pt; margin-top: 20px;\">"
                           "一、任务基本信息</h3>");
    html += QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"14\" "
                           "style=\"width:100%; border-collapse:collapse; "
                           "background-color:#ffffff; color:#000000; "
                           "border-color:#333; font-size:14pt;\">");
    html += QStringLiteral("<tr style=\"background-color:#ffffff;\">"
                           "<td width=\"25%\"><b>任务名称</b></td><td>")
            + escapeHtml(nameText)
            + QStringLiteral("</td><td width=\"25%\"><b>检测日期</b></td><td>")
            + escapeHtml(dateText) + QStringLiteral("</td></tr>");
    html += QStringLiteral("<tr style=\"background-color:#ffffff;\">"
                           "<td><b>监测频段</b></td><td>")
            + escapeHtml(band)
            + QStringLiteral("</td><td><b>检测类型</b></td><td>")
            + escapeHtml(typeText) + QStringLiteral("</td></tr>");
    html += QStringLiteral("</table>");

    html += QStringLiteral("<h3 style=\"font-size: 14pt; margin-top: 20px;\">"
                           "二、监测统计摘要</h3>");
    html += QStringLiteral("<p style=\"line-height:1.5; font-size: 12pt;\">")
            + summary + QStringLiteral("。</p>");

    // 三、信号分布总览 = 9 合一单图（整体截图）
    html += QStringLiteral("<h3 style=\"font-size: 14pt; margin-top: 20px;\">"
                           "三、信号分布总览</h3>");
    html += QStringLiteral("<div style=\"text-align:center;\">"
                           "<img src=\"overview\" width=\"1500\" /></div>");

    // 四、信号分布图 = 9 张独立柱状图（数据源 → 维度）
    const QStringList dimTitles = kDimTitles;
    const QStringList srcTitles = kSrcTitles;
    html += QStringLiteral("<h3 style=\"font-size: 14pt; margin-top: 20px;\">"
                           "四、信号分布图</h3>");
    for (int src = 0; src < 3; ++src) {
        html += QStringLiteral("<h4 style=\"font-size:12pt; margin-top:16px;\">")
                + escapeHtml(srcTitles[src]) + QStringLiteral("</h4>");
        for (int dim = 0; dim < 3; ++dim) {
            html += QStringLiteral("<p style=\"text-align:center; font-size:10pt; "
                                   "color:#555;\">")
                    + escapeHtml(dimTitles[dim]) + QStringLiteral("</p>");
            html += QStringLiteral("<div style=\"text-align:center;\">"
                                   "<img src=\"p")
                    + QString::number(src) + QStringLiteral("d")
                    + QString::number(dim)
                    + QStringLiteral("\" width=\"540\" /></div>");
        }
    }

    // 5) 图资源 → 文档（预览用 addResource；导出时从 m_images 编码为 base64 内嵌）
    m_images.clear();
    if (!overview.isNull()) {
        m_images.insert(QStringLiteral("overview"), overview);
        m_doc->addResource(QTextDocument::ImageResource,
                           QUrl(QStringLiteral("overview")), QVariant(overview));
    }
    for (int src = 0; src < 3; ++src) {
        for (int dim = 0; dim < 3; ++dim) {
            const int index = dim * 3 + src;   // 与 exportIndividualPlots 顺序一致
            if (plots.value(index).isNull()) {
                continue;
            }
            const QString name = QStringLiteral("p%1d%2").arg(src).arg(dim);
            m_images.insert(name, plots.at(index));
            m_doc->addResource(QTextDocument::ImageResource, QUrl(name),
                               QVariant(plots.at(index)));
        }
    }

    m_doc->setHtml(wrapCentered(html));
}

void ReportPage::onExportClicked()
{
    if (!m_service || m_taskIds.isEmpty()) {
        ToastDialog::showToast(QStringLiteral("请先在左侧勾选任务后再导出"),
                               false, this);
        return;
    }
    // 置待导出标记并触发渲染：文档生成是异步的（专用线程池取数据），
    // 数据就绪回主线程后（onReportDataReady）才续做导出，保证预览与导出一致。
    if (!m_pendingExport) {
        m_pendingExport = true;
        renderDocument(m_taskIds);
    }
}

void ReportPage::exportDocument()
{
    if (!m_service || m_taskIds.isEmpty()) {
        m_pendingExport = false;
        return;
    }

    // 文件名取第一个任务的名称：渲染时已异步取回 tasks，这里直接用缓存，不再二次反查库
    QString name = m_lastTemplateName;
    name.remove(QRegularExpression(QStringLiteral(R"([\\/:*?"<>|])")));
    const QString defaultName =
        QStringLiteral("任务报告-%1-%2.doc")
            .arg(name.trimmed().isEmpty() ? QStringLiteral("无名称") : name,
                 QDateTime::currentDateTime()
                     .toString(QStringLiteral("yyyyMMdd-HHmmss")));

    const QString filePath = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出任务报告"),
        QDir::homePath() + QStringLiteral("/") + defaultName,
        QStringLiteral("Word 文档 (*.doc)"));
    if (filePath.isEmpty()) {
        return;
    }

    QString html = m_doc->toHtml();
    // 图片内嵌：toHtml() 保留的是 addResource 里的占位名（src="overview"），这里的 QPixmap
    // 不会被 Qt 自动序列化，需按样板格式手工编码成 base64 data URI，Word 才能解析出图片
    for (auto it = m_images.cbegin(); it != m_images.cend(); ++it) {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        it.value().toImage().save(&buffer, "PNG");
        const QString dataUri = QStringLiteral("data:image/png;base64,")
                                + QString::fromLatin1(bytes.toBase64());
        html.replace(QStringLiteral("src=\"") + it.key() + QStringLiteral("\""),
                     QStringLiteral("src=\"") + dataUri + QStringLiteral("\""));
    }
    // 挂上 Word 命名空间，保证 .doc 直接双击可打开
    html.replace(QStringLiteral("<html"),
                 QStringLiteral("<html xmlns:o='urn:schemas-microsoft-com:office:office' "
                                "xmlns:w='urn:schemas-microsoft-com:office:word' "
                                "xmlns='http://www.w3.org/TR/REC-html40'"));
    // 导出文档统一白底黑字，避免继承深色主题的白色文字导致看不清
    html.replace(QStringLiteral("color:#ffffff"), QStringLiteral("color:#000000"));
    html.replace(QStringLiteral("</head>"),
                 QStringLiteral("<style>body{background-color:#ffffff;color:#000000;}</style></head>"));

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        ToastDialog::showToast(QStringLiteral("导出失败：无法写入文件"), false, this);
        return;
    }
    file.write(html.toUtf8());
    file.close();
    ToastDialog::showToast(QStringLiteral("报告已导出：") + filePath, true, this);
}