// Recording storage. No SDK, QML, provider or transport dependency. MIT.
#include "RecordingStore.hpp"
#include "RecordingThreads.hpp"

#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLockFile>
#include <QtCore/QMutex>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QThread>
#include <QtCore/QUrl>
#include <QtCore/QUuid>
#include <QtCore/QVariant>
#include <QtCore/QWaitCondition>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <deque>
#include <initializer_list>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>
#ifdef Q_OS_LINUX
#include <time.h>
#endif

namespace telemetry::recording {
QString recordingOldPathsWords()
{
    return RecordingStore::tr("This recording is in an older format and is not read or converted. "
                              "Record again to see these values here.");
}

QString recordingNewerWords()
{
    return RecordingStore::tr("This recording was made by a newer version of this program and is not read. "
                              "Open it with that version.");
}
namespace detail {
namespace {
// application_id and user_version as SQLite reads them: read-only, and immutable (the main
// file alone, no -wal, no -shm, no lock) or not (a -wal beside it counts). False when it is
// no database it can open.
bool readIdentity(const QString& path, bool immutable, quint32& application, quint32& version)
{
    const auto name = QStringLiteral("telemetry-recording-header-%1").arg(QUuid::createUuid().toString());
    bool ok = false;
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(QStringLiteral("file:") + QString::fromLatin1(QUrl::toPercentEncoding(path, "/")) +
                           (immutable ? QStringLiteral("?immutable=1") : QString()));
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_OPEN_URI"));
        if (db.open()) {
            QSqlQuery query(db);
            ok = query.exec(QStringLiteral("PRAGMA application_id")) && query.next();
            if (ok) application = quint32(query.value(0).toLongLong());
            ok = ok && query.exec(QStringLiteral("PRAGMA user_version")) && query.next();
            if (ok) version = quint32(query.value(0).toLongLong());
        }
        db.close();
        db = {};
    }
    QSqlDatabase::removeDatabase(name);
    return ok;
}
} // namespace

FileVerdict recordingFileVerdict(const QString& path)
{
    quint32 application = 0, version = 0;
#ifdef Q_OS_WIN
    // The first 100 bytes: application_id at 68 and user_version at 60, big-endian.
    {
        QFile file(extendedLengthPath(path));
        if (!file.open(QIODevice::ReadOnly)) return FileVerdict::Fine;
        const auto head = file.read(100);
        if (head.size() < 100 || !head.startsWith(QByteArray("SQLite format 3\0", 16))) return FileVerdict::Fine;
        const auto be32 = [&](int at) {
            return (quint32(quint8(head[at])) << 24) | (quint32(quint8(head[at + 1])) << 16) |
                   (quint32(quint8(head[at + 2])) << 8) | quint32(quint8(head[at + 3]));
        };
        application = be32(68);
        version = be32(60);
    }
#else
    // Closing any descriptor of a file drops every POSIX lock this process holds on it, the
    // live writer's too: the file is not opened by QFile here but by SQLite, whose own
    // descriptors it keeps for exactly that. Immutable and read-only: nothing is created
    // beside it and nothing is locked.
    if (!QFileInfo(path).isFile() || !readIdentity(path, true, application, version)) return FileVerdict::Fine;
#endif
    // A writer that died before its first checkpoint left the header at 0/0 and the identity in
    // the -wal beside it: SQLite opens it, and a writer's close checkpoints it. Ask through a
    // read-only connection, which cannot checkpoint.
    if (application == 0 && version == 0 && QFileInfo(path + QStringLiteral("-wal")).size() > 0 &&
        !readIdentity(path, false, application, version))
        return FileVerdict::Fine;
    if (application != quint32(0x544c5231)) return FileVerdict::Fine;
    return version >= 1 && version < quint32(recordingVersion) ? FileVerdict::Older
         : version > quint32(recordingVersion) ? FileVerdict::Newer : FileVerdict::Fine;
}

bool holdsDatabase(const QString& path)
{
    auto database = path;
    for (const QLatin1StringView suffix : {QLatin1StringView("-wal"), QLatin1StringView("-shm"), QLatin1StringView("-journal"), QLatin1StringView(".lock")})
        if (path.endsWith(suffix, Qt::CaseInsensitive)) database = path.chopped(suffix.size());
    const QFileInfo file(database);
    if (!file.isFile()) return false;
    // One that is begun this moment has nothing in it yet but its writer's lock beside it.
    if (!file.size()) return QFileInfo::exists(file.canonicalFilePath() + QStringLiteral(".lock"));
#ifndef Q_OS_WIN
    // By SQLite first, for what recordingFileVerdict() says of the writer's locks: what it does not
    // take for a database nobody here has a lock on.
    if (quint32 application = 0, version = 0; readIdentity(database, true, application, version)) return true;
#endif
    QFile head(extendedLengthPath(database));
    return head.open(QIODevice::ReadOnly) && head.read(16) == QByteArray("SQLite format 3\0", 16);
}
} // namespace detail

