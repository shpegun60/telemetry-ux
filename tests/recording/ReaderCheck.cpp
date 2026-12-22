// The reader against a straightforward reference, and the traces a refusal may not
// leave: random recordings with gaps, equal and backward times; a value with no
// readings; the plans of the statements the reader really runs; files of an older
// or a newer format in WAL mode. MIT.
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <Telemetry/Recording/RecordingStore.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtCore/QUuid>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <tuple>

using namespace telemetry::recording;
namespace {
int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); } } while (false)

bool waitFor(const std::function<bool()>& done, int milliseconds = 20000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < milliseconds) { QCoreApplication::processEvents(QEventLoop::AllEvents, 5); QThread::msleep(1); }
    return done();
}
HistoryResult read(HistoryReader& reader, QObject& consumer, HistoryRequest request)
{
    std::optional<HistoryResult> result;
    if (!reader.submit(&consumer, std::move(request), [&](HistoryResult value) { result = std::move(value); })) return {.error = QStringLiteral("refused")};
    waitFor([&] { return result.has_value(); });
    return result ? std::move(*result) : HistoryResult{.error = QStringLiteral("no result")};
}
class Db {
public:
    explicit Db(const QString& path) : name_(QUuid::createUuid().toString()), db_(QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name_))
    { db_.setDatabaseName(path); CHECK(db_.open()); }
    ~Db() { db_.close(); db_ = {}; QSqlDatabase::removeDatabase(name_); }
    QSqlQuery exec(const QString& text, const QVariantList& values = {})
    {
        QSqlQuery query(db_);
        CHECK(query.prepare(text));
        for (const auto& value : values) query.addBindValue(value);
        CHECK(query.exec());
        return query;
    }
    QVariant scalar(const QString& text) { auto query = exec(text); return query.next() ? query.value(0) : QVariant(); }
private:
    QString name_;
    QSqlDatabase db_;
};
// Every file under a folder with its size and hash, the traces a refusal may leave.
QMap<QString, QByteArray> snapshot(const QString& folder, bool withoutShm = false)
{
    QMap<QString, QByteArray> files;
    QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        if (withoutShm && file.fileName().endsWith(QStringLiteral("-shm"))) continue;
        if (!file.open(QIODevice::ReadOnly)) continue;
        files[QDir(folder).relativeFilePath(file.fileName())] = QByteArray::number(file.size()) + ' ' + QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex();
    }
    return files;
}

constexpr quint64 f64 = 1, u64 = 2, f32 = 3;
RecordedSession session(qint64 key = 1)
{
    RecordedSession value;
    value.key = key; value.nativeSession = QStringLiteral("n"); value.admission = QStringLiteral("a");
    value.fingerprint = QByteArray(8, 'f'); value.utcMs = 1000; value.monotonicNs = 0;
    value.fields = {{f64, QStringLiteral("g/F64"), RecordedScalar::F64, false}, {u64, QStringLiteral("g/U64"), RecordedScalar::U64, false},
                    {f32, QStringLiteral("g/F32"), RecordedScalar::F32, false}};
    return value;
}
RecordingContext context(const QString& root, const QString& relative)
{
    RecordingContext value;
    value.folder = QFileInfo(root).canonicalFilePath(); value.file = relative;
    value.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    value.sourceId = QStringLiteral("s"); value.sourceConfidence = QStringLiteral("connection-local");
    value.startedUtcMs = 1000; value.monotonicOriginNs = 0; value.initialSession = session();
    return value;
}
struct Spec { // one frame: the values it holds, whether it is a gap, when it completed
    qint64 sequence, completed;
    std::vector<quint64> fields;
    bool gap = false;
};
RecordedFrame frameOf(const Spec& spec)
{
    RecordedFrame frame;
    frame.sequence = spec.sequence; frame.session = 1; frame.cycle = spec.sequence;
    frame.completedNs = spec.completed; frame.startedNs = std::max<qint64>(0, spec.completed - 1); frame.utcMs = 5000;
    frame.count = quint8(spec.fields.size());
    if (spec.gap) frame.status = 9;
    for (size_t i = 0; i != spec.fields.size(); ++i) {
        auto& row = frame.rows[i];
        row.field = spec.fields[i];
        if (spec.gap) { row.width = 0; row.status = 9; continue; }
        row.width = spec.fields[i] == f32 ? 4 : 8;
        const quint64 bits = quint64(spec.sequence) * 7 + i;
        std::memcpy(row.raw.data(), &bits, 8);
    }
    return frame;
}
bool record(const RecordingContext& parameters, const std::vector<Spec>& specs)
{
    RecordingStore store;
    if (!store.start(parameters, {4096, 64 * 1024 * 1024})) return false;
    if (!waitFor([&] { return store.progress().state == RecordingStore::State::Recording; })) return false;
    for (const auto& spec : specs)
        while (store.submit(frameOf(spec)) != RecordingStore::Submission::Queued) {
            if (store.progress().state != RecordingStore::State::Recording) return false;
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        }
    store.stop();
    return waitFor([&] { return store.progress().state == RecordingStore::State::Finished; }) && store.progress().error.isEmpty();
}
HistoryRequest requestOf(const RecordingContext& parameters, quint64 field)
{
    HistoryRequest request;
    request.folder = parameters.folder; request.file = parameters.file; request.runId = parameters.runId;
    request.session = 1; request.field = qint64(field);
    return request;
}

