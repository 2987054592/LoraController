#include "dataservice.h"

#include "datamanager.h"
#include "dbparamsource.h"
#include "datarecords.h"
#include "itaskparamsource.h"

#include <QDateTime>
#include <QDebug>
#include <QFuture>
#include <QFutureWatcher>
#include <QtConcurrent>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>

DataService::DataService(DataManager *dm, QObject *parent)
    : QObject(parent)
    , m_dm(dm)
    , m_queryPool(new QThreadPool(this))
{
    m_queryPool->setObjectName(QStringLiteral("QueryPool"));
    m_queryPool->setMaxThreadCount(2);   // 阶段二：查询专用 2 线程，连接数可控

    m_templateService    = new TemplateService(dm, this);
    m_dbSource           = new DbParamSource(m_templateService);   // 参数源唯一实现：读 db
    m_taskRecordService  = new TaskRecordService(dm, this);
    m_scanDataService    = new ScanDataService(dm, this);
    m_monitorDataService = new MonitorDataService(dm, this);
    m_guardDataService   = new GuardDataService(dm, this);
    m_txDataService      = new TxDataService(dm, this);
}

DataService::~DataService()
{
    // 专用查询池退场清理：等手上查询全部干完再释放，避免析构后线程仍在跑
    //（其 lambda 捕获 this）。waitForDone 阻塞期间不接收新任务——退出场景，
    // UI 已关不再发查询。
    if (m_queryPool) {
        m_queryPool->clear();     // 清掉排队未开始的（防新任务打续）
        m_queryPool->waitForDone();
    }
}

// ---- 模板用例 ----

bool DataService::saveTemplate(TemplateInfo &info)
{
    return m_templateService->saveIdentity(info);
}

bool DataService::loadTemplate(qint64 id, TemplateInfo &info)
{
    return m_templateService->loadIdentity(id, info);
}

QList<TemplateInfo> DataService::templateList()
{
    return m_templateService->listAll();
}

QList<TemplateInfo> DataService::quickTemplateList()
{
    return m_templateService->listShortcut();
}

bool DataService::removeTemplate(qint64 id)
{
    return m_templateService->remove(id);
}

// ---- 条目集 ----

bool DataService::saveScanProfile(const TemplateScanProfile &profile)
{
    return m_templateService->saveScanProfile(profile);
}

bool DataService::saveMonitorProfile(const TemplateMonitorProfile &profile)
{
    return m_templateService->saveMonitorProfile(profile);
}

bool DataService::saveGuardProfile(const TemplateGuardProfile &profile)
{
    return m_templateService->saveGuardProfile(profile);
}

TemplateScanProfile DataService::loadScanProfile(qint64 templateId)
{
    return m_templateService->loadScanProfile(templateId);
}

TemplateMonitorProfile DataService::loadMonitorProfile(qint64 templateId)
{
    return m_templateService->loadMonitorProfile(templateId);
}

bool DataService::saveMonitorScanParam(const TemplateMonitorScanParam &param)
{
    return m_templateService->saveMonitorScanParam(param);
}

TemplateMonitorScanParam DataService::loadMonitorScanParam(qint64 templateId)
{
    return m_templateService->loadMonitorScanParam(templateId);
}

TemplateGuardProfile DataService::loadGuardProfile(qint64 templateId)
{
    return m_templateService->loadGuardProfile(templateId);
}

bool DataService::saveScanChannels(qint64 templateId, const QList<TemplateScanChannel> &items,
                                   bool clearWhenEmpty)
{
    return m_templateService->saveScanChannels(templateId, items, clearWhenEmpty);
}

bool DataService::saveScanChannel(qint64 templateId, const TemplateScanChannel &channel,
                                  bool coverageAssoc)
{
    return m_templateService->saveScanChannel(templateId, channel, coverageAssoc);
}

bool DataService::saveMonitorItems(qint64 templateId, const QList<TemplateMonitorItem> &items,
                                   bool clearWhenEmpty)
{
    return m_templateService->saveMonitorItems(templateId, items, clearWhenEmpty);
}

bool DataService::saveGuardItems(qint64 templateId, const QList<TemplateGuardItem> &items,
                                 bool clearWhenEmpty)
{
    return m_templateService->saveGuardItems(templateId, items, clearWhenEmpty);
}

QList<TemplateScanChannel> DataService::loadScanChannels(qint64 templateId, bool all)
{
    return m_templateService->loadScanChannels(templateId, all);
}

QList<TemplateMonitorItem> DataService::loadMonitorItems(qint64 templateId, bool all)
{
    return m_templateService->loadMonitorItems(templateId, all);
}