namespace {
constexpr int applicationId = 0x544c5231; // TLR1
// A series' path: every group, the endpoint and the member, escaped.
constexpr qsizetype maxPath = 2048;
// SQLite's own wait for a locked file. A running recording waits longer than that
// (RecordingLimits::lockedMs), this much at a time.
constexpr int busyMs = 1000;
constexpr int maxLockedMs = 10 * 60 * 1000;
constexpr qint64 maxQueuedBytes = 64 * 1024 * 1024;
// A pause of the disk is over only when the queue is empty again, so the worker has to write
// faster than a long list is read. Each value's readings lie together, so every request touches
// up to 32 pages of the file: many requests in one transaction, the pages in use in memory and
// a rare checkpoint write such a page once where it was written for each reading (README.md has
// the measurements). A transaction ends sooner when nothing waits.
constexpr int transactionRequests = 1024;
constexpr int cacheKiB = 16 * 1024;
constexpr int checkpointPages = 8000; // of 4 KiB: every 32 MB; the -wal goes on to the transaction's end
using Item = std::variant<RecordedSession, RecordedFrame>;
// The longest description leaves room for reads in the queue it waits in.
static_assert(recordingQueueBytes >= recordingDescriptionBytes + 1024 * qint64(sizeof(Item)) &&
              recordingQueueBytes <= maxQueuedBytes);

int width(RecordedScalar scalar)
{
    switch (scalar) {
    case RecordedScalar::Boolean: case RecordedScalar::U8: case RecordedScalar::S8: return 1;
    case RecordedScalar::U16: case RecordedScalar::S16: return 2;
    case RecordedScalar::U32: case RecordedScalar::S32: case RecordedScalar::F32: return 4;
    case RecordedScalar::U64: case RecordedScalar::S64: case RecordedScalar::F64: return 8;
    }
    return 0;
}
// What a session's description weighs, value after value, up to recordingDescriptionBytes.
class Weight final {
public:
    explicit Weight(const RecordedSession& session)
    {
        full_ = !held(session.fingerprint, 1) || !held(session.nativeSession, 2) || !held(session.admission, 2) ||
            !held(session.reason, 2);
    }
    // False, from then on, for the first value that finds no room.
    bool add(const RecordedField& field)
    {
        full_ = full_ || !counted(1, sizeof(RecordedField)) || !held(field.path, 2) || !held(field.unit, 2) ||
            !held(field.low, 1) || !held(field.high, 1) || !held(field.labels, sizeof(RecordedEnumLabel)) ||
            !std::all_of(field.labels.begin(), field.labels.end(),
                         [this](const RecordedEnumLabel& label) { return held(label.name, 2) && held(label.raw, 1); });
        return !full_;
    }
    qint64 bytes() const { return bytes_; }
private:
    bool counted(qsizetype count, qint64 elementBytes)
    {
        if (count < 0 || count > (recordingDescriptionBytes - bytes_) / elementBytes) return false;
        bytes_ += count * elementBytes;
        return true;
    }
    // Retained capacities too: a tiny QString/QVector can still share a large backing
    // allocation after the caller resized it. And the allocation itself, which weighs more than
    // the few letters of an enum's name.
    template <typename Container>
    bool held(const Container& values, qint64 elementBytes)
    {
        const auto count = std::max(values.size(), values.capacity());
        return (!count || counted(1, allocationBytes)) && counted(count, elementBytes);
    }
    static constexpr qint64 allocationBytes = 32; // Qt's header and the heap's
    qint64 bytes_ = sizeof(Item);
    bool full_ = false;
};
qint64 cost(const RecordedSession& session)
{
    Weight weight(session);
    for (const auto& field : session.fields)
        if (!weight.add(field)) break;
    return weight.bytes();
}
qint64 cost(const Item& item)
{
    if (const auto* session = std::get_if<RecordedSession>(&item)) return cost(*session);
    return sizeof(Item);
}
bool valid(const RecordedSession& session)
{
    if (session.key <= 0 || session.utcMs < 0 || session.monotonicNs < 0 ||
        session.nativeSession.isEmpty() || session.nativeSession.size() > 128 ||
        session.admission.isEmpty() || session.admission.size() > 128 ||
        session.reason.isEmpty() || session.reason.size() > 64 ||
        session.fingerprint.isEmpty() || session.fingerprint.size() > 64 ||
        session.fields.isEmpty() || recordableValues(session) != session.fields.size())
        return false;
    QSet<quint64> ids;
    ids.reserve(session.fields.size());
    for (const auto& field : session.fields) {
        // A whole Field is its endpoint; a value inside one is keyed above
        // 2^32, its low word the endpoint. Either is named by its path.
        const bool member = field.id > 0xffffffffu;
        if (member ? quint32(field.id) != field.endpoint || field.id >= (quint64{1} << 51)
                   : field.endpoint != 0 && field.endpoint != field.id)
            return false;
        if (field.path.isEmpty() || field.path.size() > maxPath || !width(field.scalar) || ids.contains(field.id) ||
            (field.enumeration && (field.scalar == RecordedScalar::Boolean ||
                field.scalar == RecordedScalar::F32 || field.scalar == RecordedScalar::F64)))
            return false;
        if (field.labels.size() > 256 || (!field.enumeration && (!field.labels.isEmpty() || field.labelsComplete)))
            return false;
        // A unit of the descriptor's, at most 32 bytes; both bounds or none.
        const bool bounded = !field.low.isEmpty() || !field.high.isEmpty();
        if (field.unit.size() > 32 ||
            (bounded && (field.low.size() != width(field.scalar) || field.high.size() != width(field.scalar))) ||
            ((bounded || !field.unit.isEmpty()) && (field.enumeration || field.scalar == RecordedScalar::Boolean)))
            return false;
        QSet<QByteArray> codes;
        for (const auto& label : field.labels) {
            if (label.raw.size() != width(field.scalar) || label.name.isEmpty() || label.name.size() > 256 || codes.contains(label.raw))
                return false;
            codes.insert(label.raw);
        }
        ids.insert(field.id);
    }
    return true;
}
// The declared width of each frozen field, for the sessions a frame may belong to: kept by the
// owner, to check a frame before it is queued, and by the worker, which comes to a session and to
// the frames before it in the same order. RecordingStore::Widths.
using FieldWidths = std::deque<std::pair<qint64, QHash<quint64, int>>>;
void remember(FieldWidths& widths, const RecordedSession& session)
{
    QHash<quint64, int> declared;
    declared.reserve(session.fields.size());
    for (const auto& field : session.fields) declared.insert(field.id, width(field.scalar));
    widths.emplace_back(session.key, std::move(declared));
    while (widths.size() > std::size_t(recordingOpenSessions)) widths.pop_front();
}
// A session's widths; null for one that is not open.
const QHash<quint64, int>* widthsOf(const FieldWidths& widths, qint64 session)
{
    for (auto at = widths.rbegin(); at != widths.rend(); ++at)
        if (at->first == session) return &at->second;
    return nullptr;
}
bool valid(const RecordedFrame& frame, const FieldWidths& widths)
{
    const auto* declared = widthsOf(widths, frame.session);
    if (!declared) return false;
    if (frame.sequence <= 0 || frame.session <= 0 || frame.cycle < 0 || frame.portion < 0 ||
        frame.startedNs < 0 || frame.completedNs < frame.startedNs || frame.utcMs < 0 ||
        !frame.count || frame.count > frame.rows.size() ||
        (frame.operation != RecordedOperation::FieldRead && frame.operation != RecordedOperation::ReadMany &&
            frame.operation != RecordedOperation::Batch) ||
        // A FieldRead holds one Field, or up to 32 values of one struct or
        // array; so does each frame of a Batch, one Field of it.
        ((frame.operation == RecordedOperation::FieldRead || frame.operation == RecordedOperation::Batch) &&
            frame.count != 1 &&
            !std::all_of(frame.rows.begin(), frame.rows.begin() + frame.count, [&frame](const RecordedRow& row) {
                return row.field > 0xffffffffu && quint32(row.field) == quint32(frame.rows[0].field);
            })) ||
        (frame.disposition != FrameDisposition::Applied && frame.disposition != FrameDisposition::Failed &&
            frame.disposition != FrameDisposition::Drained))
        return false;
    for (int i = 0; i != frame.count; ++i) {
        const auto& row = frame.rows[i];
        if (row.width != 0 && row.width != 1 && row.width != 2 && row.width != 4 && row.width != 8)
            return false;
        const bool failed = row.status != 0 || row.valueStatus != 0 || frame.status != 0 || frame.dispatch != 0 ||
            frame.endpointStatus != 0 || frame.codec != 0 || frame.valueStatus != 0;
        if (failed && row.width != 0)
            return false;
        // What the worker's insertFrame refuses, refused here and not there: a
        // frame the store accepted must never end the run. A sample names a
        // field its session declared, at the width it declared; a row with no
        // value says why (some status), or it is not a row.
        const auto known = declared->constFind(row.field);
        if (known == declared->constEnd() || (row.width && row.width != *known) || (!row.width && !failed))
            return false;
    }
    return true;
}
QString owned(const QString& value)
{
    return QString(value.constData(), value.size());
}
void freeze(RecordedSession& session)
{
    // Implicitly shared values made with fromRawData still borrow the caller's
    // buffer. Copy the actual characters/bytes before crossing the thread.
    session.nativeSession = owned(session.nativeSession);
    session.admission = owned(session.admission);
    session.reason = owned(session.reason);
    session.fingerprint = QByteArray(session.fingerprint.constData(), session.fingerprint.size());
    QVector<RecordedField> fields;
    fields.reserve(session.fields.size());
    for (const auto& field : std::as_const(session.fields)) {
        RecordedField copy{field.id, owned(field.path), field.scalar, field.enumeration};
        copy.labelsComplete = field.labelsComplete;
        copy.endpoint = field.id > 0xffffffffu ? field.endpoint : quint32(field.id);
        copy.labels.reserve(field.labels.size());
        for (const auto& label : field.labels)
            copy.labels.push_back({QByteArray(label.raw.constData(), label.raw.size()), owned(label.name)});
        copy.unit = owned(field.unit);
        copy.low = QByteArray(field.low.constData(), field.low.size());
        copy.high = QByteArray(field.high.constData(), field.high.size());
        fields.push_back(std::move(copy));
    }
    session.fields = std::move(fields);
}
QString checkedDatabase(const RecordingContext& context)
{
    const QFileInfo root(context.folder);
#ifdef Q_OS_WIN
    constexpr auto pathCase = Qt::CaseInsensitive;
#else
    constexpr auto pathCase = Qt::CaseSensitive;
#endif
    if (!root.isDir() || linkedComponent(context.folder) ||
        root.canonicalFilePath().compare(context.folder, pathCase) != 0)
        throw std::runtime_error("The recording's folder is unavailable or contains a linked component.");
    if (!databaseName(context.file))
        throw std::runtime_error("Expected a name ending in .sqlite inside the recording's folder.");
    const auto parts = context.file.split(u'/', Qt::KeepEmptyParts);
    auto path = context.folder;
    for (qsizetype i = 0; i != parts.size(); ++i) {
        path = QDir(path).filePath(parts[i]);
        if (linkedComponent(path)) throw std::runtime_error("A recording path component is linked.");
        const QFileInfo file(path);
        if (i + 1 != parts.size()) {
            if (file.exists() && !file.isDir()) throw std::runtime_error("A recording parent is not a directory.");
            if (!file.exists() && !QDir().mkdir(path)) throw std::runtime_error("Could not create a recording directory.");
        } else if (file.exists() && !file.isFile()) {
            throw std::runtime_error("The recording database is not a regular file.");
        }
    }
    for (const auto* suffix : {"", "-wal", "-shm", "-journal", ".lock"})
        if (linkedComponent(path + QLatin1String(suffix))) throw std::runtime_error("A recording sidecar is linked.");
    return path;
}

class SqlFailure final : public std::runtime_error {
public:
    explicit SqlFailure(const QString& reason, QString code = {})
        : std::runtime_error(reason.toUtf8().constData()), code(std::move(code)) {}
    QString code;
};
// All instances, queries and destruction of this helper stay on the worker thread.
class Sql final {
public:
    explicit Sql(QSqlDatabase& db) : db_(db) {}
    QSqlQuery query(const QString& text, const QVariantList& values = {})
    {
        QSqlQuery result(db_);
        if (!result.prepare(text)) fail(result.lastError());
        for (const auto& value : values) result.addBindValue(value);
        if (!result.exec()) fail(result.lastError());
        return result;
    }
    QSqlQuery prepared(const QString& text)
    {
        QSqlQuery result(db_);
        if (!result.prepare(text)) fail(result.lastError());
        return result;
    }
    // The same statement again, with other values.
    static void run(QSqlQuery& prepared, std::initializer_list<QVariant> values)
    {
        int at = 0;
        for (const auto& value : values) prepared.bindValue(at++, value);
        if (!prepared.exec()) fail(prepared.lastError());
    }
    QVariant scalar(const QString& text, const QVariantList& values = {})
    {
        auto result = query(text, values);
        if (!result.next()) fail(QStringLiteral("A required recording row is missing."));
        return result.value(0);
    }
    void begin() { if (!db_.transaction()) fail(db_.lastError()); }
    // Begins with the file's write lock in hand, so that nothing later in the transaction has
    // to wait for it. A file another program holds is asked for again until lockedMs have
    // passed, or goOn, told how long that has been, says no.
    void begin(int lockedMs, const std::function<bool(qint64)>& goOn)
    {
        QElapsedTimer waited;
        waited.start();
        for (;;) {
            QSqlQuery lock(db_);
            if (lock.exec(QStringLiteral("BEGIN IMMEDIATE"))) return;
            // SQLITE_BUSY, whatever its extended code says beside it.
            const bool held = (lock.lastError().nativeErrorCode().toInt() & 0xff) == 5;
            if (!held || waited.elapsed() >= lockedMs || !goOn(waited.elapsed())) fail(lock.lastError());
        }
    }
    void commit() { if (!db_.commit()) fail(db_.lastError()); }
    [[noreturn]] static void fail(const QString& reason) { throw SqlFailure(reason); }
    [[noreturn]] static void fail(const QSqlError& error) { throw SqlFailure(error.text(), error.nativeErrorCode()); }
private:
    QSqlDatabase& db_;
};

void insertSession(Sql& sql, qint64 run, const RecordedSession& session, FieldWidths& widths)
{
    sql.query(QStringLiteral("INSERT INTO sessions VALUES(?,?,?,?,?,?,?)"),
        {run, session.key, session.nativeSession, session.admission, session.fingerprint,
            session.utcMs, session.monotonicNs});
    for (const auto& field : session.fields) {
        const auto id = qint64(field.id);
        sql.query(QStringLiteral("INSERT INTO fields(run,session,id,path,enumeration,scalar,width,endpoint) "
                                 "VALUES(?,?,?,?,?,?,?,?)"),
            {run, session.key, id, field.path, int(field.enumeration), int(field.scalar), width(field.scalar),
                qint64(field.endpoint)});
        if (!field.unit.isEmpty() || !field.low.isEmpty())
            sql.query(QStringLiteral("INSERT INTO field_limits VALUES(?,?,?,?,?,?)"),
                {run, session.key, id, field.unit.isNull() ? QString(QLatin1StringView("")) : field.unit,
                    field.low.isEmpty() ? QVariant(QMetaType(QMetaType::QByteArray)) : QVariant(field.low),
                    field.high.isEmpty() ? QVariant(QMetaType(QMetaType::QByteArray)) : QVariant(field.high)});
        if (field.enumeration) {
            sql.query(QStringLiteral("INSERT INTO enum_metadata VALUES(?,?,?,?)"),
                {run, session.key, id, int(field.labelsComplete)});
            for (int ordinal = 0; ordinal < field.labels.size(); ++ordinal) {
                const auto& label = field.labels[ordinal];
                sql.query(QStringLiteral("INSERT INTO enum_labels VALUES(?,?,?,?,?,?)"),
                    {run, session.key, id, ordinal, label.raw, label.name});
            }
        }
    }
    sql.query(QStringLiteral("INSERT INTO events(run,session,kind,reason) VALUES(?,?,'session',?)"),
        {run, session.key, session.reason});
    remember(widths, session); // a sample is checked against it without a query
}
// The two statements every frame runs, one of them for each value of it: prepared once.
struct FrameInserts {
    explicit FrameInserts(Sql& sql)
        : batch(sql.prepared(QStringLiteral("INSERT INTO batches VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"))),
          sample(sql.prepared(QStringLiteral("INSERT INTO samples VALUES(?,?,?,?,?,?,?,?)"))) {}
    QSqlQuery batch, sample;
};
void insertFrame(Sql& sql, FrameInserts& inserts, qint64 run, const RecordedFrame& frame, const FieldWidths& widths)
{
    Sql::run(inserts.batch,
        {run, frame.sequence, frame.session, frame.cycle, frame.portion, frame.startedNs,
            frame.completedNs, frame.utcMs, frame.status, frame.dispatch, frame.endpointStatus,
            frame.codec, frame.valueStatus, int(frame.operation), int(frame.disposition)});
    const auto* fields = widthsOf(widths, frame.session);
    if (!fields) Sql::fail(QStringLiteral("A frame names a session that is not open."));
    for (int i = 0; i != frame.count; ++i) {
        const auto& row = frame.rows[i];
        const auto known = fields->constFind(row.field);
        if (known == fields->constEnd())
            Sql::fail(QStringLiteral("A sample names a field its session did not declare."));
        const auto declared = *known;
        if ((row.width && row.width != declared) || (!row.width && row.status == 0 && row.valueStatus == 0 && frame.status == 0 &&
            frame.dispatch == 0 && frame.endpointStatus == 0 && frame.codec == 0 && frame.valueStatus == 0))
            Sql::fail(QStringLiteral("The completed value width/status disagrees with its frozen field definition."));
        const QVariant raw = row.width ? QVariant(QByteArray(reinterpret_cast<const char*>(row.raw.data()), row.width))
            : QVariant(QMetaType(QMetaType::QByteArray));
        // No time of its own: a sample's time is its batch's end (batches.end_ns).
        Sql::run(inserts.sample,
            {run, frame.session, qint64(row.field), frame.sequence, i, row.status, row.valueStatus, raw});
    }
    if (frame.status != 0 || frame.dispatch != 0 || frame.endpointStatus != 0 || frame.codec != 0 ||
        frame.valueStatus != 0 || frame.disposition != FrameDisposition::Applied)
        sql.query(QStringLiteral("INSERT INTO events(run,session,sequence,kind,reason) VALUES(?,?,?,'gap',?)"),
            {run, frame.session, frame.sequence, QStringLiteral("status=%1; dispatch=%2; endpoint=%3; codec=%4; value=%5; disposition=%6")
                .arg(frame.status).arg(frame.dispatch).arg(frame.endpointStatus).arg(frame.codec)
                .arg(frame.valueStatus).arg(int(frame.disposition))});
}
} // namespace

