// Every reading of a recording as a table in a file (HistoryReader::write), against the
// file's own rows asked for by plain statements: numbers that read back as the bits recorded,
// states by their names, what was read together in one row, breaks, several runs, a run laid
// over another, a part of the time, a run still being written. Then a long one: the window's
// thread goes on, others are answered meanwhile, memory does not grow with the length, and
// what is cancelled leaves nothing. TELEMETRY_TABLE_ROWS sets its length. MIT.
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <Telemetry/Recording/RecordingStore.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QUuid>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <vector>
#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif
// What the sanitizer keeps of what was given back is no memory of the table's.
#if defined(__SANITIZE_ADDRESS__)
#define TELEMETRY_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TELEMETRY_SANITIZED 1
#endif
#endif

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
bool reaches(const RecordingStore& store, RecordingStore::State state) { return waitFor([&] { return store.progress().state == state; }, 60000); }
bool written(const RecordingStore& store) { return waitFor([&] { return store.progress().committed == store.progress().accepted; }, 60000); }

// Of this process alone, in MiB.
double memory()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
    return double(counters.PrivateUsage) / 1048576;
#else
    QFile file(QStringLiteral("/proc/self/statm"));
    return file.open(QIODevice::ReadOnly) ? file.readAll().split(' ').value(1).toDouble() * 4096 / 1048576 : 0;
#endif
}

class Db {
public:
    explicit Db(const QString& path) : name_(QUuid::createUuid().toString()), db_(QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name_))
    { db_.setDatabaseName(path); CHECK(db_.open()); }
    ~Db() { db_.close(); db_ = {}; QSqlDatabase::removeDatabase(name_); }
    QSqlQuery exec(const QString& text, const QVariantList& values = {})
    {
        QSqlQuery query(db_);
        query.setForwardOnly(true);
        const bool good = query.prepare(text);
        for (const auto& value : values) query.addBindValue(value);
        const bool done = good && query.exec();
        if (!done) std::fprintf(stderr, "%s\n", qPrintable(query.lastError().text()));
        CHECK(done);
        return query;
    }
    QSqlDatabase& db() { return db_; }
private:
    QString name_;
    QSqlDatabase db_;
};

struct Written {
    HistoryResult result;
    bool begun = false;
    int told = 0;
    double lastTold = 0;
    qint64 counted = -1;
    bool about = false;
};
Written write(HistoryReader& reader, QObject& consumer, HistoryTable table, int milliseconds = 60000)
{
    Written out;
    // How many rows it will be is said beforehand: so many, or about so many and not fewer than one value has.
    if (!table.target.isEmpty()) {
        std::optional<HistoryResult> counted;
        CHECK(reader.count(&consumer, table, [&](HistoryResult value) { counted = std::move(value); }, 1) != 0 && waitFor([&] { return counted.has_value(); }, milliseconds));
        out.counted = counted ? counted->rows : -1;
        out.about = counted && counted->truncated;
    }
    std::optional<HistoryResult> result;
    out.begun = reader.write(&consumer, std::move(table), [&](double done, qint64) { ++out.told; out.lastTold = done; },
                             [&](HistoryResult value) { result = std::move(value); }) != 0;
    if (out.begun) CHECK(waitFor([&] { return result.has_value(); }, milliseconds));
    if (result) out.result = std::move(*result);
    if (out.begun && out.result.error.isEmpty() && !out.result.cancelled) {
        std::printf("  %s%lld rows beforehand, %lld in the table\n", out.about ? "about " : "", out.counted, out.result.rows);
        CHECK(out.about ? out.counted <= out.result.rows && out.counted > 0 : out.counted == out.result.rows);
    }
    if (!out.result.error.isEmpty()) std::printf("  the table was not written: %s\n", qPrintable(out.result.error));
    return out;
}

// A table as a program reads it: quotes and all.
using Table = std::vector<QStringList>;
Table read(const QString& path)
{
    QFile file(path);
    Table rows;
    if (!file.open(QIODevice::ReadOnly)) return rows;
    const auto bytes = file.readAll();
    CHECK(bytes.startsWith("\xEF\xBB\xBF") && bytes.endsWith('\n'));
    const auto text = QString::fromUtf8(bytes);
    QStringList row;
    QString cell;
    bool quoted = false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const auto c = text[i];
        if (quoted) {
            if (c != u'"') cell += c;
            else if (i + 1 < text.size() && text[i + 1] == u'"') { cell += c; ++i; }
            else quoted = false;
        } else if (c == u'"') quoted = true;
        else if (c == u',') row << std::exchange(cell, {});
        else if (c == u'\n') { row << std::exchange(cell, {}); rows.push_back(std::exchange(row, {})); }
        else cell += c;
    }
    return rows;
}

