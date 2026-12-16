#ifndef DATAMANAGER_H
#define DATAMANAGER_H

#include <QObject>
#include <QSqlDatabase>
#include <QString>
#include <QMutex>
#include <QVector>

// 数据库角色：配置库（模板/策略/条目，低频写）/ 数据库（会话/命中，高频写）。
enum class DbRole {
    System,   // loraSystem.db
    Data      // loraData.db
};

// 持有数据库连接，按需租借给各 Service；外界不直接碰 QSqlDatabase 细节。
//
// 线程假设：所有 DB 操作当前只在主线程发生（UI/Service 均为主线程调用）。
// Qt 规定 QSqlDatabase 连接只能在创建它的线程使用——将来命中落库若挂到
// 设备/工作线程，必须改为按线程隔离的连接池，不能直接复用本池。
class DataManager : public QObject
{
    Q_OBJECT
public:
    explicit DataManager(QObject *parent = nullptr);

    // 打开双库（exe 旁 db/ 文件夹）并建表；任一失败返回 false。
    bool initialize(int poolSizePerDb = 4);

    // 数据库是否可用（initialize 成功后为真；失败时 UI 需显式提示，落库会静默失败）
    bool isReady() const { return m_ready; }

    // 按角色租借一个空闲连接（无空闲则新建）；归还后释放给他人使用。
    QSqlDatabase acquire(DbRole role);
    void release(const QSqlDatabase &db);

    QString sysDbPath() const { return m_sysPath; }
    QString dataDbPath() const { return m_dataPath; }

private:
    bool openConnection(const QString &name, DbRole role);
    bool createSystemTables(const QSqlDatabase &db);
    bool createDataTables(const QSqlDatabase &db);

    QString m_sysPath;              // loraSystem.db（配置域）
    QString m_dataPath;             // loraData.db（数据域）
    QVector<QString> m_freeSys;     // 配置库空闲连接名
    QVector<QString> m_freeData;    // 数据库空闲连接名
    bool m_ready = false;           // initialize 成功后置位
    QMutex m_mutex;
};

#endif // DATAMANAGER_H