qsizetype recordableValues(const RecordedSession& session)
{
    Weight weight(session);
    const auto counted = std::min(session.fields.size(), qsizetype(recordingValues));
    for (qsizetype i = 0; i != counted; ++i)
        if (!weight.add(session.fields[i])) return i;
    return counted;
}

// SQLite's default Windows VFS takes names up to 1040 bytes (a 1133-character
// path failed with the prefix); its win32-longpath VFS, otherwise the same,
// takes up to 65534 bytes, where Windows itself stops at 32767 characters. A
// VFS is chosen by a URI, so the extended name is percent-encoded into one:
// '#', '%' or '&' in a folder name stays part of the path.
void nameRecordingDatabase(QSqlDatabase& db, const QString& path, const QString& options)
{
#ifdef Q_OS_WIN
    db.setDatabaseName(QStringLiteral("file:") + QString::fromLatin1(QUrl::toPercentEncoding(extendedLengthPath(path))) +
        QStringLiteral("?vfs=win32-longpath"));
    db.setConnectOptions(options.isEmpty() ? QStringLiteral("QSQLITE_OPEN_URI") : options + QStringLiteral(";QSQLITE_OPEN_URI"));
#else
    db.setDatabaseName(path);
    db.setConnectOptions(options);
#endif
}

void detail::nameRecordingFile(QSqlDatabase& db, const QString& path, const QString& options)
{
#ifdef Q_OS_WIN
    db.setDatabaseName(QStringLiteral("file:") + QString::fromLatin1(QUrl::toPercentEncoding(extendedLengthPath(path))) +
        QStringLiteral("?vfs=win32-longpath&immutable=1"));
#else
    db.setDatabaseName(QStringLiteral("file:") + QString::fromLatin1(QUrl::toPercentEncoding(path, "/")) + QStringLiteral("?immutable=1"));
#endif
    db.setConnectOptions(options + QStringLiteral(";QSQLITE_OPEN_URI"));
}

