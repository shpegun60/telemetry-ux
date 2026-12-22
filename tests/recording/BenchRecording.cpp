// Timing of the recording store and its reader on one generated recording (the
// emulator's Rich profile, RealisticRecording.hpp). Not run by run.py: built with
// the checks, run by hand, once against each version of the library to compare.
//
//   recording_bench <folder> [samples=1500000] [paced seconds=10] [mixture|three|wide]
//
// It prints one line per measurement: "BENCH <name> <median ms> <rows or note>". MIT.
#include "RealisticRecording.hpp"
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QtGlobal>
#include <QtCore/QThread>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <optional>
#include <vector>

using namespace telemetry::recording;
namespace {
realistic::Shape shape = realistic::Shape::Mixture;
void pump(int milliseconds = 1)
{
    QCoreApplication::processEvents(QEventLoop::AllEvents, milliseconds);
    QThread::msleep(1);
}
bool waitFor(const std::function<bool()>& done, int milliseconds = 600000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < milliseconds) pump();
    return done();
}
struct Written {
    qint64 samples = 0, frames = 0, bytes = 0, peakQueued = 0;
    double seconds = 0, lagSeconds = 0;
    RecordingContext context;
    bool ok = false;
};
qint64 fileBytes(const RecordingContext& context)
{
    const auto path = QDir(context.folder).filePath(context.file);
    const QString name = QStringLiteral("bench-size");
    qint64 pages = 0;
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(path);
        if (db.open()) {
            QSqlQuery query(db);
            query.exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    pages = QFileInfo(path).size();
    return pages;
}
// Full speed: a frame is submitted as soon as the queue has room.
Written writeFast(const QString& folder, const QString& file, qint64 samples)
{
    Written out;
    out.context = realistic::context(folder, shape, file);
    RecordingStore store;
    if (!store.start(out.context, {4096, 64 * 1024 * 1024}) ||
        !waitFor([&] { return store.progress().state == RecordingStore::State::Recording; }))
        return out;
    QElapsedTimer timer;
    timer.start();
    realistic::Generator generator(shape, 1, qEnvironmentVariableIntValue("BENCH_GAPEVERY"));
    while (generator.samples() < samples) {
        while (!store.hasCapacity()) pump();
        if (store.submit(generator.next()) != RecordingStore::Submission::Queued) return out;
        out.peakQueued = std::max<qint64>(out.peakQueued, store.progress().queuedItems);
    }
    store.stop();
    out.ok = waitFor([&] { return store.progress().state == RecordingStore::State::Finished; });
    out.seconds = double(timer.elapsed()) / 1000.0;
    out.frames = generator.sequence();
    out.samples = generator.samples();
    out.ok = out.ok && store.progress().committed == out.frames;
    return out;
}
// Real time, at the measured 256 frames a second (the 78-sample shape: 250), with the
// queue the application uses (the default limits). It must never fill.
void writePaced(const QString& folder, qint64 seconds)
{
    auto context = realistic::context(folder, shape, QStringLiteral("paced/history.sqlite"));
    RecordingStore store;
    if (!store.start(context) || !waitFor([&] { return store.progress().state == RecordingStore::State::Recording; })) {
        std::printf("BENCH paced-write FAILED to start\n");
        return;
    }
    realistic::Generator generator(shape);
    QElapsedTimer timer;
    timer.start();
    qint64 peak = 0;
    bool refused = false;
    const double period = shape == realistic::Shape::Wide ? 4.0 : 3.90625; // ms
    const qint64 frames = qint64(double(seconds) * 1000.0 / period);
    for (qint64 n = 0; n != frames && !refused; ++n) {
        while (double(timer.nsecsElapsed()) / 1e6 < double(n) * period) pump(0);
        if (store.submit(generator.next()) != RecordingStore::Submission::Queued || !store.hasCapacity()) refused = true;
        peak = std::max<qint64>(peak, store.progress().queuedItems);
    }
    const double submitted = double(timer.elapsed()) / 1000.0;
    store.stop();
    const bool finished = waitFor([&] { return store.progress().state == RecordingStore::State::Finished; });
    const double lag = double(timer.elapsed()) / 1000.0 - submitted;
    std::printf("BENCH paced-write %s: %lld samples (%lld frames) in %.1f s real time, peak queue %lld frames of 128, drained %.3f s after the last frame %s\n",
                finished && !refused ? "OK" : "FELL BEHIND", (long long)generator.samples(), (long long)frames, submitted,
                (long long)peak, lag, qPrintable(store.progress().error));
}
struct Reader {
    HistoryReader reader;
    QObject consumer;
    // The result is waited for in an event loop that wakes on delivery: a sleep of
    // 1 ms lasts 15 ms on Windows and would hide every read under it.
    HistoryResult run(HistoryRequest request)
    {
        std::optional<HistoryResult> result;
        QEventLoop loop;
        if (!reader.submit(&consumer, std::move(request), [&](HistoryResult value) { result = std::move(value); loop.quit(); }))
            return HistoryResult{.error = QStringLiteral("refused: ") + reader.problem()};
        if (!result) loop.exec();
        if (!result) return HistoryResult{.error = QStringLiteral("no result")};
        if (!result->error.isEmpty()) std::printf("BENCH ERROR %s\n", qPrintable(result->error));
        return std::move(*result);
    }
};
double median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}
// One measurement: a warm-up, then the median of runs; work does what the application does
// for it, over any number of queries, and returns the rows it read.
quint64 queriesRun = 0; // the reader's, to say how many queries a measurement took
std::function<quint64()> queryCount;
void measure(const char* name, int runs, const std::function<qint64()>& work)
{
    // BENCH_ONLY=text: only the measurements whose name has it (the rest are skipped).
    const auto only = qEnvironmentVariable("BENCH_ONLY").split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (!only.isEmpty() && std::none_of(only.begin(), only.end(), [&](const QString& part) { return QString::fromLatin1(name).contains(part); })) return;
    const auto before = queryCount ? queryCount() : 0;
    qint64 rows = work();
    queriesRun = (queryCount ? queryCount() : 0) - before;
    std::vector<double> times;
    for (int i = 0; i != runs; ++i) {
        QElapsedTimer timer;
        timer.start();
        rows = work();
        times.push_back(double(timer.nsecsElapsed()) / 1e6);
    }
    std::printf("BENCH %s %.2f ms (median of %d), %lld rows, %llu queries each\n", name, median(times), runs, (long long)rows, (unsigned long long)queriesRun);
    std::fflush(stdout);
}
} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 2) return 2;
    const QString folder = QDir(QString::fromLocal8Bit(argv[1])).canonicalPath();
    const qint64 samples = argc > 2 ? QString::fromLocal8Bit(argv[2]).toLongLong() : 1500000;
    if (argc > 4) shape = QString::fromLocal8Bit(argv[4]) == QLatin1String("three") ? realistic::Shape::Three : QString::fromLocal8Bit(argv[4]) == QLatin1String("wide") ? realistic::Shape::Wide : realistic::Shape::Mixture;
    const qint64 pacedSeconds = argc > 3 ? QString::fromLocal8Bit(argv[3]).toLongLong() : 10;
    // BENCH_REUSE=1: read the file a former run left in the folder; nothing is written.
    const bool reuse = qEnvironmentVariableIsSet("BENCH_REUSE");
    Written written;
    if (reuse) {
        written.context = realistic::context(folder, shape, QStringLiteral("fast/history.sqlite"));
    } else {
        written = writeFast(folder, QStringLiteral("fast/history.sqlite"), samples);
        if (!written.ok) {
            std::printf("BENCH write FAILED\n");
            return 1;
        }
        written.bytes = fileBytes(written.context);
        std::printf("BENCH write %.0f samples/s (%lld samples, %lld frames in %.1f s), peak queue %lld\n",
                    double(written.samples) / written.seconds, (long long)written.samples, (long long)written.frames,
                    written.seconds, (long long)written.peakQueued);
        std::printf("BENCH size %lld bytes, %.1f bytes per sample\n", (long long)written.bytes, double(written.bytes) / double(written.samples));
        if (pacedSeconds > 0) writePaced(folder, pacedSeconds);
    }
    std::fflush(stdout);

    Reader reader;
    queryCount = [&] { return reader.reader.statistics().queries; };
    auto& context = written.context;
    const auto base = [&] {
        HistoryRequest request;
        request.folder = context.folder;
        request.file = context.file;
        request.runId = context.runId;
        request.session = 1;
        return request;
    };
    HistoryRequest catalog = base();
    catalog.mode = HistoryRequest::Mode::Catalog;
    catalog.maximumSeries = 4096;
    HistoryResult found = reader.run(catalog);
    if (reuse && !found.seriesList.isEmpty()) context.runId = found.seriesList.first().runId;
    measure("catalog", 5, [&] { found = reader.run(catalog); return qint64(found.seriesList.size()); });
    if (found.seriesList.size() != realistic::fieldsOf(shape)) { std::printf("BENCH catalog WRONG\n"); return 1; }
    const auto series = [&](int index) {
        for (const auto& one : std::as_const(found.seriesList))
            if (quint64(one.field) == realistic::keyOf(index)) return one;
        return HistorySeries{};
    };
    const auto number = series(0), state = series(97);
    const qint64 first = number.firstSampleNs, last = number.lastSampleNs;
    std::printf("BENCH shape %s\n", realistic::nameOf(shape));

    // Every page of a read, as RecordedTraces::read follows result.next.
    const auto all = [&](HistoryRequest request) {
        qint64 rows = 0;
        for (int page = 0; page != 4000; ++page) {
            const auto result = reader.run(request);
            if (!result.error.isEmpty()) { std::printf("BENCH ERROR %s\n", qPrintable(result.error)); return rows; }
            rows += result.columns.size() + result.points.size();
            if (!result.truncated || !result.next.valid) break;
            request.after = result.next;
        }
        return rows;
    };
    const auto trend = [&](int index) {
        const auto one = series(index);
        auto request = base();
        request.field = one.field;
        request.mode = HistoryRequest::Mode::PlotRange;
        request.shape = HistoryRequest::Shape::Columns;
        request.detail = HistoryRequest::Detail::Envelope;
        request.maximumPoints = 4096;
        request.buckets = 1024;
        const qint64 middle = first + (last - first) / 2;
        auto left = request, right = request;
        left.fromNs = first; left.throughNs = middle;
        right.fromNs = middle + 1; right.throughNs = last;
        return all(left) + all(right);
    };
    measure("trend whole run, 1 curve, 2 x 1024 buckets", 5, [&] { return trend(0); });
    measure("trend whole run, 8 curves", 3, [&] {
        qint64 rows = 0;
        for (int i : {0, 1, 2, 3, 4, 5, 6, 7}) rows += trend(i);
        return rows;
    });
    {
        auto request = base();
        request.field = state.field;
        request.mode = HistoryRequest::Mode::PlotRange;
        request.shape = HistoryRequest::Shape::Columns;
        request.detail = HistoryRequest::Detail::Changes;
        request.fromNs = first; request.throughNs = last;
        measure("trend whole run, a state's changes", 5, [&] { return all(request); });
    }
    // Zoomed in: every reading of a tenth of the run, in the middle.
    {
        auto request = base();
        request.field = number.field;
        request.mode = HistoryRequest::Mode::PlotRange;
        request.shape = HistoryRequest::Shape::Columns;
        request.detail = HistoryRequest::Detail::Every;
        request.maximumPoints = 4096;
        request.fromNs = first + (last - first) * 45 / 100;
        request.throughNs = first + (last - first) * 55 / 100;
        measure("zoomed full read, 10 % of the run", 5, [&] { return all(request); });
        request.fromNs = first + (last - first) * 49 / 100;
        request.throughNs = first + (last - first) * 51 / 100;
        measure("zoomed full read, 2 % of the run", 5, [&] { return all(request); });
    }
    // Follow: the readings after the one last read, a half second  behind the end.
    {
        auto request = base();
        request.field = number.field;
        request.mode = HistoryRequest::Mode::PlotRange;
        request.shape = HistoryRequest::Shape::Columns;
        request.detail = HistoryRequest::Detail::Every;
        request.maximumPoints = 4096;
        request.fromNs = last - 500'000'000;
        request.throughNs = std::numeric_limits<qint64>::max();
        request.after = {request.fromNs, std::numeric_limits<qint64>::max(), 31, true};
        measure("follow poll (0.5 s behind)", 15, [&] { return all(request); });
    }
    // A poll of a value that has been silent since: the range after its last reading.
    {
        auto request = base();
        request.field = number.field;
        request.mode = HistoryRequest::Mode::PlotRange;
        request.shape = HistoryRequest::Shape::Columns;
        request.detail = HistoryRequest::Detail::Every;
        request.maximumPoints = 4096;
        request.fromNs = last + 1'000'000'000;
        request.throughNs = std::numeric_limits<qint64>::max();
        request.after = {request.fromNs, std::numeric_limits<qint64>::max(), 31, true};
        measure("poll of a silent value", 15, [&] { return all(request); });
    }
    // Next change of a state: the first change after a cursor in the middle.
    {
        auto request = base();
        request.field = state.field;
        request.mode = HistoryRequest::Mode::PlotRange;
        request.shape = HistoryRequest::Shape::Points;
        request.detail = HistoryRequest::Detail::Changes;
        request.maximumPoints = 4;
        const qint64 cursor = first + (last - first) / 2;
        request.fromNs = cursor;
        request.throughNs = last;
        measure("next change (a state, from the middle)", 15, [&] {
            const auto result = reader.run(request);
            return qint64(result.points.size());
        });
        auto before = request;
        before.mode = HistoryRequest::Mode::AtOrBefore;
        before.cursorNs = cursor;
        measure("previous change / readout at a cursor (AtOrBefore)", 15, [&] { return qint64(reader.run(before).points.size()); });
        auto nearest = request;
        nearest.mode = HistoryRequest::Mode::Nearest;
        nearest.cursorNs = cursor;
        measure("nearest to a cursor (Measure)", 15, [&] { return qint64(reader.run(nearest).points.size()); });
    }
    // Copy values and CSV: every row of one value, exact bytes.
    {
        auto request = base();
        request.field = number.field;
        request.mode = HistoryRequest::Mode::RawRange;
        request.shape = HistoryRequest::Shape::Points;
        request.maximumPoints = 4096;
        request.fromNs = first;
        request.throughNs = last;
        measure("raw range, whole run, one value (CSV)", 3, [&] { return all(request); });
    }
    {
        auto request = base();
        request.field = number.field;
        request.mode = HistoryRequest::Mode::LatestPlot;
        request.shape = HistoryRequest::Shape::Columns;
        request.detail = HistoryRequest::Detail::Every;
        measure("latest 10 s window", 15, [&] { return all(request); });
    }
    return 0;
}
