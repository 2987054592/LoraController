#ifndef DATARECORDS_H
#define DATARECORDS_H

#include <QObject>
#include <QList>

#include "loracommonstruct.h"
#include "tasktemplate.h"

class QSqlDatabase;
class DataManager;

// 任务/会话记录服务：task_record。
class TaskRecordService : public QObject
{
    Q_OBJECT
public:
    explicit TaskRecordService(DataManager *dm, QObject *parent = nullptr);

    // 创建任务记录，返回落库 id；失败返回 -1。
    qint64 create(qint64 templateId, const QString &templateName,
                  TemplateType type, qint64 startedAtMs);
    // 结束/更新任务：status 沿用会话状态，summary 为汇总文本。
    bool finish(qint64 taskId, qint64 finishedAtMs, int status, const QString &summary);

    // 按启动时间区间查任务记录（任务搜索页用；templateId<=0 表示不限模板）。
    // 结果为"最近启动在前"的倒序列表
    QList<TaskRecordInfo> list(qint64 fromMs, qint64 toMs, qint64 templateId = -1) const;

private:
    DataManager *m_dm = nullptr;
};

// 扫描命中数据服务：scan_data（关联写入：同频同 BW 合并 + sf 位图 OR）。
class ScanDataService : public QObject
{
    Q_OBJECT
public:
    explicit ScanDataService(DataManager *dm, QObject *parent = nullptr);
    bool addHit(qint64 taskId, qint64 templateId, const HitSummary &hit, qint64 capturedAtMs);
    QList<HitSummary> hitsForTask(qint64 taskId) const;

private:
    DataManager *m_dm = nullptr;
};

// 重点扫描/监测命中服务：primary_monitor_data。
class MonitorDataService : public QObject
{
    Q_OBJECT
public:
    explicit MonitorDataService(DataManager *dm, QObject *parent = nullptr);
    bool addHit(qint64 taskId, qint64 templateId, const HitSummary &hit, qint64 capturedAtMs);
    QList<HitSummary> hitsForTask(qint64 taskId) const;

    // 历史记录列表（分页在 SQL 里做：COUNT 算页数，LIMIT/OFFSET 取一页）。
    // 列表按"同频同 BW 同 SF"去重，所以删除也按这组键整组删。
    // taskIds 非空时只保留这些任务的行（任务搜索页勾选后的过滤）；
    // 空列表在 SQL 层等于"不过滤"，历史记录页自身保证"没选任务就不查"
    int historyCountByTemplate(qint64 templateId,
                               const QList<qint64> &taskIds = QList<qint64>()) const;
    QList<MonitorHistoryRow> historyPageByTemplate(qint64 templateId, int offset, int limit,
                                                   const QList<qint64> &taskIds = QList<qint64>()) const;
    bool removeHistoryGroup(qint64 templateId, quint32 freqHz, quint8 bw, quint16 sfBit,
                            const QList<qint64> &taskIds = QList<qint64>());

private:
    DataManager *m_dm = nullptr;
};

// 控守捕获服务：guard_data（命中 + 载荷内容）。
class GuardDataService : public QObject
{
    Q_OBJECT
public:
    explicit GuardDataService(DataManager *dm, QObject *parent = nullptr);
    bool addCapture(qint64 taskId, qint64 templateId, const HitSummary &hit,
                    const QByteArray &payload, qint64 capturedAtMs);
    QList<HitSummary> capturesForTask(qint64 taskId) const;

private:
    DataManager *m_dm = nullptr;
};

// Tx 发射记录服务：tx_record。
class TxDataService : public QObject
{
    Q_OBJECT
public:
    explicit TxDataService(DataManager *dm, QObject *parent = nullptr);
    bool addTx(qint64 taskId, qint64 templateId, quint8 deviceId, quint8 chip,
               const TxRequest &req, qint64 sentAtMs);

private:
    DataManager *m_dm = nullptr;
};

#endif // DATARECORDS_H