namespace {
bool over(RecordingStore::State state)
{
    return state == RecordingStore::State::Finished || state == RecordingStore::State::Failed;
}
QMutex exitHookLock;
std::function<void()> exitHook;
std::function<qint64()> sleptClock;
qint64 sleptNow()
{
    if (sleptClock) return sleptClock();
#ifdef Q_OS_LINUX
    // Of the two the first alone goes on while the computer sleeps; steady_clock is the second.
    timespec all{}, awake{};
    if (clock_gettime(CLOCK_BOOTTIME, &all) == 0 && clock_gettime(CLOCK_MONOTONIC, &awake) == 0)
        return qint64(all.tv_sec - awake.tv_sec) * 1'000'000'000 + all.tv_nsec - awake.tv_nsec;
#endif
    return 0;
}
// It was stopped before it had its file.
struct NotOpened {};
} // namespace
namespace detail {
void setSleptClock(std::function<qint64()> sleptNs)
{
    sleptClock = std::move(sleptNs);
}
void setWorkerExitHook(std::function<void()> hook)
{
    QMutexLocker lock(&exitHookLock);
    exitHook = std::move(hook);
}
} // namespace detail

struct RecordingStore::Shared {
    QMutex mutex;
    QWaitCondition wake;
    std::deque<Item> queue;
    std::optional<RecordedFrame> reserve;
    RecordingLimits limits;
    Progress progress;
    bool stop = false, destroying = false, notified = false, readyPending = false, finishedPending = false;
    QString stopReason;
    // Nobody is there to stop it any more.
    void abandon()
    {
        QMutexLocker lock(&mutex);
        destroying = true;
        stop = true;
        stopReason = QStringLiteral("owner destroyed before explicit stop");
        wake.wakeOne();
    }
    // Under the mutex: another item finds a place in the queue, by count and by bytes.
    bool room(qint64 bytes) const
    {
        return (!limits.queuedItems || queue.size() < size_t(limits.queuedItems)) &&
            bytes <= limits.queuedBytes - progress.queuedBytes;
    }
};