// What a value's rows are, by the book: its readings, and (with `events`) the gap
// events of the batches that hold a gap and not the value, in (t, sequence, ordinal) order.
using Key = std::tuple<qint64, qint64, int>;
std::vector<Key> expected(const std::vector<Spec>& specs, quint64 field, bool events)
{
    std::vector<Key> keys;
    for (const auto& spec : specs) {
        bool held = false;
        for (size_t i = 0; i != spec.fields.size(); ++i)
            if (spec.fields[i] == field) { held = true; keys.emplace_back(spec.completed, spec.sequence, int(i)); }
        if (events && spec.gap && !held) keys.emplace_back(spec.completed, spec.sequence, -1);
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}
Key keyOf(const HistoryPoint& point) { return {point.key.monotonicNs, point.key.sequence, point.key.ordinal}; }
// A whole range through the reader, page after page as a client follows result.next.
std::vector<Key> readRange(HistoryReader& reader, QObject& consumer, HistoryRequest request, bool& ok)
{
    std::vector<Key> keys;
    for (int page = 0; page != 2000; ++page) {
        const auto result = read(reader, consumer, request);
        if (!result.error.isEmpty()) { ok = false; return keys; }
        for (const auto& point : result.points)
            if (!point.boundary) keys.push_back(keyOf(point));
        if (!result.truncated || !result.next.valid) return keys;
        request.after = result.next;
    }
    ok = false;
    return keys;
}

// Random recordings: gaps, equal times, times that go back, one value with no
// readings, small pages. Every read agrees with the book.
void againstTheBook(const QString& root)
{
    std::mt19937 random(20261222);
    HistoryReader reader;
    QObject consumer;
    for (int round = 0; round != 14; ++round) {
        const bool many = round >= 12; // more than 64 gap events: the other statement
        const bool withGaps = round % 3 != 0;
        std::vector<Spec> specs;
        qint64 time = 100;
        const int count = many ? 260 : 20 + int(random() % 60);
        for (int i = 1; i <= count; ++i) {
            const int kind = int(random() % 6);
            time += kind == 0 ? 0 : kind == 1 ? -int(random() % 4) : 1 + int(random() % 5); // equal, back, forward
            time = std::max<qint64>(time, 1);
            Spec spec{i, time, {}, (withGaps || many) && random() % (many ? 3 : 5) == 0};
            const int rows = 1 + int(random() % 3);
            for (int r = 0; r != rows; ++r) spec.fields.push_back(random() % 2 ? f64 : f32); // u64 is never read
            if (random() % 7 == 0 && !spec.gap) spec.fields.push_back(spec.fields.front()); // a value twice in a batch
            specs.push_back(spec);
        }
        const auto parameters = context(root, QStringLiteral("book/r%1.sqlite").arg(round));
        CHECK(record(parameters, specs));
        for (const quint64 field : {f64, f32, u64}) {
            for (const bool every : {false, true}) {
                const auto all = expected(specs, field, every);
                for (int trial = 0; trial != (many ? 3 : 8); ++trial) {
                    auto request = requestOf(parameters, field);
                    request.mode = every ? HistoryRequest::Mode::PlotRange : HistoryRequest::Mode::RawRange;
                    request.detail = HistoryRequest::Detail::Every;
                    request.fromNs = qint64(random() % uint(time + 10));
                    request.throughNs = request.fromNs + qint64(random() % uint(time + 10));
                    request.maximumScannedRows = 1 + qint64(random() % (many ? 40 : 6));
                    request.maximumPoints = 4 + int(random() % 5);
                    bool ok = true;
                    const auto got = readRange(reader, consumer, request, ok);
                    std::vector<Key> want;
                    for (const auto& key : all)
                        if (std::get<0>(key) >= request.fromNs && std::get<0>(key) <= request.throughNs) want.push_back(key);
                    CHECK(ok && got == want);
                }
                // The reading at or before a cursor (AtOrBefore, with the gap events).
                if (every)
                    for (int trial = 0; trial != 6; ++trial) {
                        auto request = requestOf(parameters, field);
                        request.mode = HistoryRequest::Mode::AtOrBefore;
                        request.cursorNs = qint64(random() % uint(time + 10));
                        const auto result = read(reader, consumer, request);
                        std::optional<Key> want;
                        for (const auto& key : all)
                            if (std::get<0>(key) <= request.cursorNs) want = key;
                        CHECK(result.error.isEmpty());
                        CHECK(result.points.size() == (want ? 1u : 0u) && (!want || keyOf(result.points[0]) == *want));
                    }
            }
        }
    }
}

// A value with no readings: its catalogue row, its latest window, its ranges and
// cursors are empty, not an error.
void noReadings(const QString& root)
{
    const auto parameters = context(root, QStringLiteral("none/history.sqlite"));
    std::vector<Spec> specs;
    for (int i = 1; i <= 30; ++i) specs.push_back({i, i * 10, {f64}, i == 10});
    CHECK(record(parameters, specs));
    HistoryReader reader;
    QObject consumer;
    for (const auto mode : {HistoryRequest::Mode::LatestPlot, HistoryRequest::Mode::RawRange, HistoryRequest::Mode::PlotRange,
                            HistoryRequest::Mode::Nearest, HistoryRequest::Mode::AtOrBefore}) {
        auto request = requestOf(parameters, u64);
        request.mode = mode; request.fromNs = 0; request.throughNs = 1000; request.cursorNs = 150;
        request.detail = HistoryRequest::Detail::Every;
        const auto result = read(reader, consumer, request);
        CHECK(result.error.isEmpty());
        // Only a plot range shows the one gap event of the batch that holds no reading of it.
        CHECK(result.points.size() <= 1);
        CHECK(!result.series.hasSamples);
    }
    HistoryRequest catalog;
    catalog.folder = parameters.folder; catalog.file = parameters.file; catalog.mode = HistoryRequest::Mode::Catalog;
    const auto found = read(reader, consumer, catalog);
    CHECK(found.error.isEmpty() && found.seriesList.size() == 3);
}

// Readings of one value out of time order: the catalogue still reads, and its
// first and last are the earliest and the latest, in order.
void backwardTimes(const QString& root)
{
    for (const auto& times : {std::vector<qint64>{105, 100, 110}, std::vector<qint64>{105, 100}}) {
        const auto parameters = context(root, QStringLiteral("back/t%1.sqlite").arg(times.size()));
        std::vector<Spec> specs;
        for (size_t i = 0; i != times.size(); ++i) specs.push_back({qint64(i + 1), times[i], {f64}});
        CHECK(record(parameters, specs));
        HistoryReader reader;
        QObject consumer;
        HistoryRequest catalog;
        catalog.folder = parameters.folder; catalog.file = parameters.file; catalog.mode = HistoryRequest::Mode::Catalog;
        const auto found = read(reader, consumer, catalog);
        CHECK(found.error.isEmpty());
        for (const auto& one : found.seriesList)
            if (quint64(one.field) == f64) {
                CHECK(one.hasSamples && one.firstSampleNs == 100 && one.lastSampleNs == *std::max_element(times.begin(), times.end()));
                CHECK(one.firstSampleNs <= one.lastSampleNs);
            }
    }
}

// The plans of the statements the reader really runs: the range is a range of
// batch_end, no sort of what is in it, no scan of every gap event.
void plans(const QString& root)
{
    const auto parameters = context(root, QStringLiteral("plans/history.sqlite"));
    CHECK(record(parameters, {{1, 10, {f64}, false}, {2, 20, {f64}, true}}));
    Db db(QDir(parameters.folder).filePath(parameters.file));
    // 0: no gap event, the samples alone; 1: few (the gap events are the outer loop, each
    // looked up in the batches by key, at most 64 of them, so their few rows are sorted);
    // 2: many (the range of batch_end is the outer loop, no sort of what is in it).
    for (const int mode : {0, 1, 2}) {
        const auto statements = detail::historyStatements(mode);
        CHECK(statements.size() == (mode ? 2 : 1));
        for (const auto& statement : statements) {
            const auto count = statement.count(QLatin1Char('?'));
            QVariantList values;
            for (int i = 0; i != count; ++i) values.push_back(1);
            QString steps;
            auto plan = db.exec(QStringLiteral("EXPLAIN QUERY PLAN ") + statement, values);
            while (plan.next()) steps += plan.value(3).toString() + QLatin1Char('\n');
            const bool gapStatement = statement.contains(QStringLiteral("events e"));
            const bool fewGaps = gapStatement && mode == 1;
            CHECK(!steps.contains(QStringLiteral("COMPOUND")));
            if (fewGaps) {
                // From the events by their index, the batches by their key: never a scan of batches.
                CHECK(steps.contains(QStringLiteral("events_gap (run=?)")) && steps.contains(QStringLiteral("b USING PRIMARY KEY (run=? AND sequence=?)")));
                CHECK(!steps.contains(QStringLiteral("SCAN b")) && !steps.contains(QStringLiteral("SCAN e")));
            } else {
                CHECK(steps.contains(QStringLiteral("batch_end (run=? AND session=? AND end_ns>? AND end_ns<?)")));
                CHECK(!steps.contains(QStringLiteral("USE TEMP B-TREE FOR ORDER BY")) && !steps.contains(QStringLiteral("SCAN")));
                if (gapStatement) CHECK(steps.contains(QStringLiteral("events_gap (run=? AND sequence=?)")));
            }
        }
    }
}

// What an older or a newer file leaves beside it when the reader or the writer
// refuses it: nothing, in WAL mode too, clean and with a -wal left behind.
void refusedWithoutTraces(const QString& root)
{
    for (const int version : {6, 8}) {
        // 0: a clean file; 1: a -wal left behind after the header was written; 2 (version 6 only): a
        // writer that died before its first checkpoint, the header 0/0 and the identity only in the -wal.
        for (const int variant : {0, 1, 2}) {
            if (variant == 2 && version != 6) continue;
            const bool leftover = variant != 0;
            const auto relative = QStringLiteral("wal/v%1-%2.sqlite").arg(version).arg(variant == 0 ? "clean" : variant == 1 ? "wal" : "walonly");
            const auto parameters = context(root, relative);
            const auto path = QDir(parameters.folder).filePath(parameters.file);
            QDir().mkpath(QFileInfo(path).absolutePath());
            if (!leftover) {
                Db db(path);
                db.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
                db.exec(QStringLiteral("CREATE TABLE stand_in(x)"));
                db.exec(QStringLiteral("PRAGMA application_id=1414287921"));
                db.exec(QStringLiteral("PRAGMA user_version=%1").arg(version));
            } else {
                // A copy of a file whose WAL was not checkpointed at the end: what a crash leaves.
                const auto source = path + QStringLiteral(".source");
                {
                    Db db(source);
                    db.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
                    db.exec(QStringLiteral("PRAGMA wal_autocheckpoint=0"));
                    db.exec(QStringLiteral("CREATE TABLE stand_in(x)"));
                    db.exec(QStringLiteral("PRAGMA application_id=1414287921"));
                    db.exec(QStringLiteral("PRAGMA user_version=%1").arg(version));
                    if (variant == 1) db.exec(QStringLiteral("PRAGMA wal_checkpoint(FULL)"));
                    db.exec(QStringLiteral("INSERT INTO stand_in VALUES(1)"));
                    CHECK(QFile::copy(source, path));
                    CHECK(QFile::copy(source + QStringLiteral("-wal"), path + QStringLiteral("-wal")));
                }
                QFile::remove(source); QFile::remove(source + QStringLiteral("-wal")); QFile::remove(source + QStringLiteral("-shm"));
            }
            const auto before = snapshot(parameters.folder, variant == 2);
            {
                HistoryReader reader;
                QObject consumer;
                HistoryRequest catalog;
                catalog.folder = parameters.folder; catalog.file = relative; catalog.mode = HistoryRequest::Mode::Catalog;
                const auto refused = read(reader, consumer, catalog);
                CHECK(!refused.error.isEmpty());
                CHECK(version == 6 ? refused.oldPaths && refused.error == recordingOldPathsWords()
                                   : !refused.oldPaths && refused.error == recordingNewerWords());
            }
            CHECK(snapshot(parameters.folder, variant == 2) == before);
            {
                RecordingStore store;
                CHECK(store.start(parameters));
                CHECK(waitFor([&] { return store.progress().state == RecordingStore::State::Failed; }));
                CHECK(store.progress().error.contains(version == 6 ? QStringLiteral("older format") : QStringLiteral("newer version")));
            }
            CHECK(snapshot(parameters.folder, variant == 2) == before);
        }
    }
}

// A file without batch_end is incomplete, in words, not "no such index".
void missingIndex(const QString& root)
{
    const auto parameters = context(root, QStringLiteral("index/history.sqlite"));
    CHECK(record(parameters, {{1, 10, {f64}, false}}));
    {
        Db db(QDir(parameters.folder).filePath(parameters.file));
        db.exec(QStringLiteral("DROP INDEX batch_end"));
    }
    HistoryReader reader;
    QObject consumer;
    auto request = requestOf(parameters, f64);
    request.mode = HistoryRequest::Mode::RawRange; request.throughNs = 100;
    const auto refused = read(reader, consumer, request);
    CHECK(refused.error.contains(QStringLiteral("incomplete")) && !refused.error.contains(QStringLiteral("no such index")));
}
// A read takes its sequence when it is sent, and up to 256 pushes that waited behind it
// (DynamicWatchlist::makeRoomWaiting) are numbered after it with their own, earlier
// times: a read at 500, then pushes at 4, 24 ... 484. The reading at 500 is the last one
// by time and the first by sequence; none may be lost to the range of the series.
void pushedBehindARead(const QString& root)
{
    for (const bool gap : {false, true}) {
        const auto parameters = context(root, QStringLiteral("late/g%1.sqlite").arg(gap));
        std::vector<Spec> specs{{1, 500, {f64}, false}};
        for (int k = 2; k <= 26; ++k) specs.push_back({k, 4 + 20 * (k - 2), {f64}, false});
        if (gap) specs.push_back({27, 600, {f32}, true});
        CHECK(record(parameters, specs));
        HistoryReader reader;
        QObject consumer;
        for (const auto mode : {HistoryRequest::Mode::RawRange, HistoryRequest::Mode::PlotRange}) {
            auto request = requestOf(parameters, f64);
            request.mode = mode; request.detail = HistoryRequest::Detail::Every;
            request.fromNs = 0; request.throughNs = 1000;
            bool ok = true;
            const auto got = readRange(reader, consumer, request, ok);
            CHECK(ok && got.size() == (mode == HistoryRequest::Mode::PlotRange && gap ? 27u : 26u));
            CHECK(std::count(got.begin(), got.end(), Key{500, 1, 0}) == 1);
        }
        auto nearest = requestOf(parameters, f64);
        nearest.mode = HistoryRequest::Mode::Nearest; nearest.cursorNs = 600;
        const auto closest = read(reader, consumer, nearest);
        CHECK(closest.error.isEmpty() && closest.points.size() == 1 && closest.points[0].key.monotonicNs == 500);
        auto latest = requestOf(parameters, f64);
        latest.mode = HistoryRequest::Mode::LatestPlot; latest.detail = HistoryRequest::Detail::Every;
        const auto last = read(reader, consumer, latest);
        qint64 end = -1; // the last reading of the window (the point after it, a boundary, is the neighbour beyond)
        for (const auto& point : last.points) if (!point.boundary) end = point.key.monotonicNs;
        CHECK(last.error.isEmpty() && last.throughNs == 500 && end == 500);
    }
}

// The same, in the case Codex found: twenty batches at 100 ... 119 and sequence 11 at 50.
void oneReadingEarly(const QString& root)
{
    const auto parameters = context(root, QStringLiteral("early/history.sqlite"));
    std::vector<Spec> specs;
    for (int k = 1; k <= 20; ++k) specs.push_back({k, k == 11 ? 50 : k <= 10 ? 99 + k : 98 + k, {f64}, false});
    CHECK(record(parameters, specs));
    HistoryReader reader;
    QObject consumer;
    auto request = requestOf(parameters, f64);
    request.mode = HistoryRequest::Mode::RawRange; request.fromNs = 0; request.throughNs = 1000;
    bool ok = true;
    const auto got = readRange(reader, consumer, request, ok);
    CHECK(ok && got.size() == 20 && std::count(got.begin(), got.end(), Key{50, 11, 0}) == 1);
}

// A value silent for most of the run, with and without a gap event in the session:
// every range, page and cursor agrees with the book.
void silentValue(const QString& root)
{
    std::mt19937 random(7);
    HistoryReader reader;
    QObject consumer;
    for (const bool gap : {false, true}) {
        const auto parameters = context(root, QStringLiteral("silent/g%1.sqlite").arg(gap));
        std::vector<Spec> specs;
        for (int i = 1; i <= 300; ++i) {
            Spec spec{i, 10 * i, {f64}, gap && i == 150};
            if (!gap || i != 150) if (i == 5 || i == 6 || i == 290) spec.fields.push_back(f32);
            specs.push_back(spec);
        }
        CHECK(record(parameters, specs));
        for (const bool every : {false, true}) {
            const auto all = expected(specs, f32, every);
            for (int trial = 0; trial != 40; ++trial) {
                auto request = requestOf(parameters, f32);
                request.mode = every ? HistoryRequest::Mode::PlotRange : HistoryRequest::Mode::RawRange;
                request.detail = HistoryRequest::Detail::Every;
                request.fromNs = qint64(random() % 3100u);
                request.throughNs = request.fromNs + qint64(random() % 3100u);
                request.maximumScannedRows = 1 + qint64(random() % 6);
                request.maximumPoints = 4 + int(random() % 5);
                bool ok = true;
                const auto got = readRange(reader, consumer, request, ok);
                std::vector<Key> want;
                for (const auto& key : all)
                    if (std::get<0>(key) >= request.fromNs && std::get<0>(key) <= request.throughNs) want.push_back(key);
                CHECK(ok && got == want);
            }
            if (every)
                for (int trial = 0; trial != 30; ++trial) {
                    auto request = requestOf(parameters, f32);
                    request.mode = HistoryRequest::Mode::AtOrBefore;
                    request.cursorNs = qint64(random() % 3100u);
                    const auto result = read(reader, consumer, request);
                    std::optional<Key> want;
                    for (const auto& key : all)
                        if (std::get<0>(key) <= request.cursorNs) want = key;
                    CHECK(result.error.isEmpty() && result.points.size() == (want ? 1u : 0u) && (!want || keyOf(result.points[0]) == *want));
                }
        }
    }
}

#ifdef Q_OS_UNIX
// Closing any descriptor of a file drops every POSIX lock this process holds on it, a
// live writer's too. The reader looks at the header of a file it opens: while a store
// records, a reader reads, then another process opens the file read-write and closes
// it (which checkpoints and removes a -wal it believes nobody uses). Every committed row
// must still be there.
void liveWriterKeepsItsLocks(const QString& root)
{
    const auto parameters = context(root, QStringLiteral("locks/history.sqlite"));
    const auto path = QDir(parameters.folder).filePath(parameters.file);
    RecordingStore store;
    CHECK(store.start(parameters, {4096, 64 * 1024 * 1024}));
    CHECK(waitFor([&] { return store.progress().state == RecordingStore::State::Recording; }));
    const auto send = [&](int from, int to) {
        for (int i = from; i <= to; ++i)
            while (store.submit(frameOf({i, 10 * i, {f64}, false})) != RecordingStore::Submission::Queued) QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    };
    send(1, 100);
    CHECK(waitFor([&] { return store.progress().committed == 100; }));
    {
        HistoryReader reader;
        QObject consumer;
        HistoryRequest catalog;
        catalog.folder = parameters.folder; catalog.file = parameters.file; catalog.mode = HistoryRequest::Mode::Catalog;
        CHECK(read(reader, consumer, catalog).error.isEmpty());
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--open-readwrite"), path});
        CHECK(child.waitForFinished(20000) && child.exitCode() == 0);
    }
    send(101, 200);
    store.stop();
    CHECK(waitFor([&] { return store.progress().state == RecordingStore::State::Finished; }));
    Db db(path);
    CHECK(db.scalar(QStringLiteral("SELECT count(*) FROM samples")).toInt() == 200);
}
#endif
} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
#ifdef Q_OS_UNIX
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == QLatin1String("--open-readwrite")) {
        // The other process of liveWriterKeepsItsLocks: opens the file read-write and closes it.
        Db db(QString::fromLocal8Bit(argv[2]));
        return db.scalar(QStringLiteral("SELECT count(*) FROM samples")).isValid() ? 0 : 1;
    }
#endif
    QTemporaryDir directory;
    CHECK(directory.isValid());
    againstTheBook(directory.path());
    noReadings(directory.path());
    pushedBehindARead(directory.path());
    oneReadingEarly(directory.path());
    silentValue(directory.path());
#ifdef Q_OS_UNIX
    liveWriterKeepsItsLocks(directory.path());
#endif
    backwardTimes(directory.path());
    plans(directory.path());
    refusedWithoutTraces(directory.path());
    missingIndex(directory.path());
    std::printf("Reader checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
