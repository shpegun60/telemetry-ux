// Deterministic headless controls for the recording store. MIT.
#include <Telemetry/Recording/LocalPath.hpp>
#include <Telemetry/Recording/RecordingStore.hpp>

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTextStream>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QUuid>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <utility>

using namespace telemetry::recording;
namespace {
int checks = 0, failures = 0, warnings = 0;
void check(bool good, const char* expression, int line)
{
    ++checks;
    if (!good) {
        ++failures;
        QTextStream(stderr) << "FAIL " << line << ": " << expression << Qt::endl;
    }
}
#define CHECK(expression) check(bool(expression), #expression, __LINE__)
void messages(QtMsgType type, const QMessageLogContext&, const QString& text)
{
    if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) ++warnings;
    QTextStream(stderr) << text << Qt::endl;
}
bool waitFor(const std::function<bool()>& ready, int timeout = 5000)
{
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < timeout) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
    return ready();
}
bool terminal(RecordingStore& store)
{
    return waitFor([&] {
        const auto state = store.progress().state;
        return state == RecordingStore::State::Finished || state == RecordingStore::State::Failed;
    });
}
bool start(RecordingStore& store, RecordingContext context, RecordingLimits limits = {})
{
    if (!store.start(std::move(context), limits)) return false;
    return waitFor([&] { return store.progress().state != RecordingStore::State::Starting; }) &&
        store.progress().state == RecordingStore::State::Recording;
}
RecordedSession session(qint64 key = 1)
{
    RecordedSession value;
    value.key = key;
    value.nativeSession = QStringLiteral("18446744073709551615");
    value.admission = QString::number(key);
    value.fingerprint = QByteArray::fromHex("0123456789abcdef");
    value.utcMs = 1000 + key;
    value.monotonicNs = 100 + key;
    value.fields = {
        {1, QStringLiteral("Count"), RecordedScalar::U64, false},
        {2, QStringLiteral("measurements/Nan32"), RecordedScalar::F32, false},
        {3, QStringLiteral("measurements/NegativeZero32"), RecordedScalar::F32, false},
        {4, QStringLiteral("measurements/NegativeZero64"), RecordedScalar::F64, false},
        {5, QStringLiteral("config/Mode"), RecordedScalar::U16, true},
        {6, QStringLiteral("measurements/Minimum64"), RecordedScalar::S64, false}};
    return value;
}
RecordingContext context(const QString& root, QString relative = QStringLiteral("devices/local_1/recordings/history.sqlite"))
{
    RecordingContext value;
    value.folder = QFileInfo(root).canonicalFilePath();
    value.file = std::move(relative);
    value.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    value.sourceId = QStringLiteral("local_1");
    value.sourceConfidence = QStringLiteral("connection-local");
    value.startedUtcMs = 1000;
    value.monotonicOriginNs = 100;
    value.initialSession = session();
    return value;
}
RecordedFrame frame(qint64 sequence, qint64 admission = 1)
{
    RecordedFrame value;
    value.sequence = sequence;
    value.session = admission;
    value.cycle = (sequence - 1) / 3;
    value.portion = (sequence - 1) % 3;
    value.startedNs = 200 + sequence * 10;
    value.completedNs = value.startedNs + 5;
    // UTC may move backwards. Ordering remains the explicit monotonic/sequence pair.
    value.utcMs = 2000 - sequence;
    value.count = 6;
    const std::array<QByteArray, 6> bits{
        QByteArray::fromHex("ffffffffffffffff"), QByteArray::fromHex("4523c17f"),
        QByteArray::fromHex("00000080"), QByteArray::fromHex("0000000000000080"),
        QByteArray::fromHex("ffff"), QByteArray::fromHex("0000000000000080")};
    for (int i = 0; i != value.count; ++i) {
        value.rows[i].field = quint32(i + 1);
        value.rows[i].width = quint8(bits[i].size());
        std::copy(bits[i].begin(), bits[i].end(), value.rows[i].raw.begin());
    }
    return value;
}
class Database final {
public:
    explicit Database(const QString& path) : name_(QUuid::createUuid().toString())
    {
        db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name_);
        db_.setDatabaseName(path);
        CHECK(db_.open());
    }
    ~Database()
    {
        db_.close();
        db_ = {};
        QSqlDatabase::removeDatabase(name_);
    }
    QSqlQuery query(const QString& text, const QVariantList& values = {})
    {
        QSqlQuery result(db_);
        const bool prepared = result.prepare(text);
        CHECK(prepared);
        for (const auto& value : values) result.addBindValue(value);
        const bool executed = prepared && result.exec();
        CHECK(executed);
        if (!executed) QTextStream(stderr) << result.lastError().text() << Qt::endl;
        return result;
    }
    QVariant scalar(const QString& text, const QVariantList& values = {})
    {
        auto result = query(text, values);
        CHECK(result.next());
        return result.value(0);
    }