RecordingStore::RecordingStore(QObject* parent) : QObject(parent), state_(std::make_shared<Shared>()) {}
RecordingStore::~RecordingStore()
{
    state_->abandon();
    detail::end(thread_);
}
RecordingStore::Progress RecordingStore::progress() const
{
    QMutexLocker lock(&state_->mutex);
    return state_->progress;
}
bool RecordingStore::hasCapacity() const
{
    QMutexLocker lock(&state_->mutex);
    return state_->progress.state == State::Recording && state_->room(qint64(sizeof(Item)));
}
bool RecordingStore::start(RecordingContext context, RecordingLimits limits)
{
    Q_ASSERT(QThread::currentThread() == thread());
    // A run that is over has only its thread's exit left: waited for, not refused.
    if (thread_ && thread_->isRunning() && !over(progress().state)) return false;
    detail::end(thread_);
    auto next = std::make_shared<Shared>();
    next->limits = limits;
    const auto uuid = QUuid::fromString(context.runId);
    const auto confidence = context.sourceConfidence;
    if (uuid.isNull() || context.sourceId.isEmpty() || context.sourceId.size() > 256 ||
        context.folder.size() > 32768 || context.file.size() > 512 ||
        (confidence != u"device" && confidence != u"connection-local") ||
        context.startedUtcMs < 0 || context.monotonicOriginNs < 0 || !valid(context.initialSession) ||
        limits.queuedItems < 0 || limits.queuedBytes < qint64(sizeof(Item)) || limits.queuedBytes > maxQueuedBytes ||
        limits.lockedMs < 0 || limits.lockedMs > maxLockedMs || limits.openLockedMs < 0 || limits.openLockedMs > maxLockedMs) {
        next->progress.state = State::Failed;
        next->progress.error = QStringLiteral("Invalid or excessive recording context/limits.");
        state_ = next;
        Q_EMIT changed();
        return false;
    }
    context.runId = uuid.toString(QUuid::WithoutBraces);
    context.folder = owned(context.folder);
    context.file = owned(context.file);
    context.sourceId = owned(context.sourceId);
    context.sourceConfidence = owned(context.sourceConfidence);
    freeze(context.initialSession);
    if (context.runId != run_) {
        run_ = context.runId;
        sleptBefore_ = sleptNow();
        slept_ = 0;
    }
    context.initialSession.monotonicNs += slept();
    widths_.clear();
    remember(widths_, context.initialSession);
    state_ = next;
    next->progress.state = State::Starting;
    thread_ = QThread::create([this, next, context = std::move(context)]() mutable { worker(next, std::move(context)); });
    detail::begin(thread_, [next] { next->abandon(); });
    Q_EMIT changed();
    return true;
}
bool RecordingStore::reset()
{
    Q_ASSERT(QThread::currentThread() == thread());
    const auto state = progress().state;
    if ((thread_ && thread_->isRunning() && !over(state)) ||
        (state != State::Idle && state != State::Finished && state != State::Failed)) return false;
    detail::end(thread_);
    // A notification still queued for the old run finds another state_ and stops.
    state_ = std::make_shared<Shared>();
    widths_.clear();
    Q_EMIT changed();
    return true;
}
qint64 RecordingStore::sleptNs() const
{
    if (run_.isEmpty()) return 0;
    // The two clocks are not read in one moment: a difference of less than that is none.
    const auto now = sleptNow() - sleptBefore_;
    return now - slept_ > 10'000'000 ? now : slept_;
}
bool RecordingStore::beginSession(RecordedSession session)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (!valid(session)) return false;
    freeze(session);
    session.monotonicNs += slept();
    const qint64 bytes = cost(session);
    {
        QMutexLocker lock(&state_->mutex);
        if (state_->progress.state != State::Recording || !state_->room(bytes)) return false;
        remember(widths_, session);
        state_->queue.emplace_back(std::move(session));
        state_->progress.queuedBytes += bytes;
        state_->progress.queuedItems = qsizetype(state_->queue.size());
        state_->wake.wakeOne();
    }
    return true;
}
RecordingStore::Submission RecordingStore::submit(RecordedFrame frame)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (!valid(frame, widths_)) return Submission::Refused;
    const auto asleep = slept();
    frame.startedNs += asleep;
    frame.completedNs += asleep;
    Submission result = Submission::Queued;
    {
        QMutexLocker lock(&state_->mutex);
        auto& progress = state_->progress;
        if (progress.state != State::Recording || frame.sequence <= progress.lastAccepted ||
            progress.accepted == std::numeric_limits<qint64>::max()) return Submission::Refused;
        ++progress.accepted;
        progress.lastAccepted = frame.sequence;
        if (!state_->room(qint64(sizeof(Item)))) {
            state_->reserve = std::move(frame);
            progress.state = State::Draining;
            progress.error = QStringLiteral("Recording capacity reached; terminal frame %1 retained. Stop polling.")
                .arg(progress.lastAccepted);
            state_->stopReason = QStringLiteral("backpressure; retained sequence=%1").arg(progress.lastAccepted);
            state_->stop = true;
            result = Submission::RetainedAtCapacity;
        } else {
            state_->queue.emplace_back(std::move(frame));
            progress.queuedBytes += sizeof(Item);
            progress.queuedItems = qsizetype(state_->queue.size());
        }
        state_->wake.wakeOne();
    }
    notify(state_);
    return result;
}
bool RecordingStore::stop(QString reason)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (reason.isEmpty() || reason.size() > 1024) return false;
    reason = owned(reason);
    {
        QMutexLocker lock(&state_->mutex);
        if (state_->progress.state == State::Draining) return true;
        if (state_->progress.state != State::Recording && state_->progress.state != State::Starting) return false;
        state_->stop = true;
        state_->stopReason = std::move(reason);
        state_->progress.state = State::Draining;
        state_->wake.wakeOne();
    }
    notify(state_);
    return true;
}
void RecordingStore::notify(const std::shared_ptr<Shared>& state)
{
    QMutexLocker lock(&state->mutex);
    if (state->notified || state->destroying) return;
    state->notified = true;
    QMetaObject::invokeMethod(this, [this, state] { deliver(state); }, Qt::QueuedConnection);
}
void RecordingStore::deliver(const std::shared_ptr<Shared>& state)
{
    if (state_ != state) return;
    bool readyPending, finishedPending;
    {
        QMutexLocker lock(&state->mutex);
        state->notified = false;
        readyPending = std::exchange(state->readyPending, false);
        finishedPending = std::exchange(state->finishedPending, false);
    }
    QPointer<RecordingStore> alive(this);
    Q_EMIT changed();
    if (!alive || state_ != state) return;
    if (readyPending && progress().state == State::Recording) Q_EMIT ready();
    if (!alive || state_ != state) return;
    if (finishedPending) Q_EMIT finished();
}