QList<TemplateGuardItem> DataService::loadGuardItems(qint64 templateId, bool all)
{
    return m_templateService->loadGuardItems(templateId, all);
}

// ---- 重点监测"已添加"页 ----

int DataService::monitorItemCount(qint64 templateId) const
{
    return m_templateService->monitorItemCount(templateId);
}

QList<TemplateMonitorItem> DataService::monitorItemPage(qint64 templateId,
                                                        int offset, int limit) const
{
    return m_templateService->monitorItemPage(templateId, offset, limit);
}

bool DataService::setMonitorItemEnabled(qint64 id, bool on)
{
    return m_templateService->setMonitorItemEnabled(id, on);
}

bool DataService::removeMonitorItem(qint64 id)
{
    return m_templateService->removeMonitorItem(id);
}

// ---- 候选芯片 ----

QList<ChipRef> DataService::onlineChips() const
{
    // 来源由组合根注入（AppService::allOnlineChips）；未注入时视为空。
    return m_onlineChips ? m_onlineChips() : QList<ChipRef>();
}

QList<ChipRef> DataService::candidateChips(qint64 templateId) const
{
    QList<ChipRef> out;
    TemplateInfo info;
    if (!m_templateService->loadIdentity(templateId, info)) {
        return out;   // 模板不存在
    }
    if (info.type != TemplateType::Scan) {
        // 重点/控守条目表不带芯片：返回空，由调用方（AppService）用在线全集补齐。
        return out;
    }
    // 扫描模板：芯片登记在 template_scan_channel（一行 = 一颗芯片），只取 is_enable=1。
    QSet<quint64> seen;
    const QList<TemplateScanChannel> rows = m_templateService->loadScanChannels(templateId, false);
    for (const TemplateScanChannel &it : rows) {
        const ChipRef ref{it.deviceId, it.chip};
        const quint64 key = chipKey(ref);
        if (seen.contains(key)) {
            continue;   // 同芯片多行去重，一颗芯片只算一个候选
        }
        seen.insert(key);
        out.append(ref);
    }
    return out;
}

ITaskParamSource *DataService::paramSource() const
{
    return m_dbSource;
}

bool DataService::isDbAvailable() const
{
    return m_dm && m_dm->isReady();
}

// ---- 控守"已添加"页（分页 + 单行启停/删除）----

int DataService::guardItemCount(qint64 templateId) const
{
    return m_templateService->guardItemCount(templateId);
}

QList<TemplateGuardItem> DataService::guardItemPage(qint64 templateId,
                                                    int offset, int limit) const
{
    return m_templateService->guardItemPage(templateId, offset, limit);
}

bool DataService::setGuardItemEnabled(qint64 id, bool on)
{
    return m_templateService->setGuardItemEnabled(id, on);
}

bool DataService::removeGuardItem(qint64 id)
{
    return m_templateService->removeGuardItem(id);
}

// 会话开场：仅落库产生会话记录 id，交由调用方（SessionRecordBridge）持有并随收尾失效。
qint64 DataService::recordSessionImpl(qint64 templateId, const QString &name,
                                      TemplateType type, qint64 startedAtMs)
{
    return m_taskRecordService->create(templateId, name, type, startedAtMs);
}

qint64 DataService::recordSession(qint64 templateId, const QString &name,
                                  TemplateType type, qint64 startedAtMs)
{
    // 线程收敛：非写者线程调用时 BlockingQueued 投递到 T2 同步执行（返回值语义同直跑）。
    if (m_writerThread && QThread::currentThread() != m_writerThread) {
        qint64 result = 0;
        QMetaObject::invokeMethod(
            m_writerThread,
            [this, templateId, name, type, startedAtMs, &result] {
                result = recordSessionImpl(templateId, name, type, startedAtMs);
            },
            Qt::BlockingQueuedConnection);
        return result;
    }
    return recordSessionImpl(templateId, name, type, startedAtMs);
}

bool DataService::finishSessionImpl(qint64 recordId, qint64 finishedAtMs,
                                    int status, const QString &summary)
{
    return m_taskRecordService->finish(recordId, finishedAtMs, status, summary);
}

bool DataService::finishSession(qint64 recordId, qint64 finishedAtMs,
                                int status, const QString &summary)
{
    // 线程收敛：非写者线程调用时 BlockingQueued 投递到 T2 同步执行（返回值语义同直跑）。
    if (m_writerThread && QThread::currentThread() != m_writerThread) {
        bool result = false;
        QMetaObject::invokeMethod(
            m_writerThread,
            [this, recordId, finishedAtMs, status, summary, &result] {
                result = finishSessionImpl(recordId, finishedAtMs, status, summary);
            },
            Qt::BlockingQueuedConnection);
        return result;
    }
    return finishSessionImpl(recordId, finishedAtMs, status, summary);
}