private:
    QString name_;
    QSqlDatabase db_;
};
QByteArray digest(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}
void exactAndSessions(const QString& root)
{
    auto parameters = context(root);
    RecordingStore store;
    int ready = 0, finished = 0;
    QObject::connect(&store, &RecordingStore::ready, &store, [&] { ++ready; });
    QObject::connect(&store, &RecordingStore::finished, &store, [&] { ++finished; });
    CHECK(start(store, parameters));
    CHECK(waitFor([&] { return ready == 1; }));
    auto borrowed = frame(1);
    CHECK(store.submit(borrowed) == RecordingStore::Submission::Queued);
    // The submitted frame is owned. Overwriting the producer's storage must not
    // rewrite U64max, the NaN payload or either signed-zero encoding.
    for (auto& row : borrowed.rows) row.raw.fill(0x55);
    CHECK(store.submit(frame(2)) == RecordingStore::Submission::Queued);
    CHECK(store.submit(frame(2)) == RecordingStore::Submission::Refused);
    auto failed = frame(3);
    failed.status = 19;
    failed.dispatch = 7;
    failed.endpointStatus = 9;
    failed.codec = 4;
    failed.valueStatus = 3;
    failed.disposition = FrameDisposition::Failed;
    for (auto& row : failed.rows) row.width = 0;
    CHECK(store.submit(failed) == RecordingStore::Submission::Queued);
    auto changed = session(2);
    changed.reason = QStringLiteral("watchlist"); // the Watchlist changed while recording
    CHECK(store.beginSession(changed));
    auto drained = frame(4, 2);
    drained.disposition = FrameDisposition::Drained;
    CHECK(store.submit(drained) == RecordingStore::Submission::Queued);
    CHECK(store.stop(QStringLiteral("explicit stop after transport drain")));
    CHECK(terminal(store));
    CHECK(waitFor([&] { return finished == 1; }));
    const auto progress = store.progress();
    CHECK(progress.state == RecordingStore::State::Finished && progress.error.isEmpty());
    CHECK(progress.accepted == 4 && progress.committed == 4 && progress.lastCommitted == 4);
    CHECK(!progress.failedFrom && !progress.failedThrough && !progress.queuedItems && !progress.queuedBytes);
    Database db(progress.databasePath);
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM batches")).toInt() == 4);
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM sessions")).toInt() == 2);
    CHECK(db.scalar(QStringLiteral("SELECT native FROM sessions LIMIT 1")).toString() == QStringLiteral("18446744073709551615"));
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM fields WHERE path='Count' AND id=1")).toInt() == 2);
    auto raw = db.query(QStringLiteral("SELECT raw FROM samples WHERE sequence=1 ORDER BY ordinal"));
    const auto wanted = frame(1);
    for (int i = 0; i != wanted.count; ++i) {
        CHECK(raw.next());
        CHECK(raw.value(0).toByteArray() == QByteArray(reinterpret_cast<const char*>(wanted.rows[i].raw.data()), wanted.rows[i].width));
    }
    CHECK(!raw.next());
    CHECK(db.scalar(QStringLiteral("SELECT raw FROM samples WHERE sequence=1 AND ordinal=0")) ==
        db.scalar(QStringLiteral("SELECT raw FROM samples WHERE sequence=2 AND ordinal=0")));
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM samples WHERE sequence=3 AND raw IS NULL")).toInt() == 6);
    CHECK(db.scalar(QStringLiteral("SELECT dispatch FROM batches WHERE sequence=3")).toInt() == 7 &&
        db.scalar(QStringLiteral("SELECT endpoint_status FROM batches WHERE sequence=3")).toInt() == 9 &&
        db.scalar(QStringLiteral("SELECT codec FROM batches WHERE sequence=3")).toInt() == 4 &&
        db.scalar(QStringLiteral("SELECT value_status FROM batches WHERE sequence=3")).toInt() == 3);
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM events WHERE kind='gap'")).toInt() == 2);
    CHECK(db.scalar(QStringLiteral("SELECT reason FROM events WHERE kind='session' AND session=1")).toString() == QStringLiteral("admission") &&
        db.scalar(QStringLiteral("SELECT reason FROM events WHERE kind='session' AND session=2")).toString() == QStringLiteral("watchlist"));
    // The gap marks and a session's batch ends are indexed.
    CHECK(db.scalar(QStringLiteral("PRAGMA user_version")).toInt() == 7);
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM fields WHERE endpoint=id")).toInt() == 12);
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='index' AND name IN('events_gap','batch_end')")).toInt() == 2);
    // The plans of what the reader asks are checked in ReaderCheck.cpp, on its own statements.
    CHECK(db.scalar(QStringLiteral("SELECT state FROM runs WHERE uuid=?"), {parameters.runId}).toString() == QStringLiteral("closed"));
    CHECK(db.scalar(QStringLiteral("PRAGMA integrity_check")).toString() == QStringLiteral("ok"));
}
void boundedQueue(const QString& root)
{
    RecordingStore store;
    CHECK(start(store, context(root, QStringLiteral("devices/local_1/recordings/bounded.sqlite")), {1, 8192}));
    const auto path = store.progress().databasePath;
    Database blocker(path);
    blocker.query(QStringLiteral("BEGIN IMMEDIATE"));
    RecordingStore::Submission result = RecordingStore::Submission::Queued;
    qint64 sequence = 0;
    while (result == RecordingStore::Submission::Queued && sequence < 16)
        result = store.submit(frame(++sequence));
    CHECK(result == RecordingStore::Submission::RetainedAtCapacity);
    CHECK(sequence >= 2 && sequence <= 3); // one worker frame + ordinary queue + reserve
    const auto retained = store.progress();
    CHECK(retained.accepted == sequence && retained.lastAccepted == sequence);
    CHECK(retained.queuedItems <= 1 && retained.queuedBytes <= 8192);
    CHECK(retained.state == RecordingStore::State::Draining && !retained.error.isEmpty());
    CHECK(!store.hasCapacity());
    CHECK(store.submit(frame(sequence + 1)) == RecordingStore::Submission::Refused);
    bool eventLoopProgressed = false;
    QTimer::singleShot(0, &store, [&] { eventLoopProgressed = true; });
    CHECK(waitFor([&] { return eventLoopProgressed; }, 200));
    blocker.query(QStringLiteral("COMMIT"));
    CHECK(terminal(store));
    const auto done = store.progress();
    CHECK(done.state == RecordingStore::State::Failed && done.error.contains(QStringLiteral("capacity")));
    CHECK(done.accepted == sequence && done.committed == sequence && !done.failedFrom && !done.failedThrough);
    CHECK(blocker.scalar(QStringLiteral("SELECT count(*) FROM batches")).toLongLong() == sequence);
    CHECK(blocker.scalar(QStringLiteral("SELECT max(sequence) FROM batches")).toLongLong() == sequence);
    CHECK(blocker.scalar(QStringLiteral("SELECT state FROM runs")).toString() == QStringLiteral("backpressure"));
}
void itemValueStatus(const QString& root)
{
    RecordingStore store;
    CHECK(start(store, context(root, QStringLiteral("devices/local_1/recordings/item-value-status.sqlite"))));
    auto failedValue = frame(1);
    failedValue.rows[1].valueStatus = 3;
    CHECK(store.submit(failedValue) == RecordingStore::Submission::Refused);
    CHECK(store.progress().accepted == 0);
    failedValue.rows[1].width = 0;
    failedValue.rows[2].status = 4;
    failedValue.rows[2].valueStatus = 7;
    failedValue.rows[2].width = 0;
    CHECK(store.submit(failedValue) == RecordingStore::Submission::Queued);
    CHECK(store.stop() && terminal(store));
    CHECK(store.progress().committed == 1 && store.progress().state == RecordingStore::State::Finished);
    Database db(store.progress().databasePath);
    CHECK(db.scalar(QStringLiteral("SELECT status FROM samples WHERE ordinal=1")).toInt() == 0);
    CHECK(db.scalar(QStringLiteral("SELECT value_status FROM samples WHERE ordinal=1")).toInt() == 3);
    CHECK(db.scalar(QStringLiteral("SELECT raw IS NULL FROM samples WHERE ordinal=1")).toBool());
    CHECK(db.scalar(QStringLiteral("SELECT status FROM samples WHERE ordinal=2")).toInt() == 4);
    CHECK(db.scalar(QStringLiteral("SELECT value_status FROM samples WHERE ordinal=2")).toInt() == 7);
    CHECK(db.scalar(QStringLiteral("SELECT raw IS NULL FROM samples WHERE ordinal=2")).toBool());
    CHECK(db.scalar(QStringLiteral("SELECT value_status FROM batches")).toInt() == 0);
    CHECK(db.scalar(QStringLiteral("SELECT raw FROM samples WHERE ordinal=0")).toByteArray() == QByteArray::fromHex("ffffffffffffffff"));
}
void rawDataOwnership(const QString& root)
{
    auto parameters = context(root, QStringLiteral("devices/local_1/recordings/raw-data.sqlite"));
    {
        RecordingStore initialize;
        CHECK(start(initialize, parameters) && initialize.stop() && terminal(initialize));
    }
    const auto path = QDir(root).filePath(parameters.file);
    Database blocker(path);
    blocker.query(QStringLiteral("BEGIN IMMEDIATE"));
    QString source = QStringLiteral("borrowed-source");
    QString confidence = QStringLiteral("connection-local");
    QString native = QStringLiteral("18446744073709551615");
    QString admission = QStringLiteral("borrowed-admission");
    QString seriesPath = QStringLiteral("borrowed\\.group/BorrowedName");
    QByteArray fingerprint = QByteArray::fromHex("feed0123456789ab");
    QByteArray enumRaw = QByteArray::fromHex("ffff");
    QString enumName = QStringLiteral("FrozenFault");
    enumRaw.detach(); enumName.detach();
    for (auto* buffer : {&source, &confidence, &native, &admission, &seriesPath}) buffer->detach();
    parameters.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    parameters.sourceId = QString::fromRawData(source.constData(), source.size());
    parameters.sourceConfidence = QString::fromRawData(confidence.constData(), confidence.size());
    parameters.initialSession.nativeSession = QString::fromRawData(native.constData(), native.size());
    parameters.initialSession.admission = QString::fromRawData(admission.constData(), admission.size());
    parameters.initialSession.fields[0].path = QString::fromRawData(seriesPath.constData(), seriesPath.size());
    parameters.initialSession.fingerprint = QByteArray::fromRawData(fingerprint.constData(), fingerprint.size());
    parameters.initialSession.fields[4].labels = {{QByteArray::fromRawData(enumRaw.constData(), enumRaw.size()),
        QString::fromRawData(enumName.constData(), enumName.size())}};
    parameters.initialSession.fields[4].labelsComplete = true;
    RecordingStore store;
    CHECK(store.start(parameters));
    // The pre-existing writer prevents the worker from reaching run/session
    // inserts until all caller-owned raw buffers have been overwritten.
    source.fill(u'X'); confidence.fill(u'X'); native.fill(u'X'); admission.fill(u'X');
    seriesPath.fill(u'X'); fingerprint.fill(char(0x55));
    enumRaw.fill(char(0)); enumName.fill(u'X');
    blocker.query(QStringLiteral("COMMIT"));
    CHECK(waitFor([&] { return store.progress().state != RecordingStore::State::Starting; }) &&
        store.progress().state == RecordingStore::State::Recording);
    CHECK(blocker.scalar(QStringLiteral("SELECT source FROM runs WHERE uuid=?"), {parameters.runId}).toString() == QStringLiteral("borrowed-source"));
    CHECK(blocker.scalar(QStringLiteral("SELECT confidence FROM runs WHERE uuid=?"), {parameters.runId}).toString() == QStringLiteral("connection-local"));
    CHECK(blocker.scalar(QStringLiteral("SELECT native FROM sessions WHERE run=(SELECT id FROM runs WHERE uuid=?) AND key=1"), {parameters.runId}).toString() == QStringLiteral("18446744073709551615"));
    CHECK(blocker.scalar(QStringLiteral("SELECT fingerprint FROM sessions WHERE run=(SELECT id FROM runs WHERE uuid=?) AND key=1"), {parameters.runId}).toByteArray() == QByteArray::fromHex("feed0123456789ab"));
    CHECK(blocker.scalar(QStringLiteral("SELECT path FROM fields WHERE run=(SELECT id FROM runs WHERE uuid=?) AND session=1 AND id=1"), {parameters.runId}).toString() == QStringLiteral("borrowed\\.group/BorrowedName"));
    CHECK(blocker.scalar(QStringLiteral("SELECT name FROM enum_labels WHERE run=(SELECT id FROM runs WHERE uuid=?) AND session=1 AND field=5"), {parameters.runId}).toString() == QStringLiteral("FrozenFault"));
    CHECK(blocker.scalar(QStringLiteral("SELECT raw FROM enum_labels WHERE run=(SELECT id FROM runs WHERE uuid=?) AND session=1 AND field=5"), {parameters.runId}).toByteArray() == QByteArray::fromHex("ffff"));
    CHECK(blocker.scalar(QStringLiteral("SELECT complete FROM enum_metadata WHERE run=(SELECT id FROM runs WHERE uuid=?) AND session=1 AND field=5"), {parameters.runId}).toInt() == 1);
    blocker.query(QStringLiteral("BEGIN IMMEDIATE"));
    CHECK(store.submit(frame(1)) == RecordingStore::Submission::Queued);
    auto next = session(2);
    native = QStringLiteral("next-native"); admission = QStringLiteral("next-admission");
    seriesPath = QStringLiteral("next\\.group/NextName");
    fingerprint = QByteArray::fromHex("aabbccddeeff0011");
    for (auto* buffer : {&native, &admission, &seriesPath}) buffer->detach();
    next.nativeSession = QString::fromRawData(native.constData(), native.size());
    next.admission = QString::fromRawData(admission.constData(), admission.size());
    next.fields[0].path = QString::fromRawData(seriesPath.constData(), seriesPath.size());
    next.fingerprint = QByteArray::fromRawData(fingerprint.constData(), fingerprint.size());
    enumRaw = QByteArray::fromHex("ffff"); enumName = QStringLiteral("NewMeaning");
    enumRaw.detach(); enumName.detach();
    next.fields[4].labels = {{QByteArray::fromRawData(enumRaw.constData(), enumRaw.size()),
        QString::fromRawData(enumName.constData(), enumName.size())}};
    CHECK(store.beginSession(next));
    CHECK(store.submit(frame(2, 2)) == RecordingStore::Submission::Queued);
    native.fill(u'Y'); admission.fill(u'Y'); seriesPath.fill(u'Y'); fingerprint.fill(char(0x66));
    enumRaw.fill(char(0)); enumName.fill(u'Y');
    blocker.query(QStringLiteral("COMMIT"));
    CHECK(store.stop() && terminal(store) && store.progress().committed == 2);
    CHECK(blocker.scalar(QStringLiteral("SELECT native FROM sessions WHERE run=(SELECT id FROM runs WHERE uuid=?) AND key=2"), {parameters.runId}).toString() == QStringLiteral("next-native"));
    CHECK(blocker.scalar(QStringLiteral("SELECT admission FROM sessions WHERE run=(SELECT id FROM runs WHERE uuid=?) AND key=2"), {parameters.runId}).toString() == QStringLiteral("next-admission"));
    CHECK(blocker.scalar(QStringLiteral("SELECT fingerprint FROM sessions WHERE run=(SELECT id FROM runs WHERE uuid=?) AND key=2"), {parameters.runId}).toByteArray() == QByteArray::fromHex("aabbccddeeff0011"));
    CHECK(blocker.scalar(QStringLiteral("SELECT path FROM fields WHERE run=(SELECT id FROM runs WHERE uuid=?) AND session=2 AND id=1"), {parameters.runId}).toString() == QStringLiteral("next\\.group/NextName"));
    CHECK(blocker.scalar(QStringLiteral("SELECT name FROM enum_labels WHERE run=(SELECT id FROM runs WHERE uuid=?) AND session=2 AND field=5"), {parameters.runId}).toString() == QStringLiteral("NewMeaning"));
    CHECK(blocker.scalar(QStringLiteral("SELECT name FROM enum_labels WHERE run=(SELECT id FROM runs WHERE uuid=?) AND session=1 AND field=5"), {parameters.runId}).toString() == QStringLiteral("FrozenFault"));
    auto invalidLabels = context(root);
    invalidLabels.initialSession.fields[4].labels = {{QByteArray::fromHex("01"), QStringLiteral("wrong width")}};
    RecordingStore invalidWidth; CHECK(!invalidWidth.start(invalidLabels));
    invalidLabels.initialSession.fields[4].labels = {
        {QByteArray::fromHex("ffff"), QStringLiteral("first")}, {QByteArray::fromHex("ffff"), QStringLiteral("duplicate")}};
    RecordingStore duplicateLabel; CHECK(!duplicateLabel.start(invalidLabels));
    // The two bounds of one session, said by recordableValues() and kept by start(): the values
    // of a full Watchlist, and 2 KiB of description for each of them (paths of 2,048 characters
    // weigh twice that, borrowed characters like owned ones).
    const auto list = [&](qsizetype count, qsizetype characters) {
        auto wide = context(root, QStringLiteral("devices/local_1/recordings/list-%1-%2.sqlite").arg(count).arg(characters));
        static const QString rawPath(2048, u'P');
        wide.initialSession.fields.clear();
        wide.initialSession.fields.reserve(count);
        for (qsizetype id = 1; id <= count; ++id)
            wide.initialSession.fields.push_back({quint64(id), QString::fromRawData(rawPath.constData(), characters),
                                                  RecordedScalar::U64, false});
        return wide;
    };
    CHECK(recordingValues == 8192 && recordableValues(list(recordingValues, 200).initialSession) == recordingValues);
    CHECK(recordableValues(list(recordingValues + 1, 200).initialSession) == recordingValues);
    RecordingStore tooMany;
    CHECK(!tooMany.start(list(recordingValues + 1, 200)) && tooMany.progress().state == RecordingStore::State::Failed);
    const auto taken = recordableValues(list(recordingValues, 2048).initialSession);
    CHECK(taken > 3000 && taken < 4096);
    RecordingStore tooLong;
    CHECK(!tooLong.start(list(taken + 1, 2048)) && tooLong.progress().state == RecordingStore::State::Failed);
    RecordingStore longest;
    CHECK(start(longest, list(taken, 2048)));
    // And such a list waits in the queue whole, with reads beside it, when it replaces one that
    // is being recorded.
    {
        Database held(longest.progress().databasePath);
        held.query(QStringLiteral("BEGIN IMMEDIATE"));
        auto again = list(taken, 2048).initialSession;
        again.key = 2;
        CHECK(longest.beginSession(again));
        for (int sequence = 1; sequence <= 5000; ++sequence) {
            auto read = frame(sequence, 2);
            read.count = 1;
            read.utcMs = 2000 + sequence;
            CHECK(longest.submit(read) == RecordingStore::Submission::Queued);
        }
        held.query(QStringLiteral("ROLLBACK"));
    }
    CHECK(longest.stop() && waitFor([&] { return longest.progress().state != RecordingStore::State::Draining; }, 60000));
    CHECK(longest.progress().state == RecordingStore::State::Finished && longest.progress().committed == 5000);
}
void writeFailureAndRestart(const QString& root)
{
    auto parameters = context(root, QStringLiteral("devices/local_1/recordings/failure.sqlite"));
    {
        RecordingStore store;
        CHECK(start(store, parameters));
        CHECK(store.submit(frame(1)) == RecordingStore::Submission::Queued);
        CHECK(waitFor([&] { return store.progress().committed == 1; }));
        Database db(store.progress().databasePath);
        db.query(QStringLiteral("CREATE TRIGGER refuse_second BEFORE INSERT ON batches WHEN NEW.sequence=2 BEGIN SELECT RAISE(ABORT,'controlled write refusal'); END"));
        CHECK(store.submit(frame(2)) == RecordingStore::Submission::Queued);
        CHECK(terminal(store));
        const auto failed = store.progress();
        CHECK(failed.state == RecordingStore::State::Failed && failed.error.contains(QStringLiteral("controlled write refusal")));
        CHECK(!failed.sqlErrorCode.isEmpty());
        CHECK(failed.accepted == 2 && failed.committed == 1 && failed.lastCommitted == 1);
        CHECK(failed.failedFrom == 2 && failed.failedThrough == 2);
        CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM batches")).toInt() == 1);
        CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM samples")).toInt() == 6);
        db.query(QStringLiteral("DROP TRIGGER refuse_second"));
    }
    const auto firstRun = parameters.runId;
    parameters.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    RecordingStore restarted;
    CHECK(start(restarted, parameters));
    CHECK(restarted.stop());
    CHECK(terminal(restarted));
    Database db(restarted.progress().databasePath);
    CHECK(db.scalar(QStringLiteral("SELECT state FROM runs WHERE uuid=?"), {firstRun}).toString() == QStringLiteral("unclean"));
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM batches")).toInt() == 1);
    CHECK(db.scalar(QStringLiteral("PRAGMA integrity_check")).toString() == QStringLiteral("ok"));
}
// A pause of the disk: another connection holds the file's write lock while frames go on coming
// at a rate of a real device, paced by the clock. How many of `count` were taken.
int submitPaced(RecordingStore& store, int perSecond, qint64 first, int count)
{
    QElapsedTimer elapsed;
    elapsed.start();
    int taken = 0;
    while (taken < count) {
        const auto due = std::min<qint64>(count, elapsed.elapsed() * perSecond / 1000);
        while (taken < due) {
            auto next = frame(first + taken);
            next.utcMs = 2000 + first + taken; // frame()'s own falls below zero past 2,000
            if (store.submit(next) != RecordingStore::Submission::Queued) return taken;
            ++taken;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        QThread::msleep(1);
    }
    return taken;
}
// With the limits a program gets by asking for none: 3 s without the disk at 1,000 requests a
// second (2,048 values with nothing between the reads), and 2.5 s at 32 (1,024 values once a
// second), longer than SQLite's own wait of 1 s. Nothing is lost and the recording goes on.
void pauseOfTheDisk(const QString& root)
{
    for (const auto& [perSecond, count] : {std::pair{1000, 3000}, std::pair{32, 80}}) {
        RecordingStore store;
        CHECK(start(store, context(root, QStringLiteral("devices/local_1/recordings/pause-%1.sqlite").arg(perSecond))));
        Database blocker(store.progress().databasePath);
        blocker.query(QStringLiteral("BEGIN IMMEDIATE"));
        // And the owner is told how long the file has been waited for.
        qint64 waited = 0;
        const auto told = QObject::connect(&store, &RecordingStore::changed, &store, [&] {
            waited = std::max(waited, store.progress().lockedMs);
        });
        const int taken = submitPaced(store, perSecond, 1, count);
        CHECK(taken == count);
        const auto held = store.progress();
        CHECK(waited >= 1000 && held.lockedMs >= waited);
        QObject::disconnect(told);
        CHECK(held.state == RecordingStore::State::Recording && held.committed == 0 && held.error.isEmpty());
        QTextStream(stdout) << "pause of the disk at " << perSecond << " frames/s: " << taken << " of " << count
                            << " frames taken, " << held.queuedBytes << " bytes waiting; " << held.error << Qt::endl;
        blocker.query(QStringLiteral("COMMIT"));
        CHECK(waitFor([&] {
            return store.progress().committed == count || store.progress().state != RecordingStore::State::Recording;
        }, 60000) && store.progress().committed == count && store.progress().lockedMs == 0);
        // And it goes on, at the same rate.
        CHECK(submitPaced(store, perSecond, count + 1, 10) == 10);
        CHECK(store.stop() && terminal(store));
        const auto done = store.progress();
        CHECK(done.state == RecordingStore::State::Finished && done.committed == count + 10 && !done.failedFrom);
        CHECK(blocker.scalar(QStringLiteral("SELECT count(*) FROM batches")).toInt() == count + 10);
        CHECK(blocker.scalar(QStringLiteral("SELECT count(*) FROM events WHERE kind='gap'")).toInt() == 0);
    }
}
// What waited has to be written faster than the reads go on, or the queue fills after the pause.
// That is told by the bytes written, not by a clock. Once the recording has some length each
// value's readings lie on pages of their own, and written in short transactions such a page
// goes to the disk for almost every reading. Another reader keeps the -wal file from starting
// over, so that its size is all that was written.
void backlogIsWrittenOnce(const QString& root)
{
    constexpr int values = 1024, earlier = 4096, requests = 2048;
    auto wide = context(root, QStringLiteral("devices/local_1/recordings/backlog.sqlite"));
    wide.initialSession.fields.clear();
    for (int i = 0; i != values; ++i)
        wide.initialSession.fields.push_back({quint64(i) + 1, QStringLiteral("load/V%1").arg(i), RecordedScalar::F32, false});
    RecordingStore store;
    CHECK(start(store, wide));
    const auto path = store.progress().databasePath;
    Database snapshot(path), blocker(path);
    snapshot.query(QStringLiteral("BEGIN"));
    CHECK(snapshot.scalar(QStringLiteral("SELECT count(*) FROM runs")).toInt() == 1);
    const auto written = [&] { return QFileInfo(path + QStringLiteral("-wal")).size(); };
    qint64 before = 0;
    for (int n = 1; n <= earlier + requests; ++n) {
        if (n == earlier + 1) {
            CHECK(waitFor([&] { return store.progress().committed == earlier; }, 60000));
            before = written();
            blocker.query(QStringLiteral("BEGIN IMMEDIATE"));
        }
        RecordedFrame next;
        next.sequence = n;
        next.session = 1;
        next.cycle = (n - 1) / (values / 32);
        next.portion = (n - 1) % (values / 32);
        next.startedNs = 200 + n * 10;
        next.completedNs = next.startedNs + 5;
        next.utcMs = 2000 + n;
        next.count = 32;
        for (int i = 0; i != next.count; ++i) {
            next.rows[i].field = quint64(next.portion * 32 + i) + 1;
            next.rows[i].width = 4;
        }
        CHECK(store.submit(next) == RecordingStore::Submission::Queued);
    }
    blocker.query(QStringLiteral("ROLLBACK"));
    CHECK(waitFor([&] { return store.progress().committed == earlier + requests; }, 60000));
    const auto bytes = written() - before;
    QTextStream(stdout) << requests << " requests of 32 values that waited: " << bytes / 1024 << " KiB written, "
                        << bytes / (requests * 32) << " bytes a value" << Qt::endl;
    CHECK(bytes > 0 && bytes < 32 * 1024 * 1024);
    snapshot.query(QStringLiteral("COMMIT"));
    CHECK(store.stop() && terminal(store) && store.progress().state == RecordingStore::State::Finished);
    CHECK(snapshot.scalar(QStringLiteral("SELECT count(*) FROM samples")).toInt() == (earlier + requests) * 32);
}
// A run whose list changes again and again does not keep every list it had: a frame belongs to one
// of the last recordingOpenSessions of them, a late one too, and is refused for an older one. What
// a list with names of enums weighs has their allocations in it.
void manySessions(const QString& root)
{
    RecordingStore store;
    CHECK(start(store, context(root, QStringLiteral("devices/local_1/recordings/sessions.sqlite"))));
    CHECK(store.submit(frame(1)) == RecordingStore::Submission::Queued);
    for (qint64 key = 2; key <= 9; ++key) CHECK(store.beginSession(session(key)));
    qint64 sequence = 1;
    int taken = 0;
    for (qint64 key = 1; key <= 9; ++key) taken += store.submit(frame(++sequence, key)) == RecordingStore::Submission::Queued;
    QTextStream(stdout) << "nine sessions of one run: frames of " << taken << " of them are taken" << Qt::endl;
    CHECK(taken == 4 && store.submit(frame(20, 5)) == RecordingStore::Submission::Refused &&
          store.submit(frame(20, 6)) == RecordingStore::Submission::Queued);
    CHECK(store.stop() && terminal(store) && store.progress().state == RecordingStore::State::Finished && store.progress().error.isEmpty());

    auto named = session(1);
    named.fields.clear();
    constexpr int values = 100, names = 24;
    for (int i = 0; i < values; ++i) {
        RecordedField field{quint64(i) + 1, QStringLiteral("load/%1").arg(i), RecordedScalar::U8, true};
        for (int code = 0; code < names; ++code) field.labels.push_back({QByteArray(1, char(code)), QStringLiteral("on%1").arg(code)});
        field.labelsComplete = true;
        named.fields.push_back(field);
    }
    RecordingStore waiting;
    CHECK(start(waiting, context(root, QStringLiteral("devices/local_1/recordings/names.sqlite"))));
    Database blocker(waiting.progress().databasePath);
    blocker.query(QStringLiteral("BEGIN IMMEDIATE"));
    CHECK(waiting.submit(frame(1)) == RecordingStore::Submission::Queued && waitFor([&] { return waiting.progress().queuedItems == 0; }));
    named.key = 2;
    CHECK(waiting.beginSession(named));
    // Two allocations a name, each with Qt's header of 16 bytes and the heap's own.
    const auto weighed = waiting.progress().queuedBytes, least = qint64(values) * names * qint64(sizeof(RecordedEnumLabel) + 2 * 24);
    QTextStream(stdout) << values * names << " names of enums weigh " << weighed << " bytes, at least " << least << " in memory" << Qt::endl;
    CHECK(weighed >= least);
    blocker.query(QStringLiteral("ROLLBACK"));
    CHECK(waiting.stop() && terminal(waiting) && waiting.progress().error.isEmpty());
}
// A file locked for good ends the recording once its wait is over, with SQLite's own words.
void blockedWriter(const QString& root)
{
    RecordingLimits brief;
    brief.lockedMs = 300;
    RecordingStore store;
    CHECK(start(store, context(root, QStringLiteral("devices/local_1/recordings/locked.sqlite")), brief));
    Database blocker(store.progress().databasePath);
    blocker.query(QStringLiteral("BEGIN IMMEDIATE"));
    int ticks = 0;
    QTimer responsive;
    responsive.setInterval(5);
    QObject::connect(&responsive, &QTimer::timeout, &store, [&] { ++ticks; });
    responsive.start();
    CHECK(store.submit(frame(1)) == RecordingStore::Submission::Queued);
    CHECK(terminal(store)); // a real lock; not a simulated disk-full claim
    responsive.stop();
    const auto failed = store.progress();
    CHECK(ticks > 0);
    CHECK(failed.state == RecordingStore::State::Failed && failed.error.contains(QStringLiteral("locked"), Qt::CaseInsensitive));
    CHECK(failed.sqlErrorCode == QStringLiteral("5") && failed.lockedMs == 0);
    CHECK(failed.accepted == 1 && failed.committed == 0 && failed.failedFrom == 1 && failed.failedThrough == 1);
    blocker.query(QStringLiteral("ROLLBACK"));
    CHECK(blocker.scalar(QStringLiteral("SELECT count(*) FROM batches")).toInt() == 0);
    // An owner that goes does not wait the whole of it: with the 30 s of the defaults the
    // store is gone after SQLite's own wait of a second.
    {
        auto leaving = std::make_unique<RecordingStore>();
        CHECK(start(*leaving, context(root, QStringLiteral("devices/local_1/recordings/leaving.sqlite"))));
        Database held(leaving->progress().databasePath);
        held.query(QStringLiteral("BEGIN IMMEDIATE"));
        CHECK(leaving->submit(frame(1)) == RecordingStore::Submission::Queued);
        CHECK(waitFor([&] { return leaving->progress().queuedItems == 0; }));
        QElapsedTimer elapsed;
        elapsed.start();
        leaving.reset();
        CHECK(elapsed.elapsed() < RecordingLimits{}.lockedMs / 2);
        held.query(QStringLiteral("ROLLBACK"));
    }
    for (const int bad : {-1, 10 * 60 * 1000 + 1}) {
        RecordingLimits wrong;
        wrong.lockedMs = bad;
        RecordingStore refused;
        CHECK(!refused.start(context(root, QStringLiteral("devices/local_1/recordings/wrong.sqlite")), wrong));
    }
}
void lifetime(const QString& root)
{
    RecordingStore stopAtReady;
    int ready = 0;
    QObject::connect(&stopAtReady, &RecordingStore::ready, &stopAtReady, [&] { ++ready; });
    QObject::connect(&stopAtReady, &RecordingStore::changed, &stopAtReady, [&] {
        if (stopAtReady.progress().state == RecordingStore::State::Recording) CHECK(stopAtReady.stop());
    });
    CHECK(stopAtReady.start(context(root, QStringLiteral("devices/local_1/recordings/stop-ready.sqlite"))));
    CHECK(terminal(stopAtReady) && ready == 0 && stopAtReady.progress().state == RecordingStore::State::Finished);
    QString deletedPath;
    QPointer<RecordingStore> direct = new RecordingStore;
    QObject::connect(direct, &RecordingStore::changed, direct, [&] {
        if (direct && direct->progress().state == RecordingStore::State::Recording) {
            deletedPath = direct->progress().databasePath;
            delete direct.data();
        }
    });
    CHECK(direct->start(context(root, QStringLiteral("devices/local_1/recordings/deleted-ready.sqlite"))));
    CHECK(waitFor([&] { return direct.isNull(); }) && !deletedPath.isEmpty());
    if (direct) delete direct.data();
    { Database db(deletedPath); CHECK(db.scalar(QStringLiteral("SELECT state FROM runs")).toString() == QStringLiteral("closed")); }
    QString path;
    {
        RecordingStore owner;
        CHECK(start(owner, context(root, QStringLiteral("devices/local_1/recordings/destructor.sqlite"))));
        path = owner.progress().databasePath;
        CHECK(owner.submit(frame(1)) == RecordingStore::Submission::Queued);
        // Final safeguard joins/drains; ordinary host close must use stop+finished.
    }
    Database db(path);
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM batches")).toInt() == 1);
    CHECK(db.scalar(QStringLiteral("SELECT reason FROM runs")).toString().contains(QStringLiteral("owner destroyed")));
}
void refusals(const QString& root)
{
    auto parameters = context(root, QStringLiteral("devices/local_1/recordings/refusals.sqlite"));
    RecordingStore owner;
    CHECK(start(owner, parameters));
    RecordingStore second;
    parameters.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    CHECK(second.start(parameters));
    CHECK(terminal(second));
    CHECK(second.progress().state == RecordingStore::State::Failed && second.progress().error.contains(QStringLiteral("Another writer")));
    auto invalid = frame(1);
    invalid.rows[0].width = 3;
    CHECK(owner.submit(invalid) == RecordingStore::Submission::Refused && owner.progress().accepted == 0);
    CHECK(owner.stop());
    CHECK(terminal(owner));
    // A name inside the folder, as a host likes it; nothing that leaves it or
    // that Windows takes for another file.
    for (const auto* good : {"measurements.sqlite", "2026/12/Pump 3 (b).sqlite", "devices/local_1/recordings/a.sqlite"})
        CHECK(databaseName(QString::fromLatin1(good)));
    for (const auto* bad : {"", ".sqlite", "a.db", "/a.sqlite", "C:/a.sqlite", "a//b.sqlite", "../a.sqlite", "a/../b.sqlite", "./a.sqlite",
                            "a\\b.sqlite", "a./b.sqlite", "a /b.sqlite", "a?.sqlite", "a/b.sqlite/"})
        CHECK(!databaseName(QString::fromLatin1(bad)));
    {
        RecordingStore plain;
        CHECK(start(plain, context(root, QStringLiteral("2026/Pump 3.sqlite"))) && plain.stop() && terminal(plain));
        CHECK(plain.progress().state == RecordingStore::State::Finished &&
              QFileInfo(QDir(root).filePath(QStringLiteral("2026/Pump 3.sqlite"))).isFile());
    }
    auto traversal = context(root, QStringLiteral("../escape.sqlite"));
    RecordingStore outside;
    CHECK(outside.start(traversal));
    CHECK(terminal(outside) && outside.progress().state == RecordingStore::State::Failed);
    CHECK(!QFileInfo::exists(QDir(root).filePath(QStringLiteral("../escape.sqlite"))));
    const auto directory = QDir(root).filePath(QStringLiteral("devices/local_1/recordings/directory.sqlite"));
    CHECK(QDir().mkdir(directory));
    RecordingStore notFile;
    CHECK(notFile.start(context(root, QStringLiteral("devices/local_1/recordings/directory.sqlite"))));
    CHECK(terminal(notFile) && notFile.progress().state == RecordingStore::State::Failed && QFileInfo(directory).isDir());
    const auto unrelatedPath = QDir(root).filePath(QStringLiteral("devices/local_1/recordings/unrelated.sqlite"));
    { Database unrelated(unrelatedPath); unrelated.query(QStringLiteral("CREATE TABLE existing(value TEXT)")); }
    const auto before = digest(unrelatedPath);
    RecordingStore unrelated;
    CHECK(unrelated.start(context(root, QStringLiteral("devices/local_1/recordings/unrelated.sqlite"))));
    CHECK(terminal(unrelated) && unrelated.progress().state == RecordingStore::State::Failed);
    CHECK(!before.isEmpty() && digest(unrelatedPath) == before);
    // A view-only database is not an empty recording file. SQLite-internal
    // filtering must also treat '_' literally (LIKE would match sqliteX...).
    for (const auto& fixture : std::array<std::pair<QString, QString>, 2>{
             std::pair{QStringLiteral("view-only"), QStringLiteral("CREATE VIEW user_report AS SELECT 1 AS value")},
             std::pair{QStringLiteral("similar-prefix"), QStringLiteral("CREATE TABLE sqliteXreport(value TEXT)")}}) {
        const auto relative = QStringLiteral("devices/local_1/recordings/%1.sqlite").arg(fixture.first);
        const auto path = QDir(root).filePath(relative);
        { Database existing(path); existing.query(fixture.second); }
        const auto original = digest(path);
        RecordingStore refused;
        CHECK(refused.start(context(root, relative)));
        CHECK(terminal(refused) && refused.progress().state == RecordingStore::State::Failed);
        CHECK(!original.isEmpty() && digest(path) == original);
        Database unchanged(path);
        CHECK(unchanged.scalar(QStringLiteral("PRAGMA user_version")).toInt() == 0);
        CHECK(unchanged.scalar(QStringLiteral("PRAGMA application_id")).toInt() == 0);
        CHECK(unchanged.scalar(QStringLiteral("SELECT count(*) FROM sqlite_master WHERE name NOT GLOB 'sqlite_*'")).toInt() == 1);
    }
    // Declared names can be small while retaining an excessive backing buffer.
    auto excessive = context(root);
    excessive.initialSession.fields[0].path.reserve(recordingDescriptionBytes / 2);
    RecordingStore huge;
    CHECK(!huge.start(excessive) && huge.progress().state == RecordingStore::State::Failed);
#ifndef Q_OS_WIN
    const auto linkedParent = QDir(root).filePath(QStringLiteral("devices/linked"));
    const auto target = QDir(root).filePath(QStringLiteral("link-target"));
    CHECK(QDir().mkdir(target) && QFile::link(target, linkedParent));
    RecordingStore linked;
    CHECK(linked.start(context(root, QStringLiteral("devices/linked/recordings/history.sqlite"))));
    CHECK(terminal(linked) && linked.progress().state == RecordingStore::State::Failed);
    CHECK(!QFileInfo::exists(QDir(target).filePath(QStringLiteral("recordings"))));
#endif
}
} // namespace

