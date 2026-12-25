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
    // 按任务 id 集合精确取回（报告页用）：顺序与传入的 ids 保持一致
    QList<TaskRecordInfo> listByIds(const QList<qint64> &ids) const;

private:
    DataManager *m_dm = nullptr;
};

// 扫描命中数据服务：scan_data（关联写入：同频同 BW 合并 + sf 位图 OR）。
class ScanDataService : public QObject
{
    Q_OBJECT
public:
    explicit ScanDataService(DataManager *dm, QObject *parent = nullptr);
    bool addHit(qint64 taskId, const HitSummary &hit, qint64 capturedAtMs);
    // 批量 flush 用（§24）：调用方已持连接并开事务，本方法在该连接上写单条，不参与事务管理
    bool addHitInTxn(const QSqlDatabase &db, qint64 taskId, const HitSummary &hit,
                     const QByteArray &payload, qint64 capturedAtMs);
    QList<HitSummary> hitsForTask(qint64 taskId) const;

private:
    DataManager *m_dm = nullptr;
};

// 重点扫描/重点监测命中服务：primary_monitor_data。
class MonitorDataService : public QObject
{
    Q_OBJECT
public:
    explicit MonitorDataService(DataManager *dm, QObject *parent = nullptr);
    bool addHit(qint64 taskId, const HitSummary &hit, qint64 capturedAtMs);
    // 批量 flush 用（§24）：调用方已持连接并开事务，本方法在该连接上写单条，不参与事务管理
    bool addHitInTxn(const QSqlDatabase &db, qint64 taskId, const HitSummary &hit,
                     const QByteArray &payload, qint64 capturedAtMs);
    QList<HitSummary> hitsForTask(qint64 taskId) const;

    // 统一历史视图（三张主表 UNION ALL，dataType 区分扫描/重点监测/控守；SQL 在 HistoryMapper）。
    // 主表一行 = 同任务内 (freq_hz, bw, sf) 的一条信号；按选中的任务 id 集合查询（可多选）。
    // captureCount（kind=2 行数）与 rxConfirmed 由明细表统计派生。
    int historyCount(const QList<qint64> &taskIds, const MonitorHistoryFilter &filter = {}) const;
    QList<MonitorHistoryRow> historyPage(const QList<qint64> &taskIds,
                                         const MonitorHistoryFilter &filter,
                                         int offset, int limit) const;
    // 某条主表行对应的明细（captured_at 升序逐次展开；dataType 决定查哪张明细表）
    QList<HitDetailRow> historyDetails(qint64 mainId, int dataType) const;
    // 删一条信号：主表行 + 其全部明细（dataType 决定删哪对表）
    bool removeHistoryGroup(qint64 mainId, int dataType);

private:
    DataManager *m_dm = nullptr;
};

// 控守捕获服务：guard_data（命中 + 载荷内容）。
class GuardDataService : public QObject
{
    Q_OBJECT
public:
    explicit GuardDataService(DataManager *dm, QObject *parent = nullptr);
    bool addCapture(qint64 taskId, const HitSummary &hit,
                    const QByteArray &payload, qint64 capturedAtMs);
    // 批量 flush 用（§24）：调用方已持连接并开事务，本方法在该连接上写单条，不参与事务管理
    bool addCaptureInTxn(const QSqlDatabase &db, qint64 taskId, const HitSummary &hit,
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