bool DataService::recordHit(RecordTableType table, qint64 recordId,
                            const HitSummary &hit, const QByteArray &payload)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    switch (table) {
    case RecordTableType::ScanData:
        return m_scanDataService->addHit(recordId, hit, now);
    case RecordTableType::MonitorData:
        return m_monitorDataService->addHit(recordId, hit, now);
    case RecordTableType::GuardData:
        return m_guardDataService->addCapture(recordId, hit, payload, now);
    }
    return false;
}

// T2 落库单写者 flush（§24）：一次借连接、一次开事务写完批次，把 N 次提交压成 1 次。
// 任一条失败整批回滚（SQLite 失败极罕见，丢批可接受），成功提交后返回成功条数。
int DataService::batchRecordHitsImpl(qint64 recordId, const QList<PendingHit> &batch)
{
    if (batch.isEmpty()) {
        return 0;
    }
    QSqlDatabase db = m_dm->acquire(DbRole::Data);
    if (!db.isValid() || !db.isOpen()) {
        m_dm->release(db);
        return 0;
    }
    if (!db.transaction()) {
        qWarning() << "[DataService] 批量命中开启事务失败:" << db.lastError().text();
        m_dm->release(db);
        return 0;
    }
    for (const PendingHit &h : batch) {
        bool ok = false;
        switch (h.table) {
        case RecordTableType::ScanData:
            ok = m_scanDataService->addHitInTxn(db, recordId, h.hit, h.payload, h.capturedAtMs);
            break;
        case RecordTableType::MonitorData:
            ok = m_monitorDataService->addHitInTxn(db, recordId, h.hit, h.payload, h.capturedAtMs);
            break;
        case RecordTableType::GuardData:
            ok = m_guardDataService->addCaptureInTxn(db, recordId, h.hit, h.payload, h.capturedAtMs);
            break;
        }
        if (!ok) {
            db.rollback();
            m_dm->release(db);
            qWarning() << "[DataService] 批量命中写入失败，整批回滚（条数=" << batch.size() << "）";
            return 0;
        }
    }
    if (!db.commit()) {
        qWarning() << "[DataService] 批量命中提交失败:" << db.lastError().text();
        db.rollback();
        m_dm->release(db);
        return 0;
    }
    m_dm->release(db);
    return batch.size();
}

int DataService::batchRecordHits(qint64 recordId, const QList<PendingHit> &batch)
{
    // 线程收敛：非写者线程调用时 BlockingQueued 投递到 T2 同步执行（返回值语义同直跑）。
    if (m_writerThread && QThread::currentThread() != m_writerThread) {
        int result = 0;
        QMetaObject::invokeMethod(
            m_writerThread,
            [this, recordId, batch, &result] {
                result = batchRecordHitsImpl(recordId, batch);
            },
            Qt::BlockingQueuedConnection);
        return result;
    }
    return batchRecordHitsImpl(recordId, batch);
}

// ---- 任务记录查询（按启动时间筛选，任务搜索页用）----

QList<TaskRecordInfo> DataService::taskRecords(qint64 fromMs, qint64 toMs, qint64 templateId) const
{
    return m_taskRecordService->list(fromMs, toMs, templateId);
}

QList<TaskRecordInfo> DataService::taskRecordsByIds(const QList<qint64> &ids) const
{
    return m_taskRecordService->listByIds(ids);
}

// ---- 命中历史查询（三张主表 UNION ALL；按选中的任务 id 集合查询）----

int DataService::monitorHistoryCount(const QList<qint64> &taskIds,
                                     const MonitorHistoryFilter &filter) const
{
    if (taskIds.isEmpty()) {
        return 0;
    }
    return m_monitorDataService->historyCount(taskIds, filter);
}

QList<MonitorHistoryRow> DataService::monitorHistoryPage(const QList<qint64> &taskIds,
                                                          const MonitorHistoryFilter &filter,
                                                          int offset, int limit) const
{
    if (taskIds.isEmpty()) {
        return {};
    }
    return m_monitorDataService->historyPage(taskIds, filter, offset, limit);
}

// ---- 阶段二：大查询异步门面（专用线程池，主线程不回阻；完成回主线程回调） ----
// 实现要点：
//  - 两个组合型接口都直接复用上面的 const 只读同步方法——查询不涉及 QObject
//    信号/槽，只走 DataManager acquire（按调用线程键隔离，池线程惰性建自己连接）
//    与 QSqlQuery，天然线程安全，可在专用池线程里直接执行；
//  - QFutureWatcher 在 DataService 所在线程（主线程）创建，finished 信号即回主
//    线程，无需额外 qApp 投递；用完 deleteLater 自清理；
//  - DataService 整个进程生命周期由 AppManager 持有，这里直接捕获 this 安全；
//    页面析构在回调（done）里由调用方用 QPointer 保护。