// A value inside a struct or array Field is a series of its own: its key is
// the endpoint | (1 + leaf ordinal) << 32, its path names it to the member
// ("device/Config.Gain"), and one FieldRead may carry up to 32 of one Field's
// values.
constexpr quint64 memberKey(quint32 endpoint, quint32 ordinal) { return endpoint | (quint64{ordinal} + 1) << 32; }
void memberSeries(const QString& root)
{
    auto parameters = context(root, QStringLiteral("devices/local_1/recordings/members.sqlite"));
    auto& fields = parameters.initialSession.fields;
    fields = {{7, QStringLiteral("device/Counter"), RecordedScalar::U32, false}};
    RecordedField gain{memberKey(9, 0), QStringLiteral("device/Config.Gain"), RecordedScalar::F32, false};
    gain.endpoint = 9;
    RecordedField sample = gain;
    sample.id = memberKey(9, 5);
    sample.scalar = RecordedScalar::U16;
    sample.path = QStringLiteral("device/Config.Samples[3]");
    fields.push_back(gain);
    fields.push_back(sample);
    // Refused: a series without a path, a key naming another endpoint, a
    // whole Field naming another endpoint.
    for (int n = 0; n != 3; ++n) {
        auto wrong = session(5);
        wrong.fields = fields;
        if (n == 0) wrong.fields[1].path.clear();
        if (n == 1) wrong.fields[1].endpoint = 8;
        if (n == 2) wrong.fields[0].endpoint = 8;
        auto refused = parameters;
        refused.initialSession = wrong;
        RecordingStore store;
        CHECK(!store.start(refused));
    }
    RecordingStore store;
    CHECK(start(store, parameters));
    RecordedFrame read;
    read.sequence = 1;
    read.session = 1;
    read.startedNs = 300;
    read.completedNs = 310;
    read.utcMs = 2000;
    read.operation = RecordedOperation::FieldRead;
    read.count = 2;
    read.rows[0].field = gain.id;
    read.rows[0].width = 4;
    const auto oneAndHalf = QByteArray::fromHex("0000c03f");
    std::copy(oneAndHalf.begin(), oneAndHalf.end(), read.rows[0].raw.begin());
    read.rows[1].field = sample.id;
    read.rows[1].width = 2;
    read.rows[1].raw[0] = 3;
    CHECK(store.submit(read) == RecordingStore::Submission::Queued);
    // One FieldRead never mixes two Fields, nor a whole Field with values.
    auto mixed = read;
    mixed.sequence = 2;
    mixed.rows[1].field = memberKey(8, 0);
    CHECK(store.submit(mixed) == RecordingStore::Submission::Refused);
    mixed.rows[1].field = 7;
    CHECK(store.submit(mixed) == RecordingStore::Submission::Refused);
    // A Field of a Batch (WL-6) holds its own values as a FieldRead does, and
    // never another Field's.
    auto batch = read;
    batch.sequence = 3;
    batch.operation = RecordedOperation::Batch;
    CHECK(store.submit(batch) == RecordingStore::Submission::Queued);
    auto batchMixed = batch;
    batchMixed.sequence = 4;
    batchMixed.rows[1].field = memberKey(8, 0);
    CHECK(store.submit(batchMixed) == RecordingStore::Submission::Refused);
    CHECK(store.stop());
    CHECK(terminal(store) && store.progress().state == RecordingStore::State::Finished);
    Database db(store.progress().databasePath);
    CHECK(db.scalar(QStringLiteral("PRAGMA user_version")).toInt() == 7);
    CHECK(db.scalar(QStringLiteral("SELECT path FROM fields WHERE id=?"), {qint64(gain.id)}).toString() == "device/Config.Gain");
    // The Batch frame: one Field's values, operation 3.
    CHECK(db.scalar(QStringLiteral("SELECT operation FROM batches WHERE sequence=3")).toInt() == 3);
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM samples WHERE sequence=3")).toInt() == 2);
    CHECK(db.scalar(QStringLiteral("SELECT endpoint FROM fields WHERE id=?"), {qint64(sample.id)}).toLongLong() == 9);
    CHECK(db.scalar(QStringLiteral("SELECT endpoint FROM fields WHERE id=7")).toLongLong() == 7);
    // Its FieldRead and its Field of a Batch.
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM samples WHERE field=?"), {qint64(sample.id)}).toInt() == 2);
    CHECK(db.scalar(QStringLiteral("SELECT raw FROM samples WHERE field=?"), {qint64(gain.id)}).toByteArray() == oneAndHalf);
}

