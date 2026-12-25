#ifndef DATAMANAGER_H
#define DATAMANAGER_H

#include "globalconfig.h"
#include <QObject>
#include <QSqlDatabase>
#include <QString>
#include <QMutex>
#include <QVector>

#include <thread>
#include <unordered_map>

// 数据库角色：配置库（模板/策略/条目，低频写）/ 数据库（会话/命中，高频写）。
enum class DbRole {
    System,   // loraSystem.db
    Data      // loraData.db
};

// 持有数据库连接，按需租借给各 Service；外界不直接碰 QSqlDatabase 细节。
//
// 线程假设：Qt 规定 QSqlDatabase 连接只能在创建它的线程使用。多线程拆分
// （阶段一）后，主线程与 T4 实时业务链会并发落库，因此连接池按调用线程
// 键隔离：每个线程有自己的空闲池，连接一律在本线程内创建/复用/归还，
// 绝不跨线程借用。初始化时仅给调用线程（主线程）预建连接，其余线程
// 首次 acquire 时在各自线程内惰性新建，并带线程唯一前缀，避免连接名
// 在全局注册表中跨线程冲突。
class DataManager : public QObject
{
    Q_OBJECT
public:
    explicit DataManager(QObject *parent = nullptr);

    // 打开双库（exe 旁 db/ 文件夹）并建表（在当前线程预建 poolSizePerDb 份）；任一失败返回 false。
    bool initialize(int poolSizePerDb = GlobalConfig::kDbPoolSizePerRole);

    // 数据库是否可用（initialize 成功后为真；失败时 UI 需显式提示，落库会静默失败）
    bool isReady() const { return m_ready; }

    // 按角色从当前线程的子池租借一个空闲连接（无空闲则在本线程新建）；归还后释放给本线程其他人使用。
    QSqlDatabase acquire(DbRole role);
    void release(const QSqlDatabase &db);

    QString sysDbPath() const { return m_sysPath; }
    QString dataDbPath() const { return m_dataPath; }

private:
    struct Pool {
        QString tag;            // 本线程唯一前缀（连接名 = tag + "sys_"/"data_" + 序号）
        QVector<QString> sys;   // 配置库空闲连接名（本线程创建，仅本线程使用）
        QVector<QString> data;  // 数据库空闲连接名（本线程创建，仅本线程使用）
    };
    // 按当前线程取子池；调用方须已持有 m_mutex。
    Pool &threadPool();

    bool openConnection(const QString &name, DbRole role);
    bool createSystemTables(const QSqlDatabase &db);
    bool createDataTables(const QSqlDatabase &db);

    QString m_sysPath;              // loraSystem.db（配置域）
    QString m_dataPath;             // loraData.db（数据域）
    std::unordered_map<std::thread::id, Pool> m_pools;  // 调用线程 → 子池
    bool m_ready = false;           // initialize 成功后置位
    QMutex m_mutex;
};

#endif // DATAMANAGER_H