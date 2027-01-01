// MIT.
#include "RecordingThreads.hpp"
#include <QtCore/QDateTime>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QMutex>
#include <QtCore/QSysInfo>
#include <QtCore/QThread>
#include <QtCore/QUrl>
#include <QtCore/QUuid>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <map>
#include <utility>

namespace telemetry::recording::detail {
namespace {
struct Running {
    QMutex mutex;
    std::map<QThread*, std::function<void()>> threads;
};
Running& running()
{
    static auto* const all = new Running;
    return *all;
}
// What Qt and SQLite make the first time they are used is made here, in the thread of the caller, in a database that is in
// memory alone: the driver is loaded, and static objects are made. Under exit() that needs a lock which exit() holds itself,
// and a thread that was just at it would be waited for in vain.
void useOnce()
{
    static const bool once = [] {
        const auto name = QStringLiteral("telemetry-recording-once");
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
            db.setDatabaseName(QStringLiteral(":memory:"));
            if (db.open()) {
                QSqlQuery query(db);
                (void)db.transaction();
                (void)query.exec(QStringLiteral("CREATE TABLE t(a,b)"));
                (void)query.prepare(QStringLiteral("INSERT INTO t VALUES(?,?)"));
                query.addBindValue(1);
                query.addBindValue(QByteArray("a"));
                (void)query.exec();
                (void)db.commit();
                (void)query.exec(QStringLiteral("SELECT a,b,'1',NULL FROM t"));
                if (query.next())
                    for (int i = 0; i < 4; ++i) {
                        const auto value = query.value(i);
                        (void)value.toLongLong();
                        (void)value.toInt();
                        (void)value.toBool();
                        (void)value.toString();
                        (void)value.toByteArray();
                    }
                (void)query.exec(QStringLiteral("no statement"));
                (void)query.lastError().text();
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(name);
        // Whose file it is, and where.
        (void)QFileInfo(QDir::tempPath()).canonicalFilePath();
        (void)QUrl::toPercentEncoding(QUuid::createUuid().toString());
        (void)QSysInfo::machineHostName();
        (void)QSysInfo::bootUniqueId();
        (void)QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
        return true;
    }();
    Q_UNUSED(once)
}
} // namespace

void begin(QThread* thread, std::function<void()> tell)
{
    useOnce();
    // Of a program that returns from main() none is left by then: whoever owns one waits for it.
    static const struct Last {
        ~Last()
        {
            QMutexLocker lock(&running().mutex);
            const auto left = running().threads;
            lock.unlock();
            for (const auto& each : left) each.second();
            const QDeadlineTimer until(10000);
            for (const auto& each : left) each.first->wait(until);
        }
    } last;
    {
        QMutexLocker lock(&running().mutex);
        running().threads.emplace(thread, std::move(tell));
    }
    thread->start();
}
void end(QThread*& thread)
{
    if (!thread) return;
    thread->wait();
    {
        QMutexLocker lock(&running().mutex);
        running().threads.erase(thread);
    }
    delete std::exchange(thread, nullptr);
}
} // namespace telemetry::recording::detail