void RecordingStore::worker(const std::shared_ptr<Shared>& state, RecordingContext context)
{
    const auto connectionName = QStringLiteral("telemetry-recording-%1").arg(QUuid::createUuid().toString());
    qint64 transactionFrames = 0, transactionFirst = 0, transactionLast = 0;
    QString failure, nativeErrorCode, path;
    {
        QSqlDatabase db;
        std::unique_ptr<QLockFile> owner;
        try {
            path = checkedDatabase(context);
            owner = std::make_unique<QLockFile>(extendedLengthPath(path) + QStringLiteral(".lock"));
            owner->setStaleLockTime(0);
            if (!owner->tryLock(0)) Sql::fail(QStringLiteral("Another writer owns %1.").arg(path));
            // Revalidate after acquiring ownership, before SQLite creates sidecars.
            if (checkedDatabase(context) != path) Sql::fail(QStringLiteral("The recording path changed."));
            // Before SQLite opens it: opening leaves traces beside a WAL file, and
            // closing one checkpoints into it.
            switch (detail::recordingFileVerdict(path)) {
            case detail::FileVerdict::Older:
                Sql::fail(RecordingStore::tr("%1 is in an older format and is not converted. Move it away to record.")
                              .arg(QFileInfo(path).fileName()));
            case detail::FileVerdict::Newer:
                Sql::fail(RecordingStore::tr("%1 was made by a newer version of this program. Move it away to record.")
                              .arg(QFileInfo(path).fileName()));
            case detail::FileVerdict::Fine: break;
            }
            db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            nameRecordingDatabase(db, path, QStringLiteral("QSQLITE_BUSY_TIMEOUT=%1").arg(busyMs));
            if (!db.open()) Sql::fail(db.lastError());
            Sql sql(db);
            // A file that another program holds is waited for this long, as a pause of the disk, and told.
            const auto begin = [&](int lockedMs, bool opens = false) {
                bool waited = false;
                sql.begin(lockedMs, [&](qint64 ms) {
                    {
                        QMutexLocker lock(&state->mutex);
                        if (state->destroying) return false;
                        if (opens && state->stop) throw NotOpened{};
                        state->progress.lockedMs = ms;
                    }
                    waited = true;
                    notify(state);
                    return true;
                });
                if (!waited) return;
                {
                    QMutexLocker lock(&state->mutex);
                    state->progress.lockedMs = 0;
                }
                notify(state);
            };
            // Nothing is written yet: once nobody has it any more it is opened as ever.
            if (const int openMs = state->limits.openLockedMs; openMs > 0) {
                {
                    QMutexLocker lock(&state->mutex);
                    state->progress.databasePath = path; // what is waited for
                }
                begin(openMs, true);
                if (!db.rollback()) Sql::fail(db.lastError());
            }
            const auto version = sql.scalar(QStringLiteral("PRAGMA user_version")).toInt();
            const auto application = sql.scalar(QStringLiteral("PRAGMA application_id")).toInt();
            if (version == 0 && application == 0) {
                if (sql.scalar(QStringLiteral("SELECT count(*) FROM sqlite_master WHERE name NOT GLOB 'sqlite_*'")).toInt())
                    Sql::fail(QStringLiteral("Refusing an unrelated database without a recording version."));
            } else if (application == applicationId && version >= 1 && version < recordingVersion) {
                // Nothing old is converted: a recording of the older form stays
                // as it is, and a new one needs a file of its own.
                Sql::fail(RecordingStore::tr("%1 is in an older format and is not converted. "
                                             "Move it away to record.")
                              .arg(QFileInfo(path).fileName()));
            } else if (application == applicationId && version > recordingVersion) {
                Sql::fail(RecordingStore::tr("%1 was made by a newer version of this program. Move it away to record.")
                              .arg(QFileInfo(path).fileName()));
            } else if (version != recordingVersion || application != applicationId) {
                Sql::fail(QStringLiteral("Unsupported recording database format."));
            }
            // Validate ownership before this persistent pragma can modify an
            // existing file. An unrelated SQLite database must stay untouched.
            if (sql.scalar(QStringLiteral("PRAGMA journal_mode=WAL")).toString().toLower() != u"wal")
                Sql::fail(QStringLiteral("SQLite did not enable WAL recording."));
            sql.query(QStringLiteral("PRAGMA synchronous=FULL"));
            sql.query(QStringLiteral("PRAGMA foreign_keys=ON"));
            sql.query(QStringLiteral("PRAGMA cache_size=-%1").arg(cacheKiB));
            sql.query(QStringLiteral("PRAGMA wal_autocheckpoint=%1").arg(checkpointPages));
            // Version 7, the compact layout. A run is named by an integer, its UUID
            // kept once in runs. A sample is a row of its own, keyed so that one
            // value's readings are a range of one B-tree (WITHOUT ROWID: the key
            // is the table), with no time of its own and no index beside it: the
            // time is its batch's end, found by the sequence. Operation 3 in
            // batches is a Field of a Batch (WL-6).
            if (version == 0) {
                sql.begin();
                for (const auto* statement : {
                    "CREATE TABLE runs(id INTEGER PRIMARY KEY,uuid TEXT NOT NULL UNIQUE,source TEXT NOT NULL,confidence TEXT NOT NULL,utc INTEGER NOT NULL,origin_ns INTEGER NOT NULL,state TEXT NOT NULL,reason TEXT)",
                    "CREATE TABLE sessions(run INTEGER NOT NULL,key INTEGER NOT NULL,native TEXT NOT NULL,admission TEXT NOT NULL,fingerprint BLOB NOT NULL,utc INTEGER NOT NULL,mono_ns INTEGER NOT NULL,PRIMARY KEY(run,key),FOREIGN KEY(run) REFERENCES runs(id))",
                    "CREATE TABLE fields(run INTEGER NOT NULL,session INTEGER NOT NULL,id INTEGER NOT NULL,path TEXT NOT NULL,enumeration INTEGER NOT NULL,scalar INTEGER NOT NULL,width INTEGER NOT NULL CHECK(width IN(1,2,4,8)),endpoint INTEGER NOT NULL,PRIMARY KEY(run,session,id),FOREIGN KEY(run,session) REFERENCES sessions(run,key))",
                    "CREATE TABLE batches(run INTEGER NOT NULL,sequence INTEGER NOT NULL,session INTEGER NOT NULL,cycle INTEGER NOT NULL,portion INTEGER NOT NULL,start_ns INTEGER NOT NULL,end_ns INTEGER NOT NULL,utc INTEGER NOT NULL,status INTEGER NOT NULL,dispatch INTEGER NOT NULL,endpoint_status INTEGER NOT NULL,codec INTEGER NOT NULL,value_status INTEGER NOT NULL,operation INTEGER NOT NULL,disposition INTEGER NOT NULL,PRIMARY KEY(run,sequence),FOREIGN KEY(run,session) REFERENCES sessions(run,key)) WITHOUT ROWID",
                    "CREATE TABLE samples(run INTEGER NOT NULL,session INTEGER NOT NULL,field INTEGER NOT NULL,sequence INTEGER NOT NULL,ordinal INTEGER NOT NULL,status INTEGER NOT NULL,value_status INTEGER NOT NULL,raw BLOB CHECK(raw IS NULL OR length(raw) IN(1,2,4,8)),PRIMARY KEY(run,session,field,sequence,ordinal),FOREIGN KEY(run,sequence) REFERENCES batches(run,sequence),FOREIGN KEY(run,session,field) REFERENCES fields(run,session,id)) WITHOUT ROWID",
                    "CREATE TABLE events(id INTEGER PRIMARY KEY,run INTEGER NOT NULL,session INTEGER,sequence INTEGER,kind TEXT NOT NULL,reason TEXT NOT NULL,FOREIGN KEY(run) REFERENCES runs(id))",
                    "CREATE TABLE enum_metadata(run INTEGER NOT NULL,session INTEGER NOT NULL,field INTEGER NOT NULL,complete INTEGER NOT NULL CHECK(complete IN(0,1)),PRIMARY KEY(run,session,field),FOREIGN KEY(run,session,field) REFERENCES fields(run,session,id))",
                    "CREATE TABLE enum_labels(run INTEGER NOT NULL,session INTEGER NOT NULL,field INTEGER NOT NULL,ordinal INTEGER NOT NULL CHECK(ordinal>=0 AND ordinal<256),raw BLOB NOT NULL CHECK(length(raw) IN(1,2,4,8)),name TEXT NOT NULL,PRIMARY KEY(run,session,field,ordinal),UNIQUE(run,session,field,raw),FOREIGN KEY(run,session,field) REFERENCES enum_metadata(run,session,field))"})
                    sql.query(QLatin1String(statement));
                sql.query(QStringLiteral("PRAGMA application_id=%1").arg(applicationId));
                sql.query(QStringLiteral("PRAGMA user_version=%1").arg(recordingVersion));
                sql.commit();
            }
            // Made on every open of a version-7 file, when it lacks them (a file this
            // code made has them from its first open). Indexes first: the gap events
            // a plot marks, found without a scan of every event, and a session's
            // batches in time order - the reader reads a time range from batch_end.
            sql.begin();
            sql.query(QStringLiteral("CREATE INDEX IF NOT EXISTS events_gap ON events(run,sequence) WHERE kind='gap'"));
            sql.query(QStringLiteral("CREATE INDEX IF NOT EXISTS batch_end ON batches(run,session,end_ns)"));
            // Why each session began, for the list of the runs (HistoryRun::reason).
            sql.query(QStringLiteral("CREATE INDEX IF NOT EXISTS events_session ON events(run,session) WHERE kind='session'"));
            // And what the device declared for each value (CL-3): a table of
            // its own, apart from the series, so a file made before the table
            // was added to version 7 only lacks it and its rows.
            sql.query(QStringLiteral(
                "CREATE TABLE IF NOT EXISTS field_limits(run INTEGER NOT NULL,session INTEGER NOT NULL,field INTEGER NOT NULL,"
                "unit TEXT NOT NULL,low BLOB,high BLOB,CHECK((low IS NULL)=(high IS NULL)),"
                "PRIMARY KEY(run,session,field),FOREIGN KEY(run,session,field) REFERENCES fields(run,session,id))"));
            sql.commit();
            sql.begin();
            // A run that is in the file goes on: its writer had to stop, and begins again.
            qint64 runKey = 0;
            if (auto known = sql.query(QStringLiteral("SELECT id,source,utc,origin_ns FROM runs WHERE uuid=?"), {context.runId}); known.next()) {
                if (known.value(1).toString() != context.sourceId || known.value(2).toLongLong() != context.startedUtcMs ||
                    known.value(3).toLongLong() != context.monotonicOriginNs)
                    Sql::fail(QStringLiteral("The run is in the file already, and is another one."));
                runKey = known.value(0).toLongLong();
            }
            sql.query(QStringLiteral("UPDATE runs SET state='unclean',reason='previous writer did not stop cleanly' WHERE state='open' AND id<>?"), {runKey});
            if (runKey)
                sql.query(QStringLiteral("UPDATE runs SET state='open',reason=NULL WHERE id=?"), {runKey});
            else
                runKey = sql.query(QStringLiteral("INSERT INTO runs(uuid,source,confidence,utc,origin_ns,state,reason) VALUES(?,?,?,?,?,'open',NULL)"),
                    {context.runId, context.sourceId, context.sourceConfidence, context.startedUtcMs, context.monotonicOriginNs})
                    .lastInsertId().toLongLong();
            FieldWidths widths;
            insertSession(sql, runKey, context.initialSession, widths);
            sql.commit();
            FrameInserts inserts(sql);
            {
                QMutexLocker lock(&state->mutex);
                state->progress.databasePath = path;
                if (!state->stop) { state->progress.state = State::Recording; state->readyPending = true; }
            }
            notify(state);
            // From here on a locked file is a pause of the disk like any other.
            const int lockedMs = state->limits.lockedMs;
            if (lockedMs < busyMs) sql.query(QStringLiteral("PRAGMA busy_timeout=%1").arg(lockedMs));
            bool transaction = false;
            auto commit = [&] {
                if (!transaction) return;
                sql.commit();
                transaction = false;
                {
                    QMutexLocker lock(&state->mutex);
                    state->progress.committed += transactionFrames;
                    if (transactionFrames) state->progress.lastCommitted = transactionLast;
                }
                transactionFrames = transactionFirst = transactionLast = 0;
                notify(state);
            };
            for (;;) {
                std::optional<Item> next;
                {
                    QMutexLocker lock(&state->mutex);
                    if (!state->queue.empty()) {
                        const auto bytes = cost(state->queue.front());
                        next.emplace(std::move(state->queue.front()));
                        state->queue.pop_front();
                        state->progress.queuedBytes -= bytes;
                        state->progress.queuedItems = qsizetype(state->queue.size());
                    } else if (state->reserve) {
                        next.emplace(std::move(*state->reserve));
                        state->reserve.reset();
                    } else if (state->stop) {
                        break;
                    } else if (!transaction) {
                        state->wake.wait(&state->mutex);
                        continue;
                    }
                }
                if (!next) { commit(); continue; }
                const auto* frame = std::get_if<RecordedFrame>(&*next);
                // Named before the file is asked for: a frame that never gets it has failed.
                if (frame) {
                    if (!transactionFrames) transactionFirst = frame->sequence;
                    transactionLast = frame->sequence;
                }
                if (!transaction) { begin(lockedMs); transaction = true; }
                if (!frame) {
                    insertSession(sql, runKey, std::get<RecordedSession>(*next), widths);
                    // Metadata-only producers cannot keep an unbounded SQL
                    // transaction open while never adding a sample frame.
                    commit();
                } else {
                    insertFrame(sql, inserts, runKey, *frame, widths);
                    ++transactionFrames;
                }
                if (transactionFrames >= transactionRequests) commit();
            }
            commit();
            QString reason;
            bool capacityFailure;
            {
                QMutexLocker lock(&state->mutex);
                reason = state->stopReason;
                capacityFailure = !state->progress.error.isEmpty();
            }
            begin(lockedMs);
            sql.query(QStringLiteral("INSERT INTO events(run,kind,reason) VALUES(?,'stop',?)"), {runKey, reason});
            sql.query(QStringLiteral("UPDATE runs SET state=?,reason=? WHERE id=?"),
                {capacityFailure ? QStringLiteral("backpressure") : QStringLiteral("closed"), reason, runKey});
            sql.commit();
            // Commit is the durability acknowledgement. A concurrent reader may keep
            // WAL pages alive; checkpoint progress is not a stronger durability claim.
            sql.query(QStringLiteral("PRAGMA wal_checkpoint(PASSIVE)"));
            db.close();
        } catch (const NotOpened&) {
            // Neither a failure nor a run: the file is as it was.
        } catch (const SqlFailure& error) {
            failure = QString::fromUtf8(error.what()).left(8192);
            nativeErrorCode = error.code.left(128);
            if (db.isOpen()) db.rollback();
        } catch (const std::exception& error) {
            failure = QString::fromUtf8(error.what()).left(8192);
            if (db.isOpen()) db.rollback();
        }
        db.close();
        db = {};
        // Release the process writer lock only after all SQL handles have gone.
        if (QSqlDatabase::contains(connectionName)) QSqlDatabase::removeDatabase(connectionName);
        owner.reset();
    }
    {
        QMutexLocker lock(&state->mutex);
        auto& progress = state->progress;
        progress.lockedMs = 0;
        if (!failure.isEmpty()) {
            progress.error = QStringLiteral("Recording %1 failed: %2").arg(path.isEmpty() ? context.file : path, failure);
            progress.sqlErrorCode = nativeErrorCode;
            if (progress.accepted != progress.committed) {
                progress.failedFrom = transactionFirst;
                if (!progress.failedFrom) {
                    for (const auto& item : state->queue)
                        if (const auto* frame = std::get_if<RecordedFrame>(&item)) { progress.failedFrom = frame->sequence; break; }
                    if (!progress.failedFrom && state->reserve) progress.failedFrom = state->reserve->sequence;
                }
                progress.failedThrough = progress.lastAccepted;
            }
        }
        progress.state = progress.error.isEmpty() ? State::Finished : State::Failed;
        state->queue.clear(); state->reserve.reset();
        progress.queuedBytes = 0; progress.queuedItems = 0;
        state->finishedPending = true;
    }
    notify(state);
    std::function<void()> hold;
    {
        QMutexLocker lock(&exitHookLock);
        hold = exitHook;
    }
    if (hold) hold();
}
} // namespace telemetry::recording
