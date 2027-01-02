// The bounded read path; no transport/provider references. MIT.
#include "RecordingHistory.hpp"
#include "LocalPath.hpp"
#include "RecordingSql.hpp"
#include "RecordingThreads.hpp"
#include "RecordingTable.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLockFile>
#include <QtCore/QMutex>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QSysInfo>
#include <QtCore/QThread>
#include <QtCore/QUuid>
#include <QtCore/QWaitCondition>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <algorithm>
#include <array>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <tuple>
#include <vector>
#ifdef Q_OS_UNIX
#include <cerrno>
#include <csignal>
#include <sys/stat.h>
#endif
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace telemetry::recording {
using detail::fail;
using detail::ReadFailure;
using detail::scalar;
using detail::sql;
namespace {
constexpr int applicationId = 0x544c5231;
// A range is read in pages, keyed on (t, sequence, ordinal). A page with gap
// events sorts every remaining row of the range before its first row (a
// UNION ALL under ORDER BY), so the page count multiplies that work: 16
// curves of 6,000 rows took 3.2 s at 256 rows a page, 0.5 s at 4,096. The
// cancel flag is still read at every row; results do not depend on it.
constexpr int pageRows = 4096;
#ifdef Q_OS_WIN
constexpr auto pathCase = Qt::CaseInsensitive;
#else
constexpr auto pathCase = Qt::CaseSensitive;
#endif
QString checkedPath(const HistoryRequest& request)
{
    const QFileInfo root(request.folder);
    if (!root.isDir() || linkedComponent(request.folder) || root.canonicalFilePath().compare(request.folder, pathCase) != 0)
        fail(QStringLiteral("The recording's folder is unavailable or linked."));
    if (!databaseName(request.file))
        fail(QStringLiteral("Expected a name ending in .sqlite inside the recording's folder."));
    const auto path = QDir(request.folder).filePath(request.file);
    if (!QFileInfo(path).isFile() || linkedComponent(path)) fail(QStringLiteral("The history database is missing, linked or not a file."));
    for (const auto* suffix : {"-wal", "-shm", "-journal"})
        if (linkedComponent(path + QLatin1String(suffix))) fail(QStringLiteral("A SQLite history sidecar is linked."));
    return path;
}
// The program that has this number now, called as QLockFile writes it into its file; "" where that cannot be
// known, nothing where there is none.
std::optional<QString> programOf(qint64 process)
{
#ifdef Q_OS_WIN
    const auto other = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(process));
    if (!other) return GetLastError() == ERROR_ACCESS_DENIED ? std::optional(QString()) : std::nullopt;
    DWORD code = 0, length = 32768;
    std::vector<wchar_t> image(length);
    const bool runs = GetExitCodeProcess(other, &code) && code == STILL_ACTIVE;
    const bool named = runs && QueryFullProcessImageNameW(other, 0, image.data(), &length);
    CloseHandle(other);
    if (!runs) return std::nullopt;
    return named ? QFileInfo(QString::fromWCharArray(image.data(), int(length))).completeBaseName() : QString();
#else
    if (::kill(pid_t(process), 0) != 0 && errno != EPERM) return std::nullopt;
    auto image = QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(process));
    if (const auto gone = QStringLiteral(" (deleted)"); image.endsWith(gone)) image.chop(gone.size());
    return image.section(u'/', -1);
#endif
}
// Whose lock lies beside the file, if it is held: a program that was ended leaves its own
// behind, and is no writer. It is looked at and never taken: that would be in a writer's way.
// lately: whether something was written a short time ago, for a writer of whom nobody here can know more.
HistoryWriter writerOf(const QString& path, const std::function<bool()>& lately)
{
    qint64 process = 0;
    QString host, name;
    if (const QLockFile lock(extendedLengthPath(path) + QStringLiteral(".lock")); !lock.getLockInfo(&process, &host, &name) || process <= 0)
        return HistoryWriter::None;
    const auto perhaps = [&] { return lately() ? HistoryWriter::Another : HistoryWriter::None; };
    // In a folder of the network, or one that was copied: whether a program of another computer still runs nobody here knows.
    if (!host.isEmpty() && host.compare(QSysInfo::machineHostName(), Qt::CaseInsensitive) != 0) return perhaps();
    if (process == QCoreApplication::applicationPid()) return HistoryWriter::ThisProgram;
    const auto program = programOf(process);
    if (!program) return HistoryWriter::None;
    if (program->isEmpty() || name.isEmpty()) return perhaps();
    // Another one has got the number since.
    return program->compare(name, pathCase) == 0 ? HistoryWriter::Another : HistoryWriter::None;
}
// The code a recording of the older form fails with (HistoryResult::oldPaths).
constexpr QLatin1StringView oldPathsCode{"old-paths"};
int schema(QSqlDatabase& db)
{
    const int version = scalar(db, QStringLiteral("PRAGMA user_version")).toInt();
    const bool ours = scalar(db, QStringLiteral("PRAGMA application_id")).toInt() == applicationId;
    // Versions 1 to 6 are older formats: not read, not converted.
    if (ours && version >= 1 && version < recordingVersion)
        throw ReadFailure(recordingOldPathsWords(), oldPathsCode);
    if (ours && version > recordingVersion) throw ReadFailure(recordingNewerWords());
    if (!ours || version != recordingVersion)
        fail(QStringLiteral("Unsupported history database application/version."));
    const std::pair<const char*, const char*> tables[] = {
        {"runs", "id,uuid,source,confidence,utc,origin_ns,state,reason"},
        {"sessions", "run,key,native,admission,fingerprint,utc,mono_ns"},
        {"fields", "run,session,id,path,enumeration,scalar,width,endpoint"},
        {"batches", "run,sequence,session,cycle,portion,start_ns,end_ns,utc,status,dispatch,endpoint_status,codec,value_status,operation,disposition"},
        {"samples", "run,session,field,sequence,ordinal,status,value_status,raw"},
        {"events", "id,run,session,sequence,kind,reason"}};
    for (const auto& [table, expected] : tables) {
        if (scalar(db, QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='table' AND name=?"), {QLatin1String(table)}).toInt() != 1)
            fail(QStringLiteral("The recording schema is incomplete."));
        QStringList columns;
        auto info = sql(db, QStringLiteral("PRAGMA table_info(%1)").arg(QLatin1String(table)));
        while (info.next()) columns.push_back(info.value(1).toString());
        if (columns.join(u',') != QLatin1String(expected)) fail(QStringLiteral("The recording schema columns do not match version 7."));
    }
    for (const auto& [table, expected] : std::array{
             std::pair{"enum_metadata", "run,session,field,complete"},
             std::pair{"enum_labels", "run,session,field,ordinal,raw,name"}}) {
        if (scalar(db, QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='table' AND name=?"), {QLatin1String(table)}).toInt() != 1)
            fail(QStringLiteral("The recording enum metadata schema is incomplete."));
        QStringList columns;
        auto info = sql(db, QStringLiteral("PRAGMA table_info(%1)").arg(QLatin1String(table)));
        while (info.next()) columns.push_back(info.value(1).toString());
        if (columns.join(u',') != QLatin1String(expected))
            fail(QStringLiteral("The recording enum metadata columns do not match version 7."));
    }
    // The samples are their own primary key (WITHOUT ROWID): a value's readings
    // are a range of it, in this order.
    QStringList key(5);
    auto keyInfo = sql(db, QStringLiteral("PRAGMA table_info(samples)"));
    while (keyInfo.next()) {
        const int at = keyInfo.value(5).toInt();
        if (at >= 1 && at <= 5) key[at - 1] = keyInfo.value(1).toString();
    }
    if (key.join(u',') != u"run,session,field,sequence,ordinal") fail(QStringLiteral("The recording schema is incomplete."));
    // The index every range is read from; the writer makes it when it opens the file.
    if (scalar(db, QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='index' AND name='batch_end'")).toInt() != 1)
        fail(QStringLiteral("The recording schema is incomplete."));
    return version;
}
int width(RecordedScalar value)
{
    switch (value) {
    case RecordedScalar::Boolean: case RecordedScalar::U8: case RecordedScalar::S8: return 1;
    case RecordedScalar::U16: case RecordedScalar::S16: return 2;
    case RecordedScalar::U32: case RecordedScalar::S32: case RecordedScalar::F32: return 4;
    case RecordedScalar::U64: case RecordedScalar::S64: case RecordedScalar::F64: return 8;
    }
    return 0;
}
// limits: with the value's declared unit and range, columns 20 to 22.
// The readings a series' first and last time are taken over (see the comment in seriesSql):
// the Catalog reads 100s of series and takes 8; the one series a read is about takes all
// the readings a push waiting behind a read can lie out of order by.
constexpr int catalogWindow = 8, seriesWindow = 257;
QString seriesSql(bool limits = false, int window = catalogWindow)
{
    // A series' first and last time are the earliest end of its first `window`
    // recorded readings and the latest of its last `window`, found by the key's ends.
    // A read takes its sequence when it is sent and a push that waited behind it is
    // numbered later but keeps its earlier time, so the readings lie out of time order
    // by at most 256 places (DynamicWatchlist::makeRoomWaiting, RecordedFrame): a window
    // of 257 holds the true first and last; the Catalog takes 8, one ordinary inversion
    // wide, for its hundreds of series.
    const auto text = QStringLiteral(
        "SELECT r.uuid,f.session,f.id,r.source,r.confidence,s.native,s.admission,s.fingerprint,f.path,f.enumeration,f.scalar,f.width,r.origin_ns,"
        "(SELECT min(b.end_ns) FROM batches b WHERE b.run=f.run AND b.sequence IN (SELECT v.sequence FROM samples v "
        "WHERE v.run=f.run AND v.session=f.session AND v.field=f.id ORDER BY v.sequence LIMIT %3)),"
        "(SELECT max(b.end_ns) FROM batches b WHERE b.run=f.run AND b.sequence IN (SELECT v.sequence FROM samples v "
        "WHERE v.run=f.run AND v.session=f.session AND v.field=f.id ORDER BY v.sequence DESC LIMIT %3)),f.endpoint,"
        "r.utc,r.state,s.utc,s.mono_ns%1 "
        "FROM fields f JOIN sessions s ON s.run=f.run AND s.key=f.session JOIN runs r ON r.id=f.run %2");
    const auto count = QString::number(window);
    return limits ? text.arg(QStringLiteral(",l.unit,l.low,l.high"),
                             QStringLiteral("LEFT JOIN field_limits l ON l.run=f.run AND l.session=f.session AND l.field=f.id "), count)
                  : text.arg(QString(), QString(), count);
}
HistorySeries series(QSqlQuery& query)
{
    HistorySeries result;
    result.runId = query.value(0).toString(); result.session = query.value(1).toLongLong();
    bool validField = false, validEndpoint = false;
    const auto field = query.value(2).toLongLong(&validField);
    const auto endpoint = query.value(15).toLongLong(&validEndpoint);
    // A whole Field is its endpoint; a value inside one is keyed above 2^32
    // with its endpoint in the low word.
    const bool identity = validField && validEndpoint && field >= 0 && field < (qint64{1} << 51) &&
        endpoint >= 0 && endpoint <= qint64(std::numeric_limits<quint32>::max()) &&
        (field <= qint64(std::numeric_limits<quint32>::max()) ? field == endpoint : quint32(field) == quint32(endpoint));
    if (!identity || result.session <= 0 || QUuid::fromString(result.runId).isNull())
        fail(QStringLiteral("Invalid recording series identity."));
    result.field = field;
    result.endpoint = quint32(endpoint);
    result.sourceId = query.value(3).toString(); result.sourceConfidence = query.value(4).toString();
    result.nativeSession = query.value(5).toString(); result.admission = query.value(6).toString();
    result.fingerprint = query.value(7).toByteArray(); result.path = query.value(8).toString();
    const int enumeration = query.value(9).toInt(), scalarCode = query.value(10).toInt();
    if (scalarCode < int(RecordedScalar::Boolean) || scalarCode > int(RecordedScalar::F64))
        fail(QStringLiteral("Unknown recording scalar code."));
    result.enumeration = enumeration == 1; result.scalar = RecordedScalar(scalarCode); result.width = query.value(11).toInt();
    result.runMonotonicOriginNs = query.value(12).toLongLong();
    result.runUtcMs = query.value(16).toLongLong();
    result.runState = query.value(17).toString().left(32);
    result.sessionUtcMs = query.value(18).toLongLong();
    result.sessionMonotonicNs = query.value(19).toLongLong();
    result.hasSamples = !query.value(13).isNull();
    if (result.hasSamples) {
        result.firstSampleNs = query.value(13).toLongLong(); result.lastSampleNs = query.value(14).toLongLong();
        // Never a reason to refuse a file: the pair is put in order.
        if (result.lastSampleNs < result.firstSampleNs) std::swap(result.firstSampleNs, result.lastSampleNs);
    }
    if (result.sourceId.isEmpty() || result.sourceId.size() > 256 ||
        (result.sourceConfidence != u"device" && result.sourceConfidence != u"connection-local") ||
        result.nativeSession.isEmpty() || result.nativeSession.size() > 128 || result.admission.isEmpty() || result.admission.size() > 128 ||
        result.fingerprint.isEmpty() || result.fingerprint.size() > 64 ||
        result.path.isEmpty() || result.path.size() > 2048 || (enumeration != 0 && enumeration != 1) ||
        result.runMonotonicOriginNs < 0 || result.runUtcMs < 0 || result.sessionUtcMs < 0 || result.sessionMonotonicNs < 0 ||
        result.runState.isEmpty() ||
        (result.hasSamples && (result.firstSampleNs < 0 || result.lastSampleNs < result.firstSampleNs)) ||
        !width(result.scalar) || width(result.scalar) != result.width ||
        (result.enumeration && (result.scalar == RecordedScalar::Boolean || result.scalar == RecordedScalar::F32 || result.scalar == RecordedScalar::F64)))
        fail(QStringLiteral("Invalid recording field metadata."));
    return result;
}
// How often a session was read at one end of it, its newest or its oldest: the middle one of the nine times beside that end
// between two cycles, so that neither a silence or two among them counts, nor a pace of long before. Where a device pushes
// all of its readings are of one cycle, and it is the times between those. 0 where that does not say it: one reading, or the
// requests of one cycle, which follow one another as fast as they are answered.
qint64 paceOf(QSqlDatabase& db, qint64 run, qint64 session, bool newest)
{
    constexpr std::size_t taken = 10;
    constexpr int requests = 300; // no cycle has as many: 8,192 values, 32 in each
    auto rows = sql(db, QStringLiteral("SELECT end_ns,cycle,portion FROM batches WHERE run=? AND session=? ORDER BY end_ns %1 LIMIT ?")
        .arg(newest ? QLatin1String("DESC") : QLatin1String("ASC")), {run, session, int(taken) * requests});
    std::vector<qint64> cycles, readings; // an end of each cycle, and the first of those of the one at the end
    qint64 cycle = 0;
    bool parts = false;
    for (int read = 0; rows.next() && (read < requests || cycles.size() > 1); ++read) {
        const auto ns = rows.value(0).toLongLong(), of = rows.value(1).toLongLong();
        // One that ended out of its order is of a cycle that was there already.
        if (cycles.empty() || (newest ? of < cycle : of > cycle)) {
            cycles.push_back(ns);
            cycle = of;
            if (cycles.size() == taken) break;
        }
        if (cycles.size() > 1) continue;
        parts = parts || rows.value(2).toLongLong() > 0;
        if (readings.size() < taken && (readings.empty() || readings.back() != ns)) readings.push_back(ns);
    }
    auto& ends = cycles.size() > 1 ? cycles : readings;
    if (ends.size() < 2 || (cycles.size() == 1 && parts)) return 0;
    for (std::size_t i = 0; i + 1 < ends.size(); ++i) ends[i] = std::abs(ends[i + 1] - ends[i]);
    ends.pop_back();
    // Of two the shorter one: a silence is not the pace.
    const auto middle = ends.begin() + std::ptrdiff_t((ends.size() - 1) / 2);
    std::nth_element(ends.begin(), middle, ends.end());
    return *middle;
}
// Which sessions are no break of their run (HistoryRun::goesOnFrom).
void goingOn(QSqlDatabase& db, const QVector<qint64>& keys, const QVector<QString>& connections, QVector<HistoryRun>& runs)
{
    // What a computer may stand still between two readings: within a session the line goes over that as well.
    constexpr qint64 hiccup = 250'000'000;
    const auto others = [&](qsizetype at) { return runs[at].reason == u"values" || runs[at].reason == u"watchlist"; };
    // Asked of the file once for each end of a session, and only where a hole is looked at.
    std::vector<std::array<std::optional<qint64>, 2>> asked(std::size_t(runs.size()));
    const auto own = [&](qsizetype at, bool newest) {
        auto& pace = asked[std::size_t(at)][newest];
        if (!pace) pace = runs[at].hasSamples ? paceOf(db, keys[at], runs[at].session, newest) : 0;
        return *pace;
    };
    // One that was over after a reading does not say it, nor does one cycle: the nearest one of its connection does.
    const auto paceAt = [&](qsizetype at, bool newest) {
        if (const auto pace = own(at, newest)) return pace;
        const auto same = [&](qsizetype other) {
            return other >= 0 && other < runs.size() && keys[other] == keys[at] && connections[other] == connections[at];
        };
        bool older = true, newer = true;
        for (qsizetype by = 1; older || newer; ++by) {
            older = older && same(at + by);
            newer = newer && same(at - by);
            if (const auto pace = older ? own(at + by, true) : 0) return pace;
            if (const auto pace = newer ? own(at - by, false) : 0) return pace;
        }
        return qint64(0);
    };
    for (qsizetype i = 0; i < runs.size(); ++i) {
        if (!runs[i].hasSamples || !others(i)) continue;
        // One without a reading, changed again before any came, is passed over.
        auto before = i + 1;
        while (before < runs.size() && keys[before] == keys[i] && !runs[before].hasSamples && others(before)) ++before;
        if (before == runs.size() || keys[before] != keys[i] || !runs[before].hasSamples || connections[before] != connections[i]) continue;
        const auto away = runs[i].firstSampleNs - runs[before].lastSampleNs;
        // About two readings, by the pace before the change or by the one after it.
        const auto within = [away](qint64 pace) { return away <= std::max(pace + hiccup, pace / 2 * 5); };
        if (within(0) || within(paceAt(before, true)) || within(paceAt(i, false)))
            runs[i].goesOnFrom = runs[before].session;
    }
}
// Whether the newest reading of a run is of a short time ago, by how often it is read.
bool writtenLately(QSqlDatabase& db, const HistoryRun& run)
{
    constexpr qint64 shortMs = 10 * 60 * 1000;
    auto last = run.sessionUtcMs;
    qint64 step = 0;
    if (run.hasSamples) {
        last = run.utcMs + (run.lastSampleNs - run.monotonicOriginNs) / 1'000'000;
        step = paceOf(db, scalar(db, QStringLiteral("SELECT id FROM runs WHERE uuid=?"), {run.runId}).toLongLong(), run.session, true) / 1'000'000;
    }
    return QDateTime::currentMSecsSinceEpoch() - last <= std::max(shortMs, 3 * step);
}
// The first answered request of a session from one end of it, 0 where none was. SQLite goes by the index past those without
// an answer: a million of them, more than a day of ten a second, take it a quarter of a second.
qint64 valueFrom(QSqlDatabase& db, qint64 run, const HistoryRun& session, bool newest)
{
    auto rows = sql(db, QStringLiteral("SELECT end_ns FROM batches WHERE run=? AND session=? AND %1 ORDER BY end_ns %2 LIMIT 1")
        .arg(detail::answeredBatch(), newest ? QLatin1String("DESC") : QLatin1String("ASC")), {run, session.session});
    return rows.next() ? rows.value(0).toLongLong() : 0;
}
// Every run and session, newest first, as the Catalog's series are ordered. Their times come
// from the ends of batch_end: every completed request left at least one sample. The runs'
// integers come back beside them.
QVector<qint64> runsOf(QSqlDatabase& db, const HistoryRequest& request, const std::atomic_bool& cancelled, HistoryResult& result)
{
    auto rows = sql(db, QStringLiteral(
        "SELECT r.uuid,r.state,s.key,r.utc,r.origin_ns,s.utc,s.mono_ns,s.run,"
        "(SELECT min(b.end_ns) FROM batches b WHERE b.run=s.run AND b.session=s.key),"
        "(SELECT max(b.end_ns) FROM batches b WHERE b.run=s.run AND b.session=s.key),r.confidence='connection-local',s.native,"
        "(SELECT %1 FROM batches b WHERE b.run=s.run AND b.session=s.key ORDER BY b.end_ns LIMIT 1),"
        "(SELECT %1 FROM batches b WHERE b.run=s.run AND b.session=s.key ORDER BY b.end_ns DESC LIMIT 1),"
        "CASE r.confidence WHEN 'device' THEN r.source ELSE '' END "
        "FROM sessions s JOIN runs r ON r.id=s.run ORDER BY r.utc DESC,s.run,s.key DESC LIMIT ?").arg(detail::answeredBatch()), {request.maximumSessions + 1});
    // One look at all of them: a file from before the index has it looked for among its events once.
    QHash<QPair<qint64, qint64>, QString> reasons;
    for (auto why = sql(db, QStringLiteral("SELECT run,session,reason FROM events WHERE kind='session'")); why.next();)
        reasons.insert({why.value(0).toLongLong(), why.value(1).toLongLong()}, why.value(2).toString().left(64));
    QVector<qint64> keys;
    QVector<QString> connections;
    while (rows.next() && !cancelled.load(std::memory_order_relaxed)) {
        if (result.runs.size() == request.maximumSessions) { result.sessionsTruncated = true; break; }
        HistoryRun run;
        run.runId = rows.value(0).toString();
        run.state = rows.value(1).toString().left(32);
        run.session = rows.value(2).toLongLong();
        run.utcMs = rows.value(3).toLongLong(); run.monotonicOriginNs = rows.value(4).toLongLong();
        run.sessionUtcMs = rows.value(5).toLongLong(); run.sessionMonotonicNs = rows.value(6).toLongLong();
        run.hasSamples = !rows.value(8).isNull();
        run.firstSampleNs = rows.value(8).toLongLong(); run.lastSampleNs = rows.value(9).toLongLong();
        if (QUuid::fromString(run.runId).isNull() || run.session <= 0 || run.state.isEmpty() || run.utcMs < 0 ||
            run.monotonicOriginNs < 0 || run.sessionUtcMs < 0 || run.sessionMonotonicNs < 0 || run.firstSampleNs < 0)
            fail(QStringLiteral("Invalid recording run or session."));
        if (run.hasSamples) {
            const auto key = rows.value(7).toLongLong();
            run.firstValueNs = rows.value(12).toBool() ? run.firstSampleNs : valueFrom(db, key, run, false);
            run.lastValueNs = !run.firstValueNs ? 0 : rows.value(13).toBool() ? run.lastSampleNs : valueFrom(db, key, run, true);
        }
        run.reason = reasons.value({rows.value(7).toLongLong(), run.session});
        run.sourceId = rows.value(14).toString().left(256);
        const auto own = rows.value(11).toString();
        if (!keys.isEmpty() && keys.back() == rows.value(7).toLongLong())
            result.runs.back().maybeAnother = rows.value(10).toBool() && own != connections.back();
        connections.push_back(own);
        result.runs.push_back(std::move(run));
        keys.push_back(rows.value(7).toLongLong());
    }
    goingOn(db, keys, connections, result.runs);
    return keys;
}
// The unit and the range of a Catalog row (seriesSql(true)).
void limitsOf(const QSqlQuery& query, HistorySeries& result)
{
    if (query.value(20).isNull()) return;
    result.unit = query.value(20).toString();
    result.low = query.value(21).toByteArray();
    result.high = query.value(22).toByteArray();
    const bool bounded = !result.low.isEmpty() || !result.high.isEmpty();
    if (result.unit.size() > 32 || (bounded && (result.low.size() != result.width || result.high.size() != result.width)) ||
        result.enumeration || result.scalar == RecordedScalar::Boolean)
        fail(QStringLiteral("Invalid recorded unit or range."));
}
// The rows of a statement of seriesSql() into the list, up to maximumSeries of them.
void seriesInto(QSqlQuery& rows, bool limits, const HistoryRequest& request, const std::atomic_bool& cancelled, HistoryResult& result)
{
    while (rows.next() && !cancelled.load(std::memory_order_relaxed)) {
        if (result.seriesList.size() == request.maximumSeries) { result.truncated = true; break; }
        result.seriesList.push_back(series(rows));
        if (limits) limitsOf(rows, result.seriesList.back());
    }
}
// Whether the file keeps units and ranges: one from before CL-3 does not.
bool keepsLimits(QSqlDatabase& db)
{
    if (!scalar(db, QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='table' AND name='field_limits'")).toInt())
        return false;
    QStringList columns;
    auto info = sql(db, QStringLiteral("PRAGMA table_info(field_limits)"));
    while (info.next()) columns.push_back(info.value(1).toString());
    if (columns.join(u',') != u"run,session,field,unit,low,high") fail(QStringLiteral("The recorded units do not match version 7."));
    return true;
}
HistorySeries series(QSqlDatabase& db, const HistoryRequest& request, qint64 run)
{
    auto query = sql(db, seriesSql(false, seriesWindow) + QStringLiteral("WHERE f.run=? AND f.session=? AND f.id=?"),
        {run, request.session, request.field});
    if (!query.next()) fail(QStringLiteral("The requested run/session/field does not exist."));
    auto result = series(query);
    if (query.next()) fail(QStringLiteral("The recording field identity is ambiguous."));
    return result;
}
void enumLabels(QSqlDatabase& db, HistorySeries& definition, qint64 run)
{
    if (!definition.enumeration) return;
    const QVariantList identity{run, definition.session, definition.field};
    auto metadata = sql(db, QStringLiteral("SELECT complete,typeof(complete) FROM enum_metadata WHERE run=? AND session=? AND field=?"), identity);
    if (!metadata.next()) return;
    const auto complete = metadata.value(0).toLongLong();
    if (metadata.value(1).toString() != u"integer" || (complete != 0 && complete != 1) || metadata.next())
        fail(QStringLiteral("Invalid frozen enum metadata."));
    definition.labelsComplete = complete == 1;
    auto labels = sql(db, QStringLiteral("SELECT ordinal,substr(raw,1,9),substr(name,1,257),typeof(raw),typeof(name),typeof(ordinal) FROM enum_labels WHERE run=? AND session=? AND field=? ORDER BY ordinal LIMIT 257"), identity);
    QSet<QByteArray> seen;
    while (labels.next()) {
        const auto raw = labels.value(1).toByteArray();
        const auto name = labels.value(2).toString();
        if (definition.labels.size() == 256 || labels.value(0).toLongLong() != definition.labels.size() ||
            raw.size() != definition.width || name.isEmpty() || name.size() > 256 || seen.contains(raw) ||
            labels.value(3).toString() != u"blob" || labels.value(4).toString() != u"text" || labels.value(5).toString() != u"integer")
            fail(QStringLiteral("Invalid or excessive frozen enum labels."));
        seen.insert(raw);
        definition.labels.push_back({raw, name});
    }
}
std::optional<double> plottable(RecordedScalar scalarCode, const QByteArray& raw)
{
    quint64 bits = 0;
    for (int i = 0; i < raw.size(); ++i) bits |= quint64(quint8(raw[i])) << (i * 8);
    if (scalarCode == RecordedScalar::Boolean) return bits <= 1 ? std::optional<double>(double(bits)) : std::nullopt;
    if (scalarCode == RecordedScalar::F32) {
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
        const quint32 narrow = quint32(bits); float value;
        std::memcpy(&value, &narrow, sizeof(value));
        return std::isfinite(value) ? std::optional<double>(double(value)) : std::nullopt;
    }
    if (scalarCode == RecordedScalar::F64) {
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
        double value; std::memcpy(&value, &bits, sizeof(value));
        return std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
    }
    constexpr quint64 maximumExactInteger = (quint64(1) << 53) - 1;
    const bool isSigned = scalarCode == RecordedScalar::S8 || scalarCode == RecordedScalar::S16 ||
        scalarCode == RecordedScalar::S32 || scalarCode == RecordedScalar::S64;
    if (isSigned && (bits & (quint64(1) << (raw.size() * 8 - 1)))) {
        const quint64 mask = raw.size() == 8 ? std::numeric_limits<quint64>::max() : (quint64(1) << (raw.size() * 8)) - 1;
        const quint64 magnitude = ((~bits) & mask) + 1;
        return magnitude <= maximumExactInteger ? std::optional<double>(-double(magnitude)) : std::nullopt;
    }
    return bits <= maximumExactInteger ? std::optional<double>(double(bits)) : std::nullopt;
}
auto key(const HistoryKey& value) { return std::tuple(value.monotonicNs, value.sequence, value.ordinal); }
template <class Row>
HistoryPoint point(const Row& row, const HistorySeries& definition)
{
    HistoryPoint result;
    result.key = {row.value(0).toLongLong(), row.value(1).toLongLong(), row.value(2).toInt(), true};
    result.itemStatus = row.value(3).toInt(); result.itemValueStatus = row.value(15).toInt(); result.raw = row.value(4).toByteArray();
    result.status = row.value(5).toInt(); result.dispatch = row.value(6).toInt(); result.endpointStatus = row.value(7).toInt();
    result.codec = row.value(8).toInt(); result.valueStatus = row.value(9).toInt();
    const int operation = row.value(10).toInt(), disposition = row.value(11).toInt();
    if (operation < 1 || operation > 3 || disposition < 1 || disposition > 3)
        fail(QStringLiteral("Unknown history operation/disposition."));
    result.operation = RecordedOperation(operation); result.disposition = FrameDisposition(disposition);
    result.utcMs = row.value(12).toLongLong(); result.startedNs = row.value(13).toLongLong();
    const bool event = row.value(14).toBool();
    if (result.key.monotonicNs < 0 || result.key.sequence <= 0 || result.key.ordinal < -1 || result.key.ordinal > 31 ||
        result.startedNs < 0 || result.startedNs > result.key.monotonicNs || result.utcMs < 0 ||
        (result.operation != RecordedOperation::FieldRead && result.operation != RecordedOperation::ReadMany &&
            result.operation != RecordedOperation::Batch) ||
        (result.disposition != FrameDisposition::Applied && result.disposition != FrameDisposition::Failed && result.disposition != FrameDisposition::Drained) ||
        (row.value(16).toString() != u"null" && row.value(16).toString() != u"blob") ||
        (event && !result.raw.isEmpty()) || (!result.raw.isEmpty() && result.raw.size() != definition.width))
        fail(QStringLiteral("A history row has invalid type, width, order or disposition."));
    if (event) result.gap = HistoryPoint::Gap::Event;
    else if (result.status || result.dispatch || result.endpointStatus || result.codec || result.valueStatus || result.itemStatus || result.itemValueStatus || result.raw.isEmpty())
        result.gap = HistoryPoint::Gap::Status;
    else if (result.disposition != FrameDisposition::Applied) result.gap = HistoryPoint::Gap::Drained;
    else {
        result.plot = plottable(definition.scalar, result.raw);
        if (!result.plot) result.gap = HistoryPoint::Gap::NonPlottable;
    }
    return result;
}
// The rows of one series come from two statements, merged by (t, sequence,
// ordinal) in C++, each ordered and limited by itself:
//  - the samples: the batches of its session in time order, each joined to the
//    series' samples in it by the key (run, session, field, sequence). The batches
//    come from batch_end, so a time range is a range scan of it and a seek in the
//    samples for each batch; the order needs no sort but the ordinals within one
//    batch;
//  - the gap events: a batch with a recorded gap and no row of this series, from
//    the same range of batch_end, each looked up in events_gap by its sequence.
// A UNION ALL of the two under one ORDER BY was one sort of everything in range
// for every page as soon as the session had one gap event.
// The columns are those of point().
QString samplesSql()
{
    return QStringLiteral(
        "SELECT b.end_ns AS t,b.sequence AS seq,s.ordinal AS ord,s.status AS item,s.raw AS raw,b.status AS status,"
        "b.dispatch AS dispatch,b.endpoint_status AS endpoint,b.codec AS codec,b.value_status AS value_status,"
        "b.operation AS operation,b.disposition AS disposition,b.utc AS utc,b.start_ns AS started,0 AS event,s.value_status AS item_value_status,typeof(s.raw) AS raw_type "
        "FROM batches b INDEXED BY batch_end CROSS JOIN samples s ON s.run=b.run AND s.session=b.session AND s.field=? AND s.sequence=b.sequence "
        "WHERE b.run=? AND b.session=?");
}
// Few gap events (at most fewGaps in the session): from the events, each looked up
// in the batches by the key, and filtered by the range; many: from the range of
// batch_end, each batch looked up in events_gap, so that a poll of the newest
// readings does not read every event.
constexpr int fewGaps = 64;
QString gapsSql(bool few)
{
    const auto columns = QStringLiteral(
        "SELECT b.end_ns AS t,b.sequence AS seq,-1 AS ord,0 AS item,NULL AS raw,b.status AS status,"
        "b.dispatch AS dispatch,b.endpoint_status AS endpoint,b.codec AS codec,b.value_status AS value_status,"
        "b.operation AS operation,b.disposition AS disposition,b.utc AS utc,b.start_ns AS started,1 AS event,0 AS item_value_status,'null' AS raw_type ");
    const auto absent = QStringLiteral(
        "AND NOT EXISTS(SELECT 1 FROM samples s WHERE s.run=b.run AND s.session=b.session AND s.field=? AND s.sequence=b.sequence)");
    return few ? columns + QStringLiteral("FROM events e CROSS JOIN batches b ON b.run=e.run AND b.sequence=e.sequence "
                                          "WHERE e.run=? AND e.kind='gap' AND b.session=? ") + absent
               : columns + QStringLiteral("FROM batches b INDEXED BY batch_end CROSS JOIN events e ON e.run=b.run AND e.sequence=b.sequence AND e.kind='gap' "
                                          "WHERE b.run=? AND b.session=? ") + absent;
}
// How the run's gap events are asked for (the statements read the run's): 0 none (their
// statement is not run), 1 few, 2 many.
int gapMode(QSqlDatabase& db, qint64 run)
{
    const auto count = scalar(db, QStringLiteral("SELECT count(*) FROM (SELECT 1 FROM events WHERE run=? AND kind='gap' LIMIT ?)"),
                              {run, fewGaps + 1}).toInt();
    return count == 0 ? 0 : count <= fewGaps ? 1 : 2;
}
QVariantList sampleValues(const HistoryRequest& request, qint64 run) { return {request.field, run, request.session}; }
QVariantList gapValues(const HistoryRequest& request, qint64 run) { return {run, request.session, request.field}; }

// The rows of a page: the cursor of one statement as it is, or, with gap events,
// the rows of two statements merged and held.
class Rows final {
public:
    explicit Rows(QSqlQuery query) : query_(std::move(query)) {}
    explicit Rows(std::vector<QVariantList> rows) : rows_(std::move(rows)) {}
    bool next() { return query_ ? query_->next() : ++at_ < qsizetype(rows_.size()); }
    QVariant value(int column) const { return query_ ? query_->value(column) : rows_[size_t(at_)][column]; }
private:
    // Not default-constructed: that warns when the host has a default connection on another thread.
    std::optional<QSqlQuery> query_;
    std::vector<QVariantList> rows_;
    qsizetype at_ = -1;
};
std::vector<QVariantList> drained(QSqlQuery& query)
{
    std::vector<QVariantList> rows;
    while (query.next()) {
        QVariantList row;
        row.reserve(17);
        for (int column = 0; column != 17; ++column) row.push_back(query.value(column));
        rows.push_back(std::move(row));
    }
    return rows;
}
auto rowKey(const QVariantList& row) { return std::tuple(row[0].toLongLong(), row[1].toLongLong(), row[2].toInt()); }
// What follows the two statements' inner select in a page: the range, the resume key, the
// order and the limit. Bound as page() binds it; historyStatements() asks the same text.
const QString& pageTail()
{
    // Never deleted: a static object that is would be made under a lock that exit() holds (RecordingThreads.hpp).
    static const auto* const tail = new QString(QStringLiteral(
        ") WHERE t>=? AND t<=? AND (t>? OR (t=? AND (seq>? OR (seq=? AND ord>?)))) ORDER BY t,seq,ord LIMIT ?"));
    return *tail;
}
// A page of the range after a key. The samples' statement is held to [first, last] of the
// series and is not run when that is empty (a value silent for most of the run costs nothing
// to ask about); the gap events keep the whole range. Without gap events, the samples' own
// cursor. With them, the samples first and then the gap events no later than the page's last
// sample when the page is full (the next page takes the rest), so every page reads its own
// part of the range of both statements and the pages together read it once.
Rows page(QSqlDatabase& db, const HistoryRequest& request, const HistorySeries& known, qint64 run, int gaps,
          qint64 from, qint64 through, const HistoryKey& after, int limit)
{
    const auto bounds = [&](qint64 lowest, qint64 highest) {
        return QVariantList{lowest, highest,
            after.valid ? after.monotonicNs : qint64(-1), after.valid ? after.monotonicNs : qint64(-1),
            after.valid ? after.sequence : qint64(-1), after.valid ? after.sequence : qint64(-1), after.valid ? after.ordinal : -2, limit};
    };
    std::vector<QVariantList> held;
    const qint64 lowest = std::max(from, known.firstSampleNs), highest = std::min(through, known.lastSampleNs);
    const bool asks = known.hasSamples && lowest <= highest;
    if (!gaps) {
        if (!asks) return Rows(std::move(held));
        auto values = sampleValues(request, run);
        values.append(bounds(lowest, highest));
        return Rows(sql(db, QStringLiteral("SELECT * FROM (") + samplesSql() + pageTail(), values));
    }
    if (asks) {
        auto values = sampleValues(request, run);
        values.append(bounds(lowest, highest));
        auto samples = sql(db, QStringLiteral("SELECT * FROM (") + samplesSql() + pageTail(), values);
        held = drained(samples);
    }
    const qint64 to = qsizetype(held.size()) == limit ? std::min(through, held.back()[0].toLongLong()) : through;
    auto gapBinds = gapValues(request, run);
    gapBinds.append(bounds(from, to));
    auto events = sql(db, QStringLiteral("SELECT * FROM (") + gapsSql(gaps == 1) + pageTail(), gapBinds);
    auto more = drained(events);
    std::vector<QVariantList> merged;
    merged.reserve(held.size() + more.size());
    std::merge(std::make_move_iterator(held.begin()), std::make_move_iterator(held.end()),
               std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()), std::back_inserter(merged),
               [](const QVariantList& a, const QVariantList& b) { return rowKey(a) < rowKey(b); });
    return Rows(std::move(merged));
}
// The one row nearest after (or before) a bound, of the two statements the better:
// positioned on its row and not read, for the caller's budget to decide first.
std::optional<QSqlQuery> edge(QSqlDatabase& db, const HistoryRequest& request, const HistorySeries& known, qint64 run, int gaps,
                              const QString& condition, bool descending, qint64 bound)
{
    // No reading lies beyond the series' first and last: its samples' statement is not run then.
    const bool inclusive = condition.contains(QLatin1Char('='));
    const bool none = !known.hasSamples || (descending ? (inclusive ? bound < known.firstSampleNs : bound <= known.firstSampleNs)
                                                       : (inclusive ? bound > known.lastSampleNs : bound >= known.lastSampleNs));
    const QString order = descending ? QStringLiteral(" ORDER BY t DESC,seq DESC,ord DESC LIMIT 1")
                                     : QStringLiteral(" ORDER BY t ASC,seq ASC,ord ASC LIMIT 1");
    std::optional<QSqlQuery> best;
    for (const bool gap : {false, true}) {
        if (gap && !gaps) break;
        if (!gap && none) continue;
        auto values = gap ? gapValues(request, run) : sampleValues(request, run);
        values.push_back(bound);
        auto row = sql(db, QStringLiteral("SELECT * FROM (") + (gap ? gapsSql(gaps == 1) : samplesSql()) + QStringLiteral(") WHERE ") + condition + order, values);
        if (!row.next()) continue;
        const auto at = std::tuple(row.value(0).toLongLong(), row.value(1).toLongLong(), row.value(2).toInt());
        if (best) {
            const auto held = std::tuple(best->value(0).toLongLong(), best->value(1).toLongLong(), best->value(2).toInt());
            if (descending ? at < held : at > held) continue;
        }
        best = std::move(row);
    }
    return best;
}
bool sameRoot(const QString& left, const QString& right)
{
    return QDir::cleanPath(left).compare(QDir::cleanPath(right), pathCase) == 0;
}
// Whether the file a connection was opened on is still the one at its path.
// Windows refuses to remove or replace a file SQLite holds open, so there it
// is enough that it is still there; elsewhere the same device and inode.
struct FileIdentity {
    bool present = false;
#ifdef Q_OS_UNIX
    quint64 device = 0, inode = 0;
#endif
    bool operator==(const FileIdentity&) const = default;
};
FileIdentity identify(const QString& path)
{
    FileIdentity identity;
#ifdef Q_OS_UNIX
    struct stat status;
    if (::stat(QFile::encodeName(path).constData(), &status) == 0 && S_ISREG(status.st_mode)) {
        identity.present = true;
        identity.device = quint64(status.st_dev);
        identity.inode = quint64(status.st_ino);
    }
#else
    identity.present = QFileInfo(path).isFile();
#endif
    return identity;
}
// One query on an open connection, inside its read transaction: the catalogue,
// a cursor's one point, or a range of points.
void readHistory(QSqlDatabase& db, HistoryRequest request, const std::atomic_bool& cancelled, HistoryResult& result)
{
    if (request.mode == HistoryRequest::Mode::Catalog && !request.paths.isEmpty()) {
        const bool limits = keepsLimits(db);
        QVariantList values;
        for (const auto& path : std::as_const(request.paths)) values.push_back(path);
        values.push_back(request.maximumSeries + 1);
        auto rows = sql(db, seriesSql(limits) + QStringLiteral("WHERE f.path IN(?%1) ORDER BY r.utc DESC,f.run,f.session DESC,f.path,f.id LIMIT ?")
                                                    .arg(QStringLiteral(",?").repeated(request.paths.size() - 1)), values);
        seriesInto(rows, limits, request, cancelled, result);
    } else if (request.mode == HistoryRequest::Mode::Catalog || request.mode == HistoryRequest::Mode::Values) {
        // A session at a time, the newest first: a file's other sessions cost nothing.
        const bool limits = keepsLimits(db);
        QVector<std::pair<qint64, qint64>> sessions;
        if (request.mode == HistoryRequest::Mode::Values && !request.session) {
            auto run = sql(db, QStringLiteral("SELECT id FROM runs WHERE uuid=?"), {request.runId});
            if (!run.next()) fail(QStringLiteral("The requested run/session does not exist."));
            const auto key = run.value(0);
            // SQLite gives the id of the row that has the greatest session.
            auto rows = sql(db, seriesSql(limits) + QStringLiteral("WHERE f.run=? AND (f.session,f.id) IN "
                "(SELECT max(o.session),o.id FROM fields o WHERE o.run=? GROUP BY o.path) ORDER BY f.path,f.id LIMIT ?"),
                {key, key, request.maximumSeries + 1});
            seriesInto(rows, limits, request, cancelled, result);
        } else if (request.mode == HistoryRequest::Mode::Values) {
            auto run = sql(db, QStringLiteral("SELECT s.run FROM sessions s JOIN runs r ON r.id=s.run WHERE r.uuid=? AND s.key=?"),
                           {request.runId, request.session});
            if (!run.next()) fail(QStringLiteral("The requested run/session does not exist."));
            sessions.push_back({run.value(0).toLongLong(), request.session});
        } else {
            const auto keys = runsOf(db, request, cancelled, result);
            for (qsizetype i = 0; i != keys.size(); ++i) sessions.push_back({keys[i], result.runs[i].session});
        }
        QSqlQuery rows(db);
        rows.setForwardOnly(true);
        if (!rows.prepare(seriesSql(limits) + QStringLiteral("WHERE f.run=? AND f.session=? ORDER BY f.path,f.id LIMIT ?"))) fail(rows.lastError());
        for (const auto& [run, session] : std::as_const(sessions)) {
            if (result.truncated || cancelled.load(std::memory_order_relaxed)) break;
            rows.bindValue(0, run);
            rows.bindValue(1, session);
            rows.bindValue(2, request.maximumSeries - result.seriesList.size() + 1);
            if (!rows.exec()) fail(rows.lastError());
            seriesInto(rows, limits, request, cancelled, result);
            rows.finish();
            if (!result.truncated && !result.runs.isEmpty()) ++result.sessionsListed;
        }
        result.truncated = result.truncated || result.sessionsTruncated;
    } else {
    // The run's integer: every table below is keyed by it, the UUID is kept once.
    auto runRow = sql(db, QStringLiteral("SELECT id FROM runs WHERE uuid=?"), {request.runId});
    if (!runRow.next()) fail(QStringLiteral("The requested run/session/field does not exist."));
    const qint64 run = runRow.value(0).toLongLong();
    result.series = series(db, request, run);
    enumLabels(db, result.series, run);
    const int gaps = gapMode(db, run);
    const auto& known = result.series;
    if (request.mode == HistoryRequest::Mode::LatestPlot) {
        // The last reading recorded, read with the series: 0 when there is none.
        request.throughNs = known.hasSamples ? known.lastSampleNs : 0;
        request.fromNs = qMax(qint64(0), request.throughNs - request.latestWindowNs);
    }
    result.fromNs = request.fromNs; result.throughNs = request.throughNs;
    if (request.mode == HistoryRequest::Mode::AtOrBefore) {
        // Categorical readouts must not show a future state. Include
        // recorded gap events, and resolve equal arrival times by the
        // last retained sequence/ordinal, without crossing admissions.
        if (auto row = edge(db, request, known, run, gaps, QStringLiteral("t<=?"), true, request.cursorNs)) {
            result.points.push_back(point(*row, result.series)); ++result.scannedRows;
        }
    } else if (request.mode == HistoryRequest::Mode::Nearest) {
        std::optional<HistoryPoint> nearest;
        for (const bool before : {true, false}) {
            if (cancelled.load(std::memory_order_relaxed)) break;
            // A value with no reading before (after) the cursor is not asked.
            if (!known.hasSamples || (before ? request.cursorNs < known.firstSampleNs : request.cursorNs > known.lastSampleNs)) continue;
            auto values = sampleValues(request, run); values.push_back(request.cursorNs);
            auto row = sql(db, QStringLiteral("SELECT * FROM (") + samplesSql() +
                (before ? QStringLiteral(") WHERE t<=? ORDER BY t DESC,seq ASC,ord ASC LIMIT 1")
                        : QStringLiteral(") WHERE t>=? ORDER BY t ASC,seq ASC,ord ASC LIMIT 1")), values);
            if (row.next()) {
                auto candidate = point(row, result.series); ++result.scannedRows;
                const auto distance = qAbs(candidate.key.monotonicNs - request.cursorNs);
                if (!nearest || distance < qAbs(nearest->key.monotonicNs - request.cursorNs) ||
                    (distance == qAbs(nearest->key.monotonicNs - request.cursorNs) && key(candidate.key) < key(nearest->key)))
                    nearest = std::move(candidate);
            }
        }
        if (nearest) result.points.push_back(std::move(*nearest));
    } else {
        const bool events = request.mode != HistoryRequest::Mode::RawRange;
        // An extrema envelope can erase a non-extreme enum state.
        // Categorical history retains every returned observation in
        // order and reports partial when the existing point cap fills.
        // Every asks the same of a number; Changes leaves out a state's
        // reading equal to the one before it, never the range's last.
        const bool state = result.series.enumeration || result.series.scalar == RecordedScalar::Boolean;
        const bool categorical = events && (state || request.detail == HistoryRequest::Detail::Every);
        const bool plot = events && !categorical;
        const bool changes = categorical && state && request.detail == HistoryRequest::Detail::Changes;
        std::optional<HistoryPoint> unchanged; // the last reading left out, until one is kept
        std::optional<double> kept;            // the last kept reading's value, a gap none
        HistoryKey after = request.after, emitted;
        QVector<HistoryPoint> envelope;
        qint64 bucket = -1;
        bool breakNext = true, done = false;
        const auto boundary = [&](bool before) {
            if (cancelled.load(std::memory_order_relaxed)) return;
            // Only the first page needs the leading anchor. Parsing
            // it again would spend an uncharged decoded row on every
            // small-budget continuation.
            if (before && request.after.valid) return;
            auto found = edge(db, request, known, run, gaps, before ? QStringLiteral("t<?") : QStringLiteral("t>?"), before,
                              before ? request.fromNs : request.throughNs);
            if (!found) return;
            auto& row = *found;
            if (result.scannedRows == request.maximumScannedRows || result.points.size() == request.maximumPoints) {
                result.truncated = true;
                return;
            }
            auto current = point(row, result.series);
            // There is only one neighbour on each side of the entire
            // requested range, even when a caller follows result.next.
            if (request.after.valid && key(current.key) <= key(request.after)) return;
            current.boundary = true;
            current.breakBefore = breakNext || current.gap != HistoryPoint::Gap::None;
            breakNext = current.gap != HistoryPoint::Gap::None;
            result.points.push_back(current);
            ++result.scannedRows;
            after = emitted = current.key;
        };
        const auto flush = [&]() {
            if (envelope.isEmpty()) return true;
            std::sort(envelope.begin(), envelope.end(), [](const auto& a, const auto& b) { return key(a.key) < key(b.key); });
            envelope.erase(std::unique(envelope.begin(), envelope.end(), [](const auto& a, const auto& b) { return key(a.key) == key(b.key); }), envelope.end());
            if (envelope.size() > request.maximumPoints - result.points.size()) return false;
            envelope.front().breakBefore = breakNext;
            for (qsizetype i = 1; i < envelope.size(); ++i) envelope[i].breakBefore = false;
            result.points += envelope;
            emitted = envelope.back().key;
            envelope.clear(); breakNext = false;
            return true;
        };
        if (categorical) boundary(true);
        if (changes && !result.points.isEmpty())
            kept = result.points.back().gap == HistoryPoint::Gap::None ? result.points.back().plot : std::nullopt;
        while (!done && !cancelled.load(std::memory_order_relaxed)) {
            const int limit = int(qMin(qint64(pageRows), request.maximumScannedRows - result.scannedRows + 1));
            // A page that resumes after a row starts at that row's time: the rows
            // before it are never read again (the keyed test is no range for the index).
            const qint64 lowest = after.valid ? std::max(request.fromNs, after.monotonicNs) : request.fromNs;
            auto rows = page(db, request, known, run, events ? gaps : 0, lowest, request.throughNs, after, limit);
            int count = 0;
            while (count < limit && rows.next()) {
                ++count;
                if (cancelled.load(std::memory_order_relaxed)) { done = true; break; }
                if (result.scannedRows == request.maximumScannedRows) { result.truncated = true; done = true; break; }
                auto current = point(rows, result.series);
                if (changes && current.gap == HistoryPoint::Gap::None && kept && current.plot == kept) {
                    unchanged = current;
                } else if (!plot) {
                    if (result.points.size() == request.maximumPoints) { result.truncated = true; done = true; break; }
                    current.breakBefore = breakNext || current.gap != HistoryPoint::Gap::None;
                    breakNext = current.gap != HistoryPoint::Gap::None;
                    result.points.push_back(current); emitted = current.key;
                    kept = current.gap == HistoryPoint::Gap::None ? current.plot : std::nullopt;
                    unchanged.reset();
                } else {
                    const qint64 nextBucket = request.throughNs == request.fromNs ? 0 : qMin(qint64(request.buckets - 1),
                        qint64((static_cast<long double>(current.key.monotonicNs - request.fromNs) * request.buckets) /
                            (static_cast<long double>(request.throughNs - request.fromNs) + 1)));
                    if (nextBucket != bucket || current.gap != HistoryPoint::Gap::None) {
                        if (!flush()) { result.truncated = true; done = true; break; }
                        bucket = nextBucket;
                    }
                    if (current.gap != HistoryPoint::Gap::None) {
                        if (result.points.size() == request.maximumPoints) { result.truncated = true; done = true; break; }
                        current.breakBefore = true; result.points.push_back(current); emitted = current.key; breakNext = true;
                    } else if (envelope.isEmpty()) {
                        envelope = {current, current, current, current}; // first, min, max, last
                    } else {
                        if (*current.plot < *envelope[1].plot) envelope[1] = current;
                        if (*current.plot > *envelope[2].plot) envelope[2] = current;
                        envelope[3] = current;
                    }
                }
                ++result.scannedRows; after = current.key; result.next = after;
            }
            // A short page is the last: both statements ran dry.
            if (count < limit) done = true;
        }
        if (!flush()) result.truncated = true;
        // The range's last reading, even unchanged: a lane holds to it.
        if (unchanged && !result.truncated && !cancelled.load(std::memory_order_relaxed)) {
            // No room for it: the next page reads the unchanged ones again.
            if (result.points.size() == request.maximumPoints) { result.truncated = true; after = emitted; }
            else { unchanged->breakBefore = false; result.points.push_back(*unchanged); emitted = unchanged->key; }
        }
        // Never skip an unreturned in-range state just to obtain the
        // right anchor. On a capped query, continuation resumes with
        // that state before considering the actual successor.
        if (categorical && !result.truncated) boundary(false);
        // Changes resumes after the last row read, kept or not: a long run of
        // one state that fills the scan budget would otherwise be read again
        // from its first reading on every page.
        result.next = result.truncated ? (changes ? after : emitted) : HistoryKey{};
    }
    }
}
// The same rows as points, as three arrays (HistoryColumns).
void toColumns(HistoryResult& result)
{
    auto& columns = result.columns;
    const auto count = result.points.size();
    columns.monotonicNs.reserve(count);
    columns.values.reserve(count);
    columns.flags.reserve(count);
    for (const auto& point : std::as_const(result.points)) {
        columns.monotonicNs.push_back(point.key.monotonicNs);
        columns.values.push_back(point.plot ? *point.plot : std::numeric_limits<double>::quiet_NaN());
        columns.flags.push_back(quint8((point.breakBefore ? HistoryColumns::BreakBefore : 0) |
            (point.boundary ? HistoryColumns::Boundary : 0) | (quint8(point.gap) << 2)));
    }
    result.points = {};
}
// A query that failed or was cancelled brings nothing of its answer.
void withhold(HistoryResult& result)
{
    result.points.clear(); result.columns.clear(); result.seriesList.clear(); result.runs.clear();
    result.sessionsListed = 0;
    result.rows = result.bytes = 0;
}
bool admissible(const HistoryRequest& request)
{
    const bool catalog = request.mode == HistoryRequest::Mode::Catalog;
    if (request.paths.size() > 64 || request.maximumSessions < 1 || request.maximumSessions > recordingSessions ||
        std::any_of(request.paths.begin(), request.paths.end(), [](const QString& path) { return path.isEmpty() || path.size() > 2048; }))
        return false;
    return !((!catalog && QUuid::fromString(request.runId).isNull()) || request.folder.size() > 32768 || request.file.size() > 512 ||
        (!catalog && request.session < (request.mode == HistoryRequest::Mode::Values ? 0 : 1)) || request.fromNs < 0 || request.throughNs < request.fromNs || request.cursorNs < 0 ||
        request.latestWindowNs <= 0 || request.maximumPoints < 4 || request.maximumPoints > 4096 ||
        request.buckets < 1 || request.buckets > 1024 || request.maximumSeries < 1 || request.maximumSeries > recordingValues || request.maximumScannedRows < 1 || request.maximumScannedRows > 1000000 ||
        (request.after.valid && (request.after.monotonicNs < 0 || request.after.sequence <= 0 || request.after.ordinal < -1 || request.after.ordinal > 31)) ||
        (request.mode != HistoryRequest::Mode::RawRange && request.mode != HistoryRequest::Mode::Nearest && request.mode != HistoryRequest::Mode::AtOrBefore &&
            request.mode != HistoryRequest::Mode::PlotRange && request.mode != HistoryRequest::Mode::LatestPlot &&
            request.mode != HistoryRequest::Mode::Catalog && request.mode != HistoryRequest::Mode::Values) ||
        (request.shape != HistoryRequest::Shape::Points && request.shape != HistoryRequest::Shape::Columns) ||
        (request.detail != HistoryRequest::Detail::Envelope && request.detail != HistoryRequest::Detail::Every &&
            request.detail != HistoryRequest::Detail::Changes));
}
} // namespace

namespace detail {
QStringList historyStatements(int gapMode)
{
    // The ones a page runs, as the reader binds them (see page()): the samples, and
    // with gap events (1 few, 2 many) the gap statement.
    const auto& tail = pageTail();
    QStringList statements{QStringLiteral("SELECT * FROM (") + samplesSql() + tail};
    if (gapMode) statements << QStringLiteral("SELECT * FROM (") + gapsSql(gapMode == 1) + tail;
    return statements;
}
} // namespace detail

struct HistoryReader::Job {
    quint64 token = 0;
    const QObject* consumer = nullptr; // identity only; never dereferenced off the owner thread
    quint32 lane = 0;
    HistoryRequest request;
    std::atomic_bool cancelled{false};
    // A table instead of an answer (write()): a slice of it at a time, the queries that came
    // meanwhile in between. The worker's alone while the job is not in the queue.
    std::unique_ptr<detail::TableWork> table;
    bool over = false; // under the mutex: the worker is done with it (waitFor)
    std::atomic_bool written{false}; // the table is there: cancelled after that it still is
    bool plain = false; // the worker's: read alone once (HistoryRequest::once), and somebody wrote meanwhile
};
struct HistoryReader::Shared {
    struct Release {
        QString root;
        quint64 ticket = 0;
    };
    QMutex mutex;
    QWaitCondition wake, over;
    std::deque<std::shared_ptr<Job>> queue;
    std::shared_ptr<Job> running;
    std::deque<Release> releases;
    QStringList blocked; // roots being released, until their done has run
    bool stop = false;
    int idleCloseMs = HistoryReader::defaultIdleCloseMs;
    Statistics statistics;
    // Nobody is there any more to hear of it.
    void abandon()
    {
        QMutexLocker lock(&mutex);
        stop = true;
        for (const auto& job : queue) job->cancelled.store(true, std::memory_order_relaxed);
        if (running) running->cancelled.store(true, std::memory_order_relaxed);
        wake.wakeOne();
    }
};

HistoryReader::HistoryReader(QObject* parent) : QObject(parent), shared_(std::make_shared<Shared>()) {}
HistoryReader::~HistoryReader()
{
    shared_->abandon();
    detail::end(thread_);
    // Results posted to consumers that are still there, and not yet run, are dropped
    // with this reader. That is legal teardown (an owning consumer's reader goes in
    // its destructor, while the consumer is still a live pointer), so never fatal: it
    // is said, in every build, as a pointer for a leak CI reported twice and whose
    // allocation stack was not kept - this is the window in which a consumer's own
    // data has been seen to outlive the program.
    qsizetype undelivered = 0;
    for (const auto& pending : std::as_const(pending_))
        undelivered += pending.delivered && pending.consumer;
    if (undelivered)
        qInfo("HistoryReader destroyed with %lld completed queries of live consumers not yet delivered", qlonglong(undelivered));
}
HistoryReader::Statistics HistoryReader::statistics() const
{
    QMutexLocker lock(&shared_->mutex);
    return shared_->statistics;
}
void HistoryReader::setIdleCloseMs(int milliseconds)
{
    QMutexLocker lock(&shared_->mutex);
    shared_->idleCloseMs = qMax(0, milliseconds);
    shared_->wake.wakeOne();
}
void HistoryReader::purge()
{
    for (auto at = pending_.begin(); at != pending_.end();)
        at = at->consumer ? std::next(at) : pending_.erase(at);
}
// A query that never ran: its consumer still hears of it, after this call.
void HistoryReader::dropped(const std::shared_ptr<Job>& job, bool superseded)
{
    const auto pending = pending_.take(job->token);
    if (!pending.consumer || !pending.done) return;
    HistoryResult result;
    result.token = job->token; result.generation = job->request.generation; result.lane = job->lane;
    result.cancelled = true; result.superseded = superseded;
    QMetaObject::invokeMethod(pending.consumer.data(), [done = pending.done, result = std::move(result)]() mutable {
        done(std::move(result));
    }, Qt::QueuedConnection);
}
quint64 HistoryReader::submit(QObject* consumer, HistoryRequest request, Delivery done, quint32 lane)
{
    Q_ASSERT(QThread::currentThread() == thread());
    Q_ASSERT(!consumer || consumer->thread() == thread());
    if (!consumer || !done || !admissible(request) || nextToken_ == std::numeric_limits<quint64>::max()) {
        problem_ = QStringLiteral("Invalid or excessive history request.");
        return 0;
    }
    problem_.clear();
    purge();
    request.runId = QUuid::fromString(request.runId).toString(QUuid::WithoutBraces);
    // A caller's fromRawData text must not cross the thread borrowed.
    request.folder = QString(request.folder.constData(), request.folder.size());
    request.file = QString(request.file.constData(), request.file.size());
    for (auto& path : request.paths) path = QString(path.constData(), path.size());
    auto job = std::make_shared<Job>();
    job->request = std::move(request);
    return enqueue(consumer, std::move(job), std::move(done), {}, lane);
}
quint64 HistoryReader::write(QObject* consumer, HistoryTable table, Progress progress, Delivery done, quint32 lane)
{
    return begin(consumer, std::move(table), false, std::move(progress), std::move(done), lane);
}
quint64 HistoryReader::begin(QObject* consumer, HistoryTable table, bool counts, Progress progress, Delivery done, quint32 lane)
{
    Q_ASSERT(QThread::currentThread() == thread());
    Q_ASSERT(!consumer || consumer->thread() == thread());
    if (!consumer || !done || table.target.isEmpty() || nextToken_ == std::numeric_limits<quint64>::max() ||
        table.fromUtcNs < 0 || (table.throughUtcNs && table.throughUtcNs < table.fromUtcNs)) {
        problem_ = QStringLiteral("Invalid or excessive history request.");
        return 0;
    }
    problem_.clear();
    purge();
    auto job = std::make_shared<Job>();
    job->request.folder = table.folder;
    job->request.file = table.file;
    job->request.generation = table.generation;
    job->table = std::make_unique<detail::TableWork>(std::move(table), counts);
    return enqueue(consumer, std::move(job), std::move(done), std::move(progress), lane);
}
quint64 HistoryReader::count(QObject* consumer, HistoryTable table, Delivery done, quint32 lane)
{
    // The same work without a file: it ends when the rows are counted.
    table.target = QStringLiteral("-");
    return begin(consumer, std::move(table), true, {}, std::move(done), lane);
}
bool HistoryReader::waitFor(quint64 token, int milliseconds)
{
    Q_ASSERT(QThread::currentThread() == thread());
    const auto at = pending_.constFind(token);
    if (at == pending_.cend()) return true;
    const auto job = at->job;
    const QDeadlineTimer until(milliseconds);
    QMutexLocker lock(&shared_->mutex);
    while (!job->over)
        if (!shared_->over.wait(&shared_->mutex, until)) break;
    return job->over;
}
quint64 HistoryReader::enqueue(QObject* consumer, std::shared_ptr<Job> job, Delivery done, Progress progress, quint32 lane)
{
    job->token = ++nextToken_;
    job->consumer = consumer;
    job->lane = lane;
    pending_.insert(job->token, Pending{consumer, consumer, lane, job, std::move(done), std::move(progress)});
    std::shared_ptr<Job> replaced;
    {
        QMutexLocker lock(&shared_->mutex);
        const auto same = std::find_if(shared_->queue.begin(), shared_->queue.end(), [&](const auto& queued) {
            return queued->consumer == consumer && queued->lane == lane;
        });
        if (same != shared_->queue.end()) {
            // In its place: the newer request keeps the older one's turn.
            replaced = std::exchange(*same, job);
            replaced->cancelled.store(true, std::memory_order_relaxed);
            ++shared_->statistics.superseded;
        } else {
            shared_->queue.push_back(job);
        }
        shared_->wake.wakeOne();
    }
    if (!thread_) {
        thread_ = QThread::create([shared = shared_, this] { run(shared, this); });
        thread_->setObjectName(QStringLiteral("history-reader"));
        detail::begin(thread_, [shared = shared_] { shared->abandon(); });
    }
    if (replaced) dropped(replaced, true);
    return job->token;
}
void HistoryReader::cancel(QObject* consumer, qint64 lane)
{
    Q_ASSERT(QThread::currentThread() == thread());
    const auto matches = [&](const QObject* key, quint32 jobLane) { return key == consumer && (lane < 0 || jobLane == quint64(lane)); };
    std::vector<std::shared_ptr<Job>> removed;
    {
        QMutexLocker lock(&shared_->mutex);
        for (auto at = shared_->queue.begin(); at != shared_->queue.end();) {
            if (matches((*at)->consumer, (*at)->lane)) { removed.push_back(*at); at = shared_->queue.erase(at); }
            else ++at;
        }
    }
    // Running, or finished with its result not delivered yet: either way the
    // consumer receives it cancelled.
    for (const auto& pending : std::as_const(pending_))
        if (matches(pending.key, pending.lane)) pending.job->cancelled.store(true, std::memory_order_relaxed);
    for (const auto& job : removed) dropped(job, false);
}
void HistoryReader::release(const QString& folder, std::function<void()> done)
{
    Q_ASSERT(QThread::currentThread() == thread());
    const auto ticket = ++nextRelease_;
    const auto root = QString(folder.constData(), folder.size());
    releases_.insert(ticket, {root, std::move(done)});
    std::vector<std::shared_ptr<Job>> removed;
    {
        QMutexLocker lock(&shared_->mutex);
        shared_->blocked.push_back(root);
        for (auto at = shared_->queue.begin(); at != shared_->queue.end();) {
            if (sameRoot((*at)->request.folder, root)) { removed.push_back(*at); at = shared_->queue.erase(at); }
            else ++at;
        }
        if (shared_->running && sameRoot(shared_->running->request.folder, root))
            shared_->running->cancelled.store(true, std::memory_order_relaxed);
        shared_->releases.push_back({root, ticket});
        shared_->wake.wakeOne();
    }
    for (const auto& pending : std::as_const(pending_))
        if (sameRoot(pending.job->request.folder, root)) pending.job->cancelled.store(true, std::memory_order_relaxed);
    for (const auto& job : removed) dropped(job, false);
    // Nothing was ever opened without a worker: done follows at once, but
    // never inside this call.
    if (!thread_) QMetaObject::invokeMethod(this, [this, ticket] { released(ticket); }, Qt::QueuedConnection);
}
void HistoryReader::released(quint64 ticket)
{
    auto release = releases_.take(ticket);
    QPointer<HistoryReader> alive(this);
    if (release.done) release.done();
    if (!alive) return;
    QMutexLocker lock(&shared_->mutex);
    shared_->blocked.removeOne(release.root);
}
void HistoryReader::told(quint64 token, double done, qint64 rows)
{
    const auto at = pending_.constFind(token);
    if (at == pending_.cend() || !at->consumer || !at->progress || at->job->cancelled.load(std::memory_order_relaxed)) return;
    QMetaObject::invokeMethod(at->consumer.data(), [self = QPointer<HistoryReader>(this), token, done, rows] {
        if (!self) return;
        // Not after its end, nor after it was cancelled.
        const auto pending = self->pending_.constFind(token);
        if (pending == self->pending_.cend() || pending->job->cancelled.load(std::memory_order_relaxed)) return;
        const auto progress = pending->progress;
        progress(done, rows);
    }, Qt::QueuedConnection);
}
void HistoryReader::deliver(quint64 token, HistoryResult result)
{
    // Entries of consumers that are gone go now, not at the next submit.
    purge();
    const auto at = pending_.find(token);
    if (at == pending_.end()) return;
    if (!at->consumer) { pending_.erase(at); return; }
    at->delivered = true;
    // Through the consumer's own queue, so its deletion drops the delivery and
    // a cancel up to the moment it runs still applies.
    QMetaObject::invokeMethod(at->consumer.data(), [self = QPointer<HistoryReader>(this), token, result = std::move(result)]() mutable {
        if (!self) return; // the reader went first: nothing of it is left to deliver
        auto pending = self->pending_.take(token);
        if (!pending.done) return;
        if (pending.job->cancelled.load(std::memory_order_relaxed) && !pending.job->written.load(std::memory_order_relaxed)) {
            result.cancelled = true;
            withhold(result);
        }
        pending.done(std::move(result));
    }, Qt::QueuedConnection);
}

namespace {
struct Connection {
    QString name, root, path;
    QSqlDatabase db;
    FileIdentity file;
    int version = 0;
    qint64 cookie = -1, userVersion = -1, applicationId = -1;
    QElapsedTimer used;
};
QString connectionKey(const QString& path)
{
#ifdef Q_OS_WIN
    return QDir::cleanPath(path).toLower();
#else
    return QDir::cleanPath(path);
#endif
}
} // namespace

// The worker: the only thread that opens, uses or closes these connections.
void HistoryReader::run(const std::shared_ptr<Shared>& shared, HistoryReader* owner)
{
    std::map<QString, Connection> connections;
    const auto count = [&](const auto& change) { QMutexLocker lock(&shared->mutex); change(shared->statistics); };
    const auto close = [&](std::map<QString, Connection>::iterator at) {
        auto name = at->second.name;
        at->second.db.close();
        connections.erase(at); // the last QSqlDatabase handle goes with it
        QSqlDatabase::removeDatabase(name);
        count([&](Statistics& s) { ++s.closed; s.open = int(connections.size()); });
    };
    count([](Statistics& s) { ++s.threads; });
    for (;;) {
        std::shared_ptr<Job> job;
        std::deque<Shared::Release> releases;
        bool stopping = false, blocked = false;
        int idleMs = 0;
        {
            QMutexLocker lock(&shared->mutex);
            for (;;) {
                idleMs = shared->idleCloseMs;
                if (shared->stop) { stopping = true; break; }
                if (!shared->releases.empty()) { releases.swap(shared->releases); break; }
                if (!shared->queue.empty()) {
                    job = std::move(shared->queue.front());
                    shared->queue.pop_front();
                    shared->running = job;
                    blocked = std::any_of(shared->blocked.cbegin(), shared->blocked.cend(),
                        [&](const QString& root) { return sameRoot(root, job->request.folder); });
                    break;
                }
                // Asleep until a request, or until the next connection has
                // been unused for idleMs and closes.
                qint64 wait = -1;
                for (const auto& [key, connection] : connections)
                    wait = wait < 0 ? qMax<qint64>(0, idleMs - connection.used.elapsed())
                                    : qMin(wait, qMax<qint64>(0, idleMs - connection.used.elapsed()));
                if (wait < 0) shared->wake.wait(&shared->mutex);
                else if (wait == 0 || !shared->wake.wait(&shared->mutex, QDeadlineTimer(wait))) break;
            }
        }
        if (stopping) {
            while (!connections.empty()) close(connections.begin());
            return;
        }
        for (const auto& release : releases) {
            for (auto at = connections.begin(); at != connections.end();)
                if (sameRoot(at->second.root, release.root)) { const auto next = std::next(at); close(at); at = next; }
                else ++at;
            QMetaObject::invokeMethod(owner, [owner, ticket = release.ticket] { owner->released(ticket); }, Qt::QueuedConnection);
        }
        for (auto at = connections.begin(); at != connections.end();)
            if (at->second.used.elapsed() >= idleMs) { const auto next = std::next(at); close(at); at = next; }
            else ++at;
        if (!job) continue;

        auto request = job->request;
        HistoryResult result;
        result.token = job->token; result.generation = request.generation; result.lane = job->lane;
        bool more = false; // of a table
        bool made = false, alone = false; // the connection is this request's; of the file as it lies there
        const auto written = [](const QString& path) { return QFileInfo::exists(path + QStringLiteral("-wal")); };
        auto connection = connections.end();
        try {
            if (blocked) fail(QStringLiteral("These recordings are being cleared."));
            const auto key = connectionKey(QDir(request.folder).filePath(request.file));
            connection = connections.find(key);
            // A connection is reused for a request naming its file the way the
            // full check accepted, from the same folder, while the file
            // is still the one it opened. Anything else is checked in full.
            if (connection != connections.end() &&
                (connection->second.root != request.folder || !databaseName(request.file) ||
                    identify(connection->second.path) != connection->second.file)) {
                close(connection);
                connection = connections.end();
            }
            if (connection == connections.end()) {
                const auto path = checkedPath(request);
                // Before SQLite opens it: opening a WAL file leaves -wal and -shm beside it.
                switch (detail::recordingFileVerdict(path)) {
                case detail::FileVerdict::Older: throw ReadFailure(recordingOldPathsWords(), oldPathsCode);
                case detail::FileVerdict::Newer: throw ReadFailure(recordingNewerWords());
                case detail::FileVerdict::Fine: break;
                }
                Connection opened;
                opened.name = QStringLiteral("telemetry-history-%1").arg(QUuid::createUuid().toString());
                opened.root = request.folder;
                opened.path = path;
                opened.file = identify(path);
                opened.db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), opened.name);
                connection = connections.emplace(key, std::move(opened)).first;
                count([&](Statistics& s) { ++s.connections; s.open = int(connections.size()); });
                auto& db = connection->second.db;
                made = true;
                alone = request.once && !job->plain && !written(path);
                (alone ? detail::nameRecordingFile : nameRecordingDatabase)(db, path, QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000"));
                if (!db.open()) fail(db.lastError());
                sql(db, QStringLiteral("PRAGMA query_only=ON"));
            }
            auto& open = connection->second;
            open.used.start();
            if (!open.db.transaction()) fail(open.db.lastError());
            // The schema is checked again only when the file's schema, version
            // or owner changed since: a new run may have upgraded it.
            const auto cookie = scalar(open.db, QStringLiteral("PRAGMA schema_version")).toLongLong();
            const auto userVersion = scalar(open.db, QStringLiteral("PRAGMA user_version")).toLongLong();
            const auto applicationId = scalar(open.db, QStringLiteral("PRAGMA application_id")).toLongLong();
            if (cookie != open.cookie || userVersion != open.userVersion || applicationId != open.applicationId) {
                open.cookie = -1;
                open.version = schema(open.db);
                open.cookie = cookie; open.userVersion = userVersion; open.applicationId = applicationId;
                count([](Statistics& s) { ++s.schemaChecks; });
            }
            if (job->table) {
                const auto part = job->table->slice(open.db, job->cancelled, result);
                more = part == detail::TableWork::Part::More;
                job->written.store(part == detail::TableWork::Part::Written, std::memory_order_relaxed);
            }
            else readHistory(open.db, std::move(request), job->cancelled, result);
            if (const auto begun = std::find_if(result.runs.cbegin(), result.runs.cend(), [](const HistoryRun& run) { return run.state == u"open"; }); begun != result.runs.cend())
                result.writer = writerOf(open.path, [&] { return writtenLately(open.db, *begun); });
            if (!open.db.rollback()) fail(open.db.lastError()); // end read snapshot, never commit writes
            open.used.start();
        } catch (const ReadFailure& error) {
            result.error = QString::fromUtf8(error.what()).left(8192); result.sqlErrorCode = error.code.left(128);
            result.oldPaths = error.code == oldPathsCode;
            withhold(result);
        } catch (const std::exception& error) {
            result.error = QString::fromUtf8(error.what()).left(8192);
            withhold(result);
        }
        // Somebody began to write it in that moment: it is read once more, with what is beside it.
        const bool again = alone && connection != connections.end() && written(connection->second.path);
        // A failed query leaves nothing open behind it: the next opens afresh. Nor does a single look.
        if ((!result.error.isEmpty() || (made && job->request.once)) && connection != connections.end()) {
            if (connection->second.db.isOpen()) connection->second.db.rollback();
            close(connection);
        }
        if (again && !job->cancelled.load(std::memory_order_relaxed)) {
            job->plain = true;
            QMutexLocker lock(&shared->mutex);
            shared->running.reset();
            shared->queue.push_front(std::move(job));
            continue;
        }
        result.cancelled = job->cancelled.load(std::memory_order_relaxed) && !job->written.load(std::memory_order_relaxed);
        if (more && !result.cancelled && result.error.isEmpty()) {
            // Behind what was asked meanwhile, and in front of what comes.
            const auto progress = job->table->progress();
            const auto rows = job->table->rows();
            if (job->table->tells())
                QMetaObject::invokeMethod(owner, [owner, token = job->token, progress, rows] { owner->told(token, progress, rows); },
                                          Qt::QueuedConnection);
            QMutexLocker lock(&shared->mutex);
            shared->running.reset();
            // Cancelled in this moment it is in no queue, and is heard of all the same.
            shared->queue.push_back(std::move(job));
            continue;
        }
        // What was written of a table that did not come to its end goes now, on this thread.
        job->table.reset();
        if (result.cancelled) withhold(result);
        else if (result.error.isEmpty() && job->request.shape == HistoryRequest::Shape::Columns &&
                 job->request.mode != HistoryRequest::Mode::Nearest && job->request.mode != HistoryRequest::Mode::AtOrBefore &&
                 job->request.mode != HistoryRequest::Mode::Catalog && job->request.mode != HistoryRequest::Mode::Values)
            toColumns(result);
        {
            QMutexLocker lock(&shared->mutex);
            shared->running.reset();
            ++shared->statistics.queries;
            job->over = true;
            shared->over.wakeAll();
        }
        QMetaObject::invokeMethod(owner, [owner, token = job->token, result = std::move(result)]() mutable {
            owner->deliver(token, std::move(result));
        }, Qt::QueuedConnection);
    }
}

RecordingHistory::RecordingHistory(QObject* parent)
    : QObject(parent), owned_(std::make_unique<HistoryReader>()), reader_(owned_.get()) {}
RecordingHistory::RecordingHistory(HistoryReader* reader, QObject* parent)
    : QObject(parent), owned_(reader ? nullptr : std::make_unique<HistoryReader>()), reader_(reader ? reader : owned_.get()) {}
RecordingHistory::~RecordingHistory()
{
    // A shared reader drops this consumer's work; an own one goes with it.
    if (!owned_) reader_->cancel(this);
}
void RecordingHistory::cancel() { if (busy_) reader_->cancel(this); }
quint64 RecordingHistory::query(HistoryRequest request)
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (busy_) return 0;
    const auto token = reader_->submit(this, std::move(request), [this](HistoryResult result) { complete(std::move(result)); });
    if (!token) { problem_ = reader_->problem(); Q_EMIT changed(); return 0; }
    token_ = token; busy_ = true; problem_.clear();
    Q_EMIT changed();
    return token;
}
void RecordingHistory::complete(HistoryResult result)
{
    if (!busy_ || result.token != token_) return;
    token_ = 0; busy_ = false;
    QPointer<RecordingHistory> alive(this);
    Q_EMIT changed();
    if (alive) Q_EMIT finished(std::move(result));
}
} // namespace telemetry::recording