// Two runs of a device whose values are of every kind, the first with a break; names with a comma
// and a quote; reads that failed; two requests that ended in one moment.
struct Made {
    QString folder, file = QStringLiteral("kinds.sqlite");
    QStringList runs; // the older first
    qint64 startedUtcMs = 1'763'200'000'000;
    static constexpr qint64 origin = 5'000'000'000;
    QVector<RecordedField> fields;
    RecordingStore store;
    qint64 sequence = 0;
    std::map<quint64, quint64> state; // a reading's own bits, by field

    static QByteArray raw(quint64 bits, int width)
    {
        QByteArray out;
        for (int i = 0; i < width; ++i) out.append(char(bits >> (i * 8)));
        return out;
    }
    explicit Made(const QString& at) : folder(at)
    {
        const auto add = [&](const QString& path, RecordedScalar scalar, const QString& unit = {}) {
            RecordedField field;
            field.id = quint64(fields.size() + 1);
            field.endpoint = quint32(field.id);
            field.path = path;
            field.scalar = scalar;
            field.unit = unit;
            fields.push_back(field);
        };
        add(QStringLiteral("room/Temperature"), RecordedScalar::F32, QStringLiteral("\u00b0C"));
        add(QStringLiteral("room/Pressure, \"absolute\""), RecordedScalar::F64, QStringLiteral("kPa"));
        add(QStringLiteral("room/Counter"), RecordedScalar::U64);
        add(QStringLiteral("room/Trim"), RecordedScalar::S8);
        add(QStringLiteral("room/Heating"), RecordedScalar::Boolean);
        add(QStringLiteral("room/Mode"), RecordedScalar::U8);
        fields.back().enumeration = true;
        fields.back().labels = {{raw(0, 1), QStringLiteral("Idle, waiting")}, {raw(1, 1), QStringLiteral("Run")}};
        fields.back().labelsComplete = true;
        add(QStringLiteral("room/Balance"), RecordedScalar::S64);
        add(QStringLiteral("room/Late"), RecordedScalar::S16);
    }
    RecordedSession session(qint64 key, int values)
    {
        RecordedSession out;
        out.key = key;
        out.nativeSession = out.admission = QString::number(key);
        out.fingerprint = QByteArray(8, 'k');
        out.utcMs = startedUtcMs;
        out.monotonicNs = origin;
        out.fields = fields.mid(0, values);
        return out;
    }
    bool starts(int hour, int values)
    {
        RecordingContext context;
        context.folder = folder;
        context.file = file;
        context.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        context.sourceId = QStringLiteral("local_1");
        context.sourceConfidence = QStringLiteral("connection-local");
        context.startedUtcMs = startedUtcMs + hour * 3'600'000LL;
        context.monotonicOriginNs = origin;
        context.initialSession = session(1, values);
        runs << context.runId;
        sequence = 0;
        return store.start(context) && reaches(store, RecordingStore::State::Recording);
    }
    // A request for some of the values, ended so many ms after the run began.
    bool request(qint64 key, double ms, const std::vector<int>& values, bool failed = false, int failedRow = -1)
    {
        RecordedFrame frame;
        frame.sequence = ++sequence;
        frame.session = key;
        frame.completedNs = origin + qint64(ms * 1e6);
        frame.startedNs = frame.completedNs - 1000;
        frame.utcMs = startedUtcMs;
        frame.status = failed ? 3 : 0;
        frame.count = quint8(values.size());
        for (std::size_t i = 0; i < values.size(); ++i) {
            const auto& field = fields[values[i]];
            auto& row = frame.rows[i];
            row.field = field.id;
            if (failed || int(i) == failedRow) {
                row.status = failed ? 0 : 7;
                continue;
            }
            const auto n = sequence * 31 + values[i];
            quint64 bits = 0;
            switch (field.scalar) {
            case RecordedScalar::F32: {
                const float value = n % 17 == 0 ? std::numeric_limits<float>::infinity() : 20.0F + float(n % 1000) / 7.0F;
                std::memcpy(&bits, &value, 4);
                row.width = 4;
                break;
            }
            case RecordedScalar::F64: {
                const double value = 101.325 + double(n) / 3.0 * 1e-7;
                std::memcpy(&bits, &value, 8);
                row.width = 8;
                break;
            }
            case RecordedScalar::U64: bits = 9'007'199'254'740'993ULL + quint64(n); row.width = 8; break;
            case RecordedScalar::S64: bits = quint64(-9'007'199'254'740'993LL - n); row.width = 8; break;
            case RecordedScalar::S8: bits = quint8(qint8(-n % 128)); row.width = 1; break;
            case RecordedScalar::S16: bits = quint16(qint16(-n)); row.width = 2; break;
            case RecordedScalar::Boolean: bits = n % 2; row.width = 1; break;
            default: bits = n % 3; row.width = 1; break; // 2 has no name
            }
            std::memcpy(row.raw.data(), &bits, 8);
        }
        return store.submit(frame) == RecordingStore::Submission::Queued;
    }
    QString path() const { return QDir(folder).filePath(file); }
    HistoryTable table(const QString& name) const
    {
        HistoryTable out;
        out.folder = folder;
        out.file = file;
        out.target = QDir(folder).filePath(name);
        return out;
    }
};

// A cell as it has to be, from the file's own bytes.
bool same(const QString& cell, RecordedScalar scalar, bool enumeration, const QByteArray& raw, bool good)
{
    if (!good) return cell.isEmpty();
    quint64 bits = 0;
    for (int i = 0; i < raw.size(); ++i) bits |= quint64(quint8(raw[i])) << (i * 8);
    bool number = false;
    if (enumeration) return cell == (bits == 0 ? QStringLiteral("Idle, waiting") : bits == 1 ? QStringLiteral("Run") : QString::number(bits));
    switch (scalar) {
    case RecordedScalar::Boolean: return cell == (bits ? QStringLiteral("true") : QStringLiteral("false"));
    case RecordedScalar::F32: {
        const float value = std::strtof(cell.toUtf8().constData(), nullptr);
        quint32 back = 0;
        std::memcpy(&back, &value, 4);
        return back == quint32(bits);
    }
    case RecordedScalar::F64: {
        const double value = std::strtod(cell.toUtf8().constData(), nullptr);
        quint64 back = 0;
        std::memcpy(&back, &value, 8);
        return back == bits;
    }
    case RecordedScalar::U64: return cell.toULongLong(&number) == bits && number;
    case RecordedScalar::S64: return cell.toLongLong(&number) == qint64(bits) && number;
    case RecordedScalar::S16: return cell.toInt(&number) == qint16(bits) && number;
    case RecordedScalar::S8: return cell.toInt(&number) == qint8(bits) && number;
    default: return false;
    }
}

// Every row of the table beside those of the file: the requests in the order of their ends, those that ended in
// one moment together, the values wanted alone.
void against(Made& made, const Table& table, const QString& run, const QStringList& paths, qint64 fromNs, qint64 throughNs, const char* what)
{
    Db db(made.path());
    struct Read { int column; RecordedScalar scalar; bool enumeration; QByteArray raw; bool good; };
    std::map<qint64, std::vector<Read>> rows; // by UTC in ns
    qint64 started = std::numeric_limits<qint64>::max();
    auto query = db.exec(QStringLiteral("SELECT r.utc,r.origin_ns,b.end_ns,f.path,f.scalar,f.enumeration,s.raw,b.status,s.status FROM samples s "
                                        "JOIN batches b ON b.run=s.run AND b.sequence=s.sequence JOIN fields f ON f.run=s.run AND f.session=s.session AND f.id=s.field "
                                        "JOIN runs r ON r.id=s.run WHERE (? OR r.uuid=?) ORDER BY r.utc,b.end_ns,b.sequence"), {run.isEmpty(), run});
    while (query.next()) {
        started = std::min(started, query.value(0).toLongLong() * 1'000'000);
        const auto utc = query.value(0).toLongLong() * 1'000'000 + query.value(2).toLongLong() - query.value(1).toLongLong();
        const auto column = paths.indexOf(query.value(3).toString());
        if (column < 0 || (fromNs && utc < fromNs) || (throughNs && utc > throughNs)) continue;
        const auto raw = query.value(6).toByteArray();
        rows[utc].push_back({int(column), RecordedScalar(query.value(4).toInt()), query.value(5).toInt() == 1, raw,
                             !raw.isEmpty() && !query.value(7).toInt() && !query.value(8).toInt()});
    }
    CHECK(table.size() == rows.size() + 1);
    std::size_t at = 1;
    int wrong = 0, cells = 0;
    for (const auto& [utc, reads] : rows) {
        if (at >= table.size()) break;
        const auto& row = table[at++];
        QStringList want(paths.size(), QString());
        bool good = row.size() == paths.size() + 2 &&
                    row[0] == QDateTime::fromMSecsSinceEpoch(utc / 1'000'000).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")) &&
                    row[1] == QString::number(double(utc - started) / 1e9, 'f', 3);
        QSet<int> here;
        for (const auto& each : reads) {
            ++cells;
            here.insert(each.column);
            good = good && same(row[each.column + 2], each.scalar, each.enumeration, each.raw, each.good);
        }
        for (int i = 0; good && i < paths.size(); ++i) good = here.contains(i) || row[i + 2].isEmpty();
        if (!good && ++wrong <= 3) std::printf("  %s, row %zu is \"%s\"\n", what, at - 1, qPrintable(row.join(u'|')));
    }
    std::printf("%s: %zu rows and %d readings of the file, %d rows of the table are not the same\n", what, rows.size(), cells, wrong);
    CHECK(wrong == 0 && cells > 0);
}

void kinds()
{
    const QTemporaryDir folder;
    CHECK(folder.isValid());
    Made made(QFileInfo(folder.path()).canonicalFilePath());
    // Two sessions, the second with one value more; what is read together, apart, not at all.
    CHECK(made.starts(0, 7));
    bool good = true;
    for (int i = 0; i < 3000; ++i) {
        good = good && made.request(1, 10 + i * 100, {0, 1, 2});
        if (i % 3 == 0) good = good && made.request(1, i % 2 ? 10 + i * 100 : 40 + i * 100, {3, 4, 5, 6}); // the same moment, or later
        if (i % 50 == 0) good = good && made.request(1, 60 + i * 100, {0, 4}, true) && made.request(1, 70 + i * 100, {0, 4}, false, 0);
    }
    // Two that ended out of their order.
    good = good && made.request(1, 300'020, {0}) && made.request(1, 300'015, {1});
    auto second = made.session(2, 8);
    CHECK(good && made.store.beginSession(second));
    for (int i = 0; good && i < 500; ++i) good = made.request(2, 400'000 + i * 100, {0, 7});
    CHECK(good && made.store.stop() && reaches(made.store, RecordingStore::State::Finished));
    CHECK(made.starts(30, 7));
    for (int i = 0; good && i < 400; ++i) good = made.request(1, 5 + i * 50, {0, 5});
    CHECK(good && written(made.store));

    HistoryReader reader;
    QObject consumer;
    QStringList all;
    for (const auto& field : made.fields) all << field.path;
    std::sort(all.begin(), all.end());
    // The run of two sessions, every value: by their paths.
    auto table = made.table(QStringLiteral("run.csv"));
    table.runId = made.runs[0];
    auto done = write(reader, consumer, table);
    auto rows = read(table.target);
    CHECK(done.result.error.isEmpty() && done.result.rows == qint64(rows.size()) - 1 && done.result.bytes == QFileInfo(table.target).size());
    CHECK(rows.size() > 1 && rows[0][0] == QStringLiteral("Time of day") && rows[0][1] == QStringLiteral("Seconds from start") &&
          rows[0].contains(QStringLiteral("room/Temperature (\u00b0C)")) && rows[0].contains(QStringLiteral("room/Pressure, \"absolute\" (kPa)")) &&
          rows[0].contains(QStringLiteral("room/Late")));
    against(made, rows, made.runs[0], all, 0, 0, "a run with a break");

    // Two of its values, between two times, both of them included.
    const qint64 start = made.startedUtcMs * 1'000'000;
    table = made.table(QStringLiteral("part.csv"));
    table.runId = made.runs[0];
    table.columns = {{QStringLiteral("room/Mode")}, {QStringLiteral("room/Temperature"), QStringLiteral("T, inside")}};
    table.fromUtcNs = start + 100'010'000'000;
    table.throughUtcNs = start + 200'010'000'000;
    done = write(reader, consumer, table);
    rows = read(table.target);
    CHECK(done.result.error.isEmpty() && rows.size() > 1000 && rows[0][2] == QStringLiteral("room/Mode") && rows[0][3] == QStringLiteral("T, inside"));
    against(made, rows, made.runs[0], {QStringLiteral("room/Mode"), QStringLiteral("room/Temperature")}, table.fromUtcNs, table.throughUtcNs, "a part of it");

    // A request that was sent before the last one of them, and ended after the time is over: it is no row, and none is said.
    table = made.table(QStringLiteral("edge.csv"));
    table.runId = made.runs[0];
    table.columns = {{QStringLiteral("room/Temperature")}};
    table.throughUtcNs = start + 300'017'000'000;
    done = write(reader, consumer, table);
    CHECK(done.result.error.isEmpty() && !done.about && done.result.rows == done.counted);
    against(made, read(table.target), made.runs[0], {QStringLiteral("room/Temperature")}, 0, table.throughUtcNs, "up to a moment between two");

    // The newest without its name, which is still written: up to this moment.
    table = made.table(QStringLiteral("newest.csv"));
    table.columns = {{QStringLiteral("room/Temperature")}};
    std::optional<HistoryResult> newest;
    CHECK(reader.write(&consumer, table, {}, [&](HistoryResult value) { newest = std::move(value); }) && reader.waitFor(quint64(-1), 0));
    CHECK(waitFor([&] { return newest.has_value(); }) && newest->error.isEmpty() && newest->rows == 400);
    // The second one waits for in the call, and it is there.
    std::optional<HistoryResult> again;
    const auto token = reader.write(&consumer, table, {}, [&](HistoryResult value) { again = std::move(value); });
    CHECK(token && reader.waitFor(token, 5000) && !again && read(table.target).size() == 401);
    CHECK(waitFor([&] { return again.has_value(); }));

    // Every run on the time of day.
    table = made.table(QStringLiteral("every.csv"));
    table.everyRun = true;
    table.columns = {{QStringLiteral("room/Temperature")}, {QStringLiteral("room/Late")}};
    done = write(reader, consumer, table);
    CHECK(done.result.error.isEmpty());
    against(made, read(table.target), {}, {QStringLiteral("room/Temperature"), QStringLiteral("room/Late")}, 0, 0, "every run");

    // A value of the older run beside the newer one's, from the start of each.
    table = made.table(QStringLiteral("beside.csv"));
    table.runId = made.runs[1];
    table.columns = {{QStringLiteral("room/Temperature")},
                     {QStringLiteral("room/Temperature"), QStringLiteral("room/Temperature \u00b7 yesterday"), made.runs[0], 1, 30 * 3'600'000'000'000LL}};
    done = write(reader, consumer, table);
    rows = read(table.target);
    CHECK(done.result.error.isEmpty() && rows.size() > 3000 && rows[0][3] == QStringLiteral("room/Temperature \u00b7 yesterday"));
    int own = 0, other = 0, both = 0;
    double before = -1;
    bool ordered = true;
    for (std::size_t i = 1; i < rows.size(); ++i) {
        own += !rows[i][2].isEmpty();
        other += !rows[i][3].isEmpty();
        both += !rows[i][2].isEmpty() && !rows[i][3].isEmpty();
        ordered = ordered && rows[i][1].toDouble() >= before;
        before = rows[i][1].toDouble();
    }
    std::printf("a run beside another: %d of its readings, %d of the other's, %d in one row, %s\n", own, other, both, ordered ? "in order" : "OUT OF ORDER");
    CHECK(own == 400 && other == 3000 + 1 && both == 0 && ordered); // the first begins 10 ms after its start, the other 5

    // What is not there: a run, a value, a time without a reading, a folder. No file is left, and one that was there stays.
    const auto kept = QDir(made.folder).filePath(QStringLiteral("kept.csv"));
    { QFile file(kept); CHECK(file.open(QIODevice::WriteOnly) && file.write("mine") == 4); }
    const auto mine = [&] { QFile file(kept); return file.open(QIODevice::ReadOnly) && file.readAll() == "mine"; };
    table = made.table(QStringLiteral("kept.csv"));
    table.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    CHECK(!write(reader, consumer, table).result.error.isEmpty() && mine());
    table.runId = made.runs[0];
    table.columns = {{QStringLiteral("room/Nothing")}};
    done = write(reader, consumer, table);
    CHECK(done.result.error == QStringLiteral("room/Nothing is not in this run") && mine());
    // One name of several is wrong: that is said and no table is made of the others.
    table.columns = {{QStringLiteral("room/Temperature")}, {QStringLiteral("room/Presure")}, {QStringLiteral("room/Heatin")}};
    CHECK(write(reader, consumer, table).result.error == QStringLiteral("room/Presure and room/Heatin are not in this run") && mine());
    table.everyRun = true;
    table.columns = {{QStringLiteral("room/Late")}, {QStringLiteral("a")}, {QStringLiteral("b")}, {QStringLiteral("c")}, {QStringLiteral("d")}, {QStringLiteral("e")}};
    CHECK(write(reader, consumer, table).result.error == QStringLiteral("a, b, c and 2 more are not in this recording") && mine());
    table.everyRun = false;
    table.columns.clear();
    table.fromUtcNs = start + 350'000'000'000;
    table.throughUtcNs = start + 360'000'000'000;
    done = write(reader, consumer, table);
    CHECK(done.result.error.isEmpty() && done.result.rows == 0 && mine());
    table = made.table(QStringLiteral("no such folder/a.csv"));
    done = write(reader, consumer, table);
    CHECK(done.result.error.startsWith(QStringLiteral("there is no folder ")));
    table.target.clear();
    CHECK(!write(reader, consumer, table).begun);
    CHECK(made.store.stop() && reaches(made.store, RecordingStore::State::Finished));
    CHECK(QDir(made.folder).entryList({QStringLiteral("*.csv*")}, QDir::Files).size() == 7);
}

// A table takes the place of a table, and of no recording: not of the one it is made of, by whatever name, not of another,
// nor of what lies beside one; nor of any other database. Each stays as it was, and it is said why.
void neverOverARecording()
{
    const QTemporaryDir folder;
    CHECK(folder.isValid());
    Made made(QFileInfo(folder.path()).canonicalFilePath());
    const auto at = [&](const QString& name) { return QDir(made.folder).filePath(name); };
    const auto bytesOf = [](const QString& path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(); };
    CHECK(made.starts(0, 3));
    for (int i = 0; i < 200; ++i) CHECK(made.request(1, 10 + i * 100, {0, 1, 2}));
    CHECK(made.store.stop() && reaches(made.store, RecordingStore::State::Finished));
    const auto recording = bytesOf(made.path());
    CHECK(QFile::copy(made.path(), at(QStringLiteral("another.sqlite"))) && QFile::copy(made.path(), at(QStringLiteral("named.csv"))));
    std::filesystem::create_hard_link(made.path().toStdWString(), at(QStringLiteral("same.csv")).toStdWString());
    { QFile file(at(QStringLiteral("begins.csv"))); CHECK(file.open(QIODevice::WriteOnly) && file.write(QByteArray("SQLite format 3\0 and what not", 29)) == 29); }
    { QFile file(at(QStringLiteral("another.sqlite-wal"))); CHECK(file.open(QIODevice::WriteOnly) && file.write("of the other one") == 16); }
    QStringList targets{made.path(), at(QStringLiteral("another.sqlite")), at(QStringLiteral("named.csv")), at(QStringLiteral("same.csv")),
                        at(QStringLiteral("begins.csv")), at(QStringLiteral("another.sqlite-wal")), at(QStringLiteral("./sub/../kinds.sqlite"))};
#ifdef Q_OS_WIN
    targets << made.path().toUpper();
#else
    CHECK(QFile::link(made.path(), at(QStringLiteral("link.csv"))));
    targets << at(QStringLiteral("link.csv"));
#endif
    CHECK(QDir(made.folder).mkdir(QStringLiteral("sub")));
    HistoryReader reader;
    QObject consumer;
    const auto refused = QStringLiteral("it is a recording or another database, and a table does not take its place; give the table another name");
    const auto tried = [&](const char* when) {
        for (const auto& target : std::as_const(targets)) {
            const auto before = bytesOf(target);
            auto table = made.table(QStringLiteral("x"));
            table.target = target;
            const auto done = write(reader, consumer, table);
            const bool whole = bytesOf(target) == before && bytesOf(made.path()) == recording;
            if (done.result.error != refused || !whole)
                std::printf("%s, over %s: \"%s\", %s\n", when, qPrintable(QFileInfo(target).fileName()), qPrintable(done.result.error), whole ? "it is whole" : "IT IS GONE");
            CHECK(done.result.error == refused && whole);
        }
    };
    tried("nobody has it open");
    // And nothing half made is left of any of them.
    CHECK(QDir(made.folder).entryList({QStringLiteral("*.csv*")}, QDir::Files | QDir::Hidden).size() == (targets.contains(at(QStringLiteral("link.csv"))) ? 4 : 3));
    // It goes on being recorded, by this program: the looking takes nothing from its writer.
    CHECK(made.starts(1, 3) && made.request(1, 10, {0, 1, 2}) && written(made.store));
    targets = {made.path(), at(QStringLiteral("same.csv")), made.path() + QStringLiteral("-wal"), made.path() + QStringLiteral(".lock")};
    for (const auto& target : std::as_const(targets)) {
        auto table = made.table(QStringLiteral("x"));
        table.target = target;
        CHECK(write(reader, consumer, table).result.error == refused);
        CHECK(made.request(1, 1000 + double(made.sequence) * 100, {0, 1, 2}) && written(made.store));
    }
    CHECK(made.store.stop() && reaches(made.store, RecordingStore::State::Finished));
    {
        Db db(made.path());
        auto whole = db.exec(QStringLiteral("PRAGMA integrity_check"));
        CHECK(whole.next() && whole.value(0).toString() == QStringLiteral("ok"));
        auto rows = db.exec(QStringLiteral("SELECT count(*) FROM batches"));
        CHECK(rows.next() && rows.value(0).toInt() == 205);
    }
}

// A long recording: one value, and four beside it now and then. Made by statements, for the store writes what it is
// given one request after another.
void longOne(qint64 readings)
{
    const QTemporaryDir folder;
    CHECK(folder.isValid());
    Made made(QFileInfo(folder.path()).canonicalFilePath());
    CHECK(made.starts(0, 2) && made.request(1, 1, {0, 1}) && made.store.stop() && reaches(made.store, RecordingStore::State::Finished));
    QElapsedTimer clock;
    clock.start();
    {
        Db db(made.path());
        db.exec(QStringLiteral("PRAGMA synchronous=OFF"));
        CHECK(db.db().transaction());
        const auto numbers = QStringLiteral("WITH RECURSIVE n(k) AS (SELECT 2 UNION ALL SELECT k+1 FROM n WHERE k<%1) ").arg(readings);
        db.exec(numbers + QStringLiteral("INSERT INTO batches SELECT b.run,n.k,b.session,b.cycle,b.portion,b.start_ns+n.k*100000000,b.end_ns+n.k*100000000,"
                                         "b.utc,0,0,0,0,0,b.operation,1 FROM n JOIN batches b ON b.sequence=1"));
        db.exec(numbers + QStringLiteral("INSERT INTO samples SELECT s.run,s.session,s.field,n.k,s.ordinal,0,0,s.raw FROM n JOIN samples s ON s.sequence=1 AND s.field=1"));
        db.exec(numbers + QStringLiteral("INSERT INTO samples SELECT s.run,s.session,s.field,n.k,s.ordinal,0,0,s.raw FROM n JOIN samples s ON s.sequence=1 AND s.field=2 WHERE n.k%10=0"));
        CHECK(db.db().commit());
    }
    std::printf("%lld requests made in %.1f s\n", readings, double(clock.elapsed()) / 1000);

    HistoryReader reader;
    QObject consumer, other;
    // The window's own beat, and somebody who looks at the recording meanwhile.
    qint64 longest = 0;
    QElapsedTimer beat;
    QTimer timer;
    timer.setInterval(5);
    double most = 0;
    QObject::connect(&timer, &QTimer::timeout, &timer, [&] {
        longest = std::max(longest, beat.restart());
        most = std::max(most, memory());
    });
    HistoryRequest look;
    look.folder = made.folder;
    look.file = made.file;
    look.runId = made.runs[0];
    look.session = 1;
    look.field = 1;
    look.mode = HistoryRequest::Mode::Nearest;
    look.cursorNs = made.origin + readings / 2 * 100'000'000;
    qint64 answers = 0, slowest = 0;
    QElapsedTimer asked;
    std::function<void()> ask = [&] {
        asked.start();
        (void)reader.submit(&other, look, [&](HistoryResult result) {
            CHECK(result.error.isEmpty() || result.cancelled);
            if (result.cancelled) return;
            ++answers;
            slowest = std::max(slowest, asked.elapsed());
            QTimer::singleShot(20, &other, ask);
        });
    };
    auto table = made.table(QStringLiteral("long.csv"));
    const auto first = memory();
    clock.start();
    beat.start();
    timer.start();
    ask();
    const auto done = write(reader, consumer, table, 1'800'000);
    const auto took = double(clock.elapsed()) / 1000;
    timer.stop();
    const auto size = QFileInfo(table.target).size();
    std::printf("%lld rows, %.1f MiB in %.1f s; the window's thread stood %lld ms at most, %lld others answered, each within %lld ms; "
                "%.0f MiB more memory; told %d times\n",
                done.result.rows, double(size) / 1048576, took, longest, answers, slowest, most - first, done.told);
    CHECK(done.result.error.isEmpty() && done.result.rows == readings && done.result.bytes == size && done.told > 0 && done.lastTold <= 1);
    CHECK(answers > 0);
#ifndef TELEMETRY_SANITIZED
    // Nothing of the length: the rows of two slices, the reader's pages of the file, the text that waits for the disk.
    CHECK(most - first < 40);
#endif
    // The rows are all there, one after another, and the second value in every tenth.
    {
        QFile file(table.target);
        CHECK(file.open(QIODevice::ReadOnly));
        qint64 lines = 0, second = 0;
        double before = -1;
        bool steady = true;
        file.readLine();
        for (QByteArray line = file.readLine(); !line.isEmpty(); line = file.readLine(), ++lines) {
            const auto cells = line.trimmed().split(',');
            const double at = cells.value(1).toDouble();
            steady = steady && cells.size() == 4 && !(cells[2].isEmpty() && cells[3].isEmpty()) && (lines < 2 || std::abs(at - before - 0.1) < 0.0015);
            before = at;
            second += !cells.value(2).isEmpty();
        }
        std::printf("read back: %lld rows, %lld of them with the second value, %s\n", lines, second, steady ? "a tenth of a second apart" : "NOT STEADY");
        CHECK(lines == readings && second == readings / 10 + 1 && steady);
    }
    // Cancelled on its way: at once, and nothing is left; the table that was there is.
    const auto target = QDir(made.folder).filePath(QStringLiteral("cancelled.csv"));
    table.target = target;
    std::optional<HistoryResult> ended;
    CHECK(reader.write(&consumer, table, [&](double, qint64 rows) { if (rows > readings / 20) reader.cancel(&consumer); },
                       [&](HistoryResult value) { ended = std::move(value); }));
    clock.start();
    CHECK(waitFor([&] { return ended.has_value(); }, 600'000) && ended->cancelled && ended->rows == 0);
    CHECK(waitFor([&] { return QDir(made.folder).entryList({QStringLiteral("cancelled*")}, QDir::Files).isEmpty(); }, 1000));
    CHECK(QFileInfo(QDir(made.folder).filePath(QStringLiteral("long.csv"))).size() == size);
    // A recording is begun at that place while the table is on its way: it stays, and the table is not made.
    table.target = QDir(made.folder).filePath(QStringLiteral("begun.csv"));
    const auto begun = QByteArray("SQLite format 3\0", 16) + QByteArray(84, ' ');
    ended.reset();
    CHECK(reader.write(&consumer, table, [&](double, qint64) {
                           QFile file(table.target);
                           if (!file.exists()) CHECK(file.open(QIODevice::WriteOnly) && file.write(begun) == begun.size());
                       }, [&](HistoryResult value) { ended = std::move(value); }));
    CHECK(waitFor([&] { return ended.has_value(); }, 600'000) && ended->error.startsWith(QStringLiteral("it is a recording or another database, ")));
    { QFile file(table.target); CHECK(file.open(QIODevice::ReadOnly) && file.readAll() == begun); }
    // Cancelled when it is written, and before that is heard: it is there, and said to be.
    table.target = QDir(made.folder).filePath(QStringLiteral("late.csv"));
    table.throughUtcNs = made.startedUtcMs * 1'000'000 + 100'000'000'000;
    ended.reset();
    const auto late = reader.write(&consumer, table, {}, [&](HistoryResult value) { ended = std::move(value); });
    CHECK(late && reader.waitFor(late, 20'000));
    reader.cancel(&consumer);
    CHECK(waitFor([&] { return ended.has_value(); }) && !ended->cancelled && ended->rows == 999 && QFileInfo::exists(table.target));
    table.throughUtcNs = 0;
    table.target = target;
    // And with the reader itself, which waits for its thread.
    {
        auto going = std::make_unique<HistoryReader>();
        CHECK(going->write(&consumer, table, {}, [](HistoryResult) {}));
        QThread::msleep(60);
        clock.start();
        going.reset();
        CHECK(clock.elapsed() < 1000);
        CHECK(QDir(made.folder).entryList({QStringLiteral("cancelled*")}, QDir::Files).isEmpty());
    }
}
} // namespace

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QCoreApplication application(argc, argv);
    kinds();
    neverOverARecording();
    longOne(std::max<qint64>(20'000, qEnvironmentVariable("TELEMETRY_TABLE_ROWS", QStringLiteral("150000")).toLongLong()));
    std::printf("Recording tables: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