// A file of an older format (versions 1 to 6; 1 to 5 named the series
// "group.name") is not converted: recording into it is refused in words, and
// the file stays as it was.
// A frame the store accepted never ends the run: what its worker would refuse is
// refused at submit(), and a value that could not be read is a status gap.
void acceptedFramesDoNotFail(const QString& root)
{
    RecordingStore store;
    CHECK(start(store, context(root, QStringLiteral("devices/local_1/recordings/accepted.sqlite"))));
    CHECK(store.submit(frame(1)) == RecordingStore::Submission::Queued);
    // No value and no status of any kind says nothing: not a row of the format.
    auto silent = frame(2);
    silent.rows[2].width = 0;
    CHECK(store.submit(silent) == RecordingStore::Submission::Refused);
    // A field its session never declared; a width other than the declared one
    // (field 2 is 4 bytes); a session nobody began.
    auto unknown = frame(2);
    unknown.rows[0].field = 99;
    CHECK(store.submit(unknown) == RecordingStore::Submission::Refused);
    auto narrow = frame(2);
    narrow.rows[1].width = 2;
    CHECK(store.submit(narrow) == RecordingStore::Submission::Refused);
    CHECK(store.submit(frame(2, 3)) == RecordingStore::Submission::Refused);
    CHECK(store.progress().accepted == 1);
    // The reply that could not be read as the value (4, InvalidPayload) is a gap
    // with its status, and the run goes on.
    auto unreadable = frame(2);
    unreadable.rows[2].width = 0;
    unreadable.rows[2].valueStatus = 4;
    CHECK(store.submit(unreadable) == RecordingStore::Submission::Queued);
    // A session begun while recording is known to what follows it.
    CHECK(store.beginSession(session(2)));
    CHECK(store.submit(frame(3, 2)) == RecordingStore::Submission::Queued);
    CHECK(store.submit(frame(4, 3)) == RecordingStore::Submission::Refused);
    CHECK(store.submit(frame(4)) == RecordingStore::Submission::Queued);
    CHECK(store.stop() && terminal(store));
    const auto progress = store.progress();
    CHECK(progress.state == RecordingStore::State::Finished && progress.error.isEmpty());
    CHECK(progress.accepted == 4 && progress.committed == 4);
    Database db(progress.databasePath);
    CHECK(db.scalar(QStringLiteral("SELECT value_status FROM samples WHERE sequence=2 AND ordinal=2")).toInt() == 4);
    CHECK(db.scalar(QStringLiteral("SELECT raw IS NULL FROM samples WHERE sequence=2 AND ordinal=2")).toBool());
}
// A run that is over has only its thread's exit left: the next run waits for the
// exit and is not refused. The hook holds the worker there, after its end is
// published and told, so the window is not left to the scheduler.
// A run that is in the file goes on, by another store after the first had to stop: one session more of it with its reason,
// its state open again and closed at its end, its numbers going on over the hole of those that were lost. Another run of
// the same name is refused, and another writer's run that was left open is not touched by it.
void runGoesOn(const QString& root)
{
    auto parameters = context(root, QStringLiteral("goes-on.sqlite"));
    QString path;
    {
        RecordingStore store;
        CHECK(start(store, parameters) && store.submit(frame(1)) == RecordingStore::Submission::Queued &&
              store.submit(frame(2)) == RecordingStore::Submission::Queued && store.stop(QStringLiteral("the disk does not keep up")) && terminal(store));
        path = store.progress().databasePath;
    }
    auto again = parameters;
    again.initialSession = session(2);
    again.initialSession.reason = QStringLiteral("stopped:slow");
    RecordingStore store;
    CHECK(start(store, again));
    {
        Database db(path);
        CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM runs")).toInt() == 1 && db.scalar(QStringLiteral("SELECT state FROM runs")).toString() == QStringLiteral("open"));
    }
    CHECK(store.submit(frame(7, 2)) == RecordingStore::Submission::Queued && store.stop() && terminal(store) && store.progress().committed == 1);
    {
        Database db(path);
        CHECK(db.scalar(QStringLiteral("SELECT state FROM runs")).toString() == QStringLiteral("closed"));
        CHECK(db.scalar(QStringLiteral("SELECT group_concat(sequence) FROM (SELECT sequence FROM batches ORDER BY sequence)")).toString() == QStringLiteral("1,2,7"));
        CHECK(db.scalar(QStringLiteral("SELECT group_concat(key) FROM (SELECT key FROM sessions ORDER BY key)")).toString() == QStringLiteral("1,2"));
        CHECK(db.scalar(QStringLiteral("SELECT reason FROM events WHERE kind='session' AND session=2")).toString() == QStringLiteral("stopped:slow"));
    }
    // The same session of it again, and a run of that name with another start or of another device.
    CHECK(!start(store, again));
    again.initialSession = session(3);
    auto other = again;
    other.startedUtcMs += 1;
    CHECK(!start(store, other) && store.progress().error.contains(QStringLiteral("is another one")));
    other = again;
    other.sourceId = QStringLiteral("local_2");
    CHECK(!start(store, other));
    // Another run left open by its writer is marked as before; the one that goes on is not.
    {
        Database db(path);
        db.query(QStringLiteral("INSERT INTO runs(uuid,source,confidence,utc,origin_ns,state,reason) VALUES('left','local_1','connection-local',5,5,'open',NULL)"));
        db.query(QStringLiteral("UPDATE runs SET state='open' WHERE id=1"));
    }
    CHECK(start(store, again) && store.stop() && terminal(store));
    Database db(path);
    CHECK(db.scalar(QStringLiteral("SELECT state FROM runs WHERE uuid='left'")).toString() == QStringLiteral("unclean"));
    CHECK(db.scalar(QStringLiteral("SELECT state FROM runs WHERE id=1")).toString() == QStringLiteral("closed"));
}
// A run goes on just as another program has its file: it is waited for, and told, for as long as the host says, and the
// run is whole after it. Without that the opening fails after SQLite's second, as ever. Stopped meanwhile it ends at
// once, and the file has nothing of it.
void openingWaits(const QString& root)
{
    const auto parameters = context(root, QStringLiteral("held.sqlite"));
    const auto next = [&](qint64 key) {
        auto again = parameters;
        again.initialSession = session(key);
        again.initialSession.reason = QStringLiteral("connection");
        return again;
    };
    RecordingLimits patient;
    patient.openLockedMs = 30000;
    RecordingStore store;
    CHECK(start(store, parameters) && store.submit(frame(1)) == RecordingStore::Submission::Queued && store.stop() && terminal(store));
    Database other(store.progress().databasePath);
    const auto sessions = [&] { return other.scalar(QStringLiteral("SELECT count(*) FROM sessions")).toInt(); };
    other.query(QStringLiteral("BEGIN IMMEDIATE"));
    CHECK(store.start(next(2)) && terminal(store) && store.progress().state == RecordingStore::State::Failed &&
          store.progress().sqlErrorCode == QStringLiteral("5"));
    qint64 told = 0;
    const auto heard = QObject::connect(&store, &RecordingStore::changed, &store, [&] { told = std::max(told, store.progress().lockedMs); });
    CHECK(store.start(next(2), patient) && waitFor([&] { return told >= 1000; }));
    CHECK(store.progress().state == RecordingStore::State::Starting && store.progress().error.isEmpty() && !store.progress().databasePath.isEmpty());
    CHECK(waitFor([&] { return told >= 2000; }));
    other.query(QStringLiteral("ROLLBACK"));
    CHECK(waitFor([&] { return store.progress().state == RecordingStore::State::Recording; }) && store.progress().lockedMs == 0);
    CHECK(store.submit(frame(2, 2)) == RecordingStore::Submission::Queued && store.stop() && terminal(store) &&
          store.progress().state == RecordingStore::State::Finished && store.progress().committed == 1);
    CHECK(sessions() == 2 && other.scalar(QStringLiteral("SELECT count(*) FROM runs")).toInt() == 1);
    // Stopped, and the owner gone, while it waits.
    told = 0;
    other.query(QStringLiteral("BEGIN IMMEDIATE"));
    CHECK(store.start(next(3), patient) && waitFor([&] { return told >= 1000; }));
    QElapsedTimer elapsed;
    elapsed.start();
    CHECK(store.stop() && terminal(store) && elapsed.elapsed() < 5000);
    CHECK(store.progress().state == RecordingStore::State::Finished && store.progress().error.isEmpty() && store.progress().committed == 0);
    told = 0;
    CHECK(store.start(next(3), patient) && waitFor([&] { return told >= 1000; }));
    CHECK(store.reset() == false);
    QObject::disconnect(heard);
    {
        auto leaving = std::make_unique<RecordingStore>();
        CHECK(leaving->start(context(root, QStringLiteral("devices/local_1/recordings/leaves-early.sqlite")), patient));
        elapsed.start();
        leaving.reset();
        CHECK(elapsed.elapsed() < 5000);
    }
    CHECK(store.stop() && terminal(store));
    other.query(QStringLiteral("ROLLBACK"));
    CHECK(sessions() == 2 && other.scalar(QStringLiteral("SELECT state FROM runs")).toString() == QStringLiteral("closed"));
    // A new file is opened in the same way.
    CHECK(start(store, context(root, QStringLiteral("fresh.sqlite")), patient) && store.stop() && terminal(store) && store.progress().error.isEmpty());
    for (const int bad : {-1, 10 * 60 * 1000 + 1}) {
        patient.openLockedMs = bad;
        CHECK(!store.start(next(4), patient));
    }
}
// A computer whose steady clock stood still while it slept: what comes after is that much later, in the run it began in
// and in the session after the break. A run that begins later has slept nothing.
void sleeps(const QString& root)
{
    constexpr qint64 night = 8ll * 3600 * 1'000'000'000;
    qint64 slept = 5'000'000'000;
    telemetry::recording::detail::setSleptClock([&] { return slept; });
    const auto parameters = context(root, QStringLiteral("sleeps.sqlite"));
    RecordingStore store;
    CHECK(start(store, parameters) && store.submit(frame(1)) == RecordingStore::Submission::Queued && store.sleptNs() == 0);
    slept += 900; // the two clocks are not read in one moment
    CHECK(store.submit(frame(2)) == RecordingStore::Submission::Queued && store.sleptNs() == 0 && store.stop() && terminal(store));
    slept += night;
    auto again = parameters;
    again.initialSession = session(2);
    CHECK(start(store, again) && store.submit(frame(3, 2)) == RecordingStore::Submission::Queued);
    slept += night;
    CHECK(store.beginSession(session(3)) && store.submit(frame(4, 3)) == RecordingStore::Submission::Queued);
    const auto all = store.sleptNs();
    CHECK(all >= 2 * night && all < 2 * night + 1000 && store.stop() && terminal(store) && store.progress().error.isEmpty());
    {
        Database db(store.progress().databasePath);
        const auto ns = [&](const char* what) { return db.scalar(QString::fromLatin1(what)).toLongLong(); };
        CHECK(ns("SELECT mono_ns FROM sessions WHERE key=1") == session(1).monotonicNs && ns("SELECT end_ns FROM batches WHERE sequence=2") == frame(2).completedNs);
        const auto one = ns("SELECT mono_ns FROM sessions WHERE key=2") - session(2).monotonicNs;
        CHECK(one >= night && one < night + 1000 && ns("SELECT start_ns FROM batches WHERE sequence=3") == frame(3).startedNs + one &&
              ns("SELECT end_ns FROM batches WHERE sequence=3") == frame(3).completedNs + one);
        CHECK(ns("SELECT mono_ns FROM sessions WHERE key=3") == session(3).monotonicNs + all && ns("SELECT end_ns FROM batches WHERE sequence=4") == frame(4).completedNs + all);
        CHECK(ns("SELECT utc FROM batches WHERE sequence=4") == frame(4).utcMs && ns("SELECT origin_ns FROM runs") == parameters.monotonicOriginNs);
    }
    CHECK(start(store, context(root, QStringLiteral("rested.sqlite"))) && store.submit(frame(1)) == RecordingStore::Submission::Queued &&
          store.sleptNs() == 0 && store.stop() && terminal(store));
    // What the system says itself, twice in a row: nothing was slept between them.
    telemetry::recording::detail::setSleptClock({});
    CHECK(start(store, context(root, QStringLiteral("awake.sqlite"))) && store.submit(frame(1)) == RecordingStore::Submission::Queued &&
          store.sleptNs() == 0 && store.stop() && terminal(store));
}
void exitingWorker(const QString& root)
{
    std::atomic<bool> released{false};
    std::atomic<int> held{0};
    detail::setWorkerExitHook([&] {
        ++held;
        QElapsedTimer waited;
        waited.start();
        while (!released && waited.elapsed() < 3000) QThread::msleep(1);
    });
    RecordingStore store;
    CHECK(start(store, context(root, QStringLiteral("devices/local_1/recordings/exit-first.sqlite"))));
    CHECK(store.submit(frame(1)) == RecordingStore::Submission::Queued);
    CHECK(store.stop() && terminal(store));
    CHECK(waitFor([&] { return held == 1; }));
    // Over, and the thread still there. Another thread lets it go a little later.
    std::thread letGo([&] { QThread::msleep(100); released = true; });
    CHECK(store.start(context(root, QStringLiteral("devices/local_1/recordings/exit-second.sqlite"))));
    letGo.join();
    released = false;
    CHECK(waitFor([&] { return store.progress().state == RecordingStore::State::Recording; }));
    CHECK(store.stop() && terminal(store) && store.progress().state == RecordingStore::State::Finished);
    // The same for a reset.
    CHECK(waitFor([&] { return held == 2; }));
    std::thread again([&] { QThread::msleep(100); released = true; });
    CHECK(store.reset() && store.progress().state == RecordingStore::State::Idle);
    again.join();
    // A run still going is refused, as before.
    detail::setWorkerExitHook({});
    CHECK(start(store, context(root, QStringLiteral("devices/local_1/recordings/exit-third.sqlite"))));
    CHECK(!store.start(context(root, QStringLiteral("devices/local_1/recordings/exit-fourth.sqlite"))));
    CHECK(!store.reset());
    CHECK(store.stop() && terminal(store));
}
void oldFiles(const QString& root)
{
    for (const int version : {1, 2, 3, 4, 5, 6}) {
        const auto relative = QStringLiteral("devices/local_1/recordings/v%1.sqlite").arg(version);
        RecordingStore first;
        CHECK(start(first, context(root, relative)));
        CHECK(first.submit(frame(1)) == RecordingStore::Submission::Queued);
        CHECK(first.stop());
        CHECK(terminal(first));
        const auto path = first.progress().databasePath;
        {
            // Marked as an older writer marked it.
            Database db(path);
            db.query(QStringLiteral("PRAGMA user_version=%1").arg(version));
        }
        const auto before = digest(path);
        RecordingStore second;
        CHECK(second.start(context(root, relative)));
        CHECK(terminal(second) && second.progress().state == RecordingStore::State::Failed);
        CHECK(second.progress().error.contains(QStringLiteral("older format")) &&
              second.progress().error.contains(QStringLiteral("v%1.sqlite").arg(version)));
        CHECK(!before.isEmpty() && digest(path) == before);
        Database db(path);
        CHECK(db.scalar(QStringLiteral("PRAGMA user_version")).toInt() == version);
        CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM runs")).toInt() == 1);
    }
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    qInstallMessageHandler(messages);
    CHECK(QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE")));
    QTemporaryDir project(QDir::currentPath() + QStringLiteral("/recording-project-XXXXXX"));
    CHECK(project.isValid());
    if (!project.isValid()) return 1;
    exactAndSessions(project.path());
    boundedQueue(project.path());
    itemValueStatus(project.path());
    rawDataOwnership(project.path());
    writeFailureAndRestart(project.path());
    pauseOfTheDisk(project.path());
    backlogIsWrittenOnce(project.path());
    manySessions(project.path());
    blockedWriter(project.path());
    lifetime(project.path());
    refusals(project.path());
    memberSeries(project.path());
    acceptedFramesDoNotFail(project.path());
    runGoesOn(project.path());
    openingWaits(project.path());
    sleeps(project.path());
    exitingWorker(project.path());
    oldFiles(project.path());
    QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
    CHECK(warnings == 0);
    QTextStream(stdout) << "recording-store: " << checks << " checks, " << failures << " failures, "
        << warnings << " Qt warnings" << Qt::endl;
    return failures ? 1 : 0;
}