void DataService::queryHistoryPageAsync(const QList<qint64> &taskIds,
                                        const MonitorHistoryFilter &filter,
                                        int offset, int limit,
                                        std::function<void(const HistoryPageResult &, quint64)> done,
                                        quint64 token)
{
    auto *watcher = new QFutureWatcher<HistoryPageResult>(this);
    connect(watcher, &QFutureWatcher<HistoryPageResult>::finished, watcher,
            [watcher, done = std::move(done), token]() {
        const HistoryPageResult result = watcher->result();
        watcher->deleteLater();
        if (done) {
            done(result, token);
        }
    });
    // 查询在专用池执行：同时跑 COUNT 与当页数据（先后顺序由对应 historyCount/historyPage 各自独立完成）
    watcher->setFuture(QtConcurrent::run(m_queryPool, [this, taskIds, filter, offset, limit]() {
        HistoryPageResult result;
        result.count = m_monitorDataService->historyCount(taskIds, filter);
        if (result.count > 0) {
            result.rows = m_monitorDataService->historyPage(taskIds, filter, offset, limit);
        }
        return result;
    }));
}

void DataService::queryReportDataAsync(const QList<qint64> &taskIds,
                                       const MonitorHistoryFilter &filter,
                                       std::function<void(const ReportDataSet &, quint64)> done,
                                       quint64 token)
{
    auto *watcher = new QFutureWatcher<ReportDataSet>(this);
    connect(watcher, &QFutureWatcher<ReportDataSet>::finished, watcher,
            [watcher, done = std::move(done), token]() {
        const ReportDataSet result = watcher->result();
        watcher->deleteLater();
        if (done) {
            done(result, token);
        }
    });
    watcher->setFuture(QtConcurrent::run(m_queryPool, [this, taskIds, filter]() {
        ReportDataSet result;
        // 主表全量（三种数据源都纳，limit 给大值即全量）
        result.rows = m_monitorDataService->historyPage(taskIds, filter, 0, 1000000);
        result.tasks = m_taskRecordService->listByIds(taskIds);
        return result;
    }));
}

QList<HitDetailRow> DataService::monitorHistoryDetails(qint64 mainId, int dataType) const
{
    if (mainId <= 0) {
        return {};
    }
    return m_monitorDataService->historyDetails(mainId, dataType);
}

// ---- 阶段二补充：数据域读取异步化（任务搜索 / 详情弹窗） ----
// 同前：组合放专用池执行、QFutureWatcher 主线程回调、done 用完 deleteLater。

void DataService::queryTaskRecordsAsync(qint64 fromMs, qint64 toMs, qint64 templateId,
                                        std::function<void(const QList<TaskRecordInfo> &, quint64)> done,
                                        quint64 token)
{
    auto *watcher = new QFutureWatcher<QList<TaskRecordInfo>>(this);
    connect(watcher, &QFutureWatcher<QList<TaskRecordInfo>>::finished, watcher,
            [watcher, done = std::move(done), token]() {
        const QList<TaskRecordInfo> result = watcher->result();
        watcher->deleteLater();
        if (done) {
            done(result, token);
        }
    });
    watcher->setFuture(QtConcurrent::run(m_queryPool, [this, fromMs, toMs, templateId]() {
        return m_taskRecordService->list(fromMs, toMs, templateId);
    }));
}

void DataService::queryHistoryDetailsAsync(qint64 mainId, int dataType,
                                           std::function<void(const QList<HitDetailRow> &, quint64)> done,
                                           quint64 token)
{
    auto *watcher = new QFutureWatcher<QList<HitDetailRow>>(this);
    connect(watcher, &QFutureWatcher<QList<HitDetailRow>>::finished, watcher,
            [watcher, done = std::move(done), token]() {
        const QList<HitDetailRow> result = watcher->result();
        watcher->deleteLater();
        if (done) {
            done(result, token);
        }
    });
    watcher->setFuture(QtConcurrent::run(m_queryPool, [this, mainId, dataType]() {
        if (mainId <= 0) {
            return QList<HitDetailRow>();
        }
        return m_monitorDataService->historyDetails(mainId, dataType);
    }));
}

bool DataService::removeMonitorHistoryGroup(qint64 mainId, int dataType)
{
    if (mainId <= 0) {
        return false;
    }
    return m_monitorDataService->removeHistoryGroup(mainId, dataType);
}