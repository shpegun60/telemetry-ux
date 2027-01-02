// A bounded exact reader of recordings. MIT.
#ifndef TELEMETRY_RECORDING_HISTORY_HPP
#define TELEMETRY_RECORDING_HISTORY_HPP
#pragma once
#include "RecordingStore.hpp"
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QMetaType>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QVector>
#include <functional>
#include <memory>
#include <optional>

namespace telemetry::recording {
// The runs and sessions one Catalog lists. Beside them it lists series, recordingValues at most.
inline constexpr int recordingSessions = 4096;
struct HistoryKey {
    qint64 monotonicNs = 0, sequence = 0;
    int ordinal = 0;
    bool valid = false;
};
struct HistoryRequest {
    // Catalog: every run and session (runs), and the series of the newest of them, as many as
    // maximumSeries allows, a session cut short at the end when it does not; or, with paths,
    // the series of these paths alone, in every run. Values: the series of one run and session;
    // of session 0 every path the run ever recorded, once, as its newest session with it has it (may
    // still change).
    enum class Mode { RawRange, Nearest, PlotRange, LatestPlot, Catalog, AtOrBefore, Values };
    // How a range comes back: Points, every observation with its exact bytes
    // and statuses; or Columns, three flat arrays (HistoryColumns). Columns
    // apply to RawRange, PlotRange and LatestPlot; a cursor query (Nearest,
    // AtOrBefore) always answers with its one exact point.
    enum class Shape { Points, Columns };
    // How much of a PlotRange comes back: Envelope, a number's first, lowest,
    // highest and last reading per bucket and every reading of a state;
    // Every, every reading of either, with the gap events (the Trend's exact
    // view of a short range); Changes, a state's readings that differ from the
    // one before them, with the gap events (a long run's lane).
    enum class Detail { Envelope, Every, Changes };
    QString folder, file, runId; // folder and file as RecordingContext has them
    qint64 session = 0;
    qint64 field = 0; // the series: a Field's id, or a value's key above 2^32
    Mode mode = Mode::PlotRange;
    Shape shape = Shape::Points;
    Detail detail = Detail::Envelope;
    qint64 fromNs = 0, throughNs = 0, cursorNs = 0, latestWindowNs = 10000000000LL;
    HistoryKey after;
    quint64 generation = 0; // the host's own, returned unchanged
    int maximumPoints = 4096, buckets = 512, maximumSeries = 1024;
    qint64 maximumScannedRows = 1000000;
    QStringList paths{};                   // Catalog only; at most 64
    int maximumSessions = recordingSessions; // Catalog only; at most this
    // A look at a recording that nobody has open, one of many: the connection made for it is closed
    // with the answer and not kept for the next, and a recording that has been closed, without a
    // -wal beside it, is read as it lies there, so that neither -wal nor -shm stays beside it. May
    // still change.
    bool once = false;
};
struct HistorySeries {
    // path names the series as the Watchlist and the live Plot do:
    // "device/Config.Gain" (RecordedField::path).
    QString runId, sourceId, sourceConfidence, nativeSession, admission, path;
    QByteArray fingerprint;
    qint64 session = 0, runMonotonicOriginNs = 0, firstSampleNs = 0, lastSampleNs = 0;
    // The run's start on this PC's clock (UTC ms at runMonotonicOriginNs: the
    // anchor of every time of day), its state ("open" while written, "closed",
    // or how it ended otherwise), and its session's start likewise.
    qint64 runUtcMs = 0, sessionUtcMs = 0, sessionMonotonicNs = 0;
    QString runState;
    bool hasSamples = false;
    qint64 field = 0;
    quint32 endpoint = 0;
    RecordedScalar scalar = RecordedScalar::U8;
    bool enumeration = false;
    QVector<RecordedEnumLabel> labels{};
    bool labelsComplete = false;
    int width = 0;
    // What the device declared for the value when it was recorded
    // (RecordedField): the Catalog's series carry it. All empty in a
    // recording from before it was kept, and where nothing was declared.
    QString unit{};
    QByteArray low{}, high{};
};
// A run and session of a recording, apart from its values: a file lists all of its runs, however
// many values each has.
struct HistoryRun {
    QString runId, state; // state as HistorySeries::runState
    qint64 session = 0, utcMs = 0, monotonicOriginNs = 0, sessionUtcMs = 0, sessionMonotonicNs = 0;
    // The first and last time anything was read in the session.
    bool hasSamples = false;
    qint64 firstSampleNs = 0, lastSampleNs = 0;
    // Why the session began (RecordedSession::reason), "" where the file does not say. May
    // still change.
    QString reason{};
    // It is of another connection than the session before it, and the device says no ID: nobody can
    // tell whether it is the same one. May still change.
    bool maybeAnother = false;
    // The session it goes on from without a break: other values were chosen to be recorded, and the
    // first reading of them came within about two of the ones before the change, or after it, by how often it
    // was mostly read there; and a quarter of a second, for a computer that stands still. 0 for any other. With one
    // reading on each side nobody can tell, and it is 0 until there are more. May still change.
    qint64 goesOnFrom = 0;
    // The first and last time a request was answered in the session, 0 where none was: a device that has gone leaves a
    // request that comes back without a value, half a minute later or a whole night. An answer that refuses each single
    // value is one. May still change.
    qint64 firstValueNs = 0, lastValueNs = 0;
    // The device it is of, by its ID; "" of one that said none. May still change.
    QString sourceId{};
    bool operator==(const HistoryRun&) const = default;
};
struct HistoryPoint {
    enum class Gap { None, Status, Drained, NonPlottable, Event };
    HistoryKey key;
    qint64 utcMs = 0, startedNs = 0;
    qint32 itemStatus = 0, itemValueStatus = 0, status = 0, dispatch = 0, endpointStatus = 0, codec = 0, valueStatus = 0;
    RecordedOperation operation = RecordedOperation::ReadMany;
    FrameDisposition disposition = FrameDisposition::Applied;
    QByteArray raw; // exact little-endian bytes; never reconstructed from plot
    std::optional<double> plot;
    Gap gap = Gap::None;
    bool breakBefore = true;
    // Actual neighbouring observation outside a categorical plot viewport.
    // It anchors held geometry; it is never a generated sample/timestamp.
    bool boundary = false;
};
// A range as three arrays of one row per returned observation, in (time,
// sequence, ordinal) order: the same rows, in the same order, as the points
// the same query returns in the Points shape. A value is the plotted double,
// NaN exactly when the observation is a gap or not plottable. The exact bytes
// and statuses stay with a cursor query.
struct HistoryColumns {
    enum Flag : quint8 { BreakBefore = 1, Boundary = 2 };
    QVector<qint64> monotonicNs;
    QVector<double> values;
    QVector<quint8> flags; // Flag bits, and the HistoryPoint::Gap in bits 2-4
    qsizetype size() const { return monotonicNs.size(); }
    bool isEmpty() const { return monotonicNs.isEmpty(); }
    void clear() { monotonicNs.clear(); values.clear(); flags.clear(); }
    static HistoryPoint::Gap gap(quint8 flags) { return HistoryPoint::Gap((flags >> 2) & 7); }
};
// Who has the recording open for writing: nobody, this program, or another one, on another
// computer too: of that one nothing more can be known here, and it is taken for a writer while the
// newest reading is recent. May still change.
enum class HistoryWriter { None, ThisProgram, Another };
struct HistoryResult {
    quint64 token = 0, generation = 0;
    quint32 lane = 0; // the consumer's lane it was asked on
    HistorySeries series;
    QVector<HistoryPoint> points;
    HistoryColumns columns; // Shape::Columns ranges only; points is then empty
    QVector<HistorySeries> seriesList; // Catalog and Values, bounded by maximumSeries (<=recordingValues)
    HistoryKey next;
    qint64 fromNs = 0, throughNs = 0, scannedRows = 0;
    // superseded: a newer request on the same consumer and lane replaced this
    // one before it started; it is also cancelled.
    bool truncated = false, cancelled = false, superseded = false;
    // The file is a recording of an older format (a version before the
    // present one, recordingVersion): error says so in words
    // (recordingOldPathsWords()), and nothing in it is read.
    bool oldPaths = false;
    QString error, sqlErrorCode;
    // Catalog without paths: the runs and their sessions, newest first, bounded by
    // maximumSessions. The series of the first sessionsListed of them are all in seriesList;
    // those of another are read with Values. truncated speaks of seriesList,
    // sessionsTruncated of runs.
    QVector<HistoryRun> runs{};
    int sessionsListed = 0;
    bool sessionsTruncated = false;
    // Of the Catalog without paths, where a run of it is open: who writes it now.
    HistoryWriter writer = HistoryWriter::None;
    // Of a table (HistoryReader::write): its rows, without the head, and the size of its file.
    qint64 rows = 0, bytes = 0;
};
// Every reading of a recording's values as a table in a file (CSV: UTF-8 with its mark, commas, a
// decimal point): two columns of time, then one for each value. What was read together stands in one
// row; a read that failed leaves its cell empty; a break is a jump in the time and nothing else. A
// number is written so that it reads back as the bits that were recorded, a 64-bit integer whole, a
// state by its name. May still change.
struct HistoryTable {
    QString folder, file;    // the recording, as HistoryRequest has them
    QString target;          // the table's own path: it is there whole, or as it was before
    QString runId;           // empty: the newest
    bool everyRun = false;   // every run one after another on the time of day, runId unused
    qint64 session = 0;      // of the run; 0: all of them
    // The rows between two times, both of them included: UTC in ns, a run's start on this PC's
    // clock and the steady clock since. 0: from the first one, to the last.
    qint64 fromUtcNs = 0, throughUtcNs = 0;
    // What the second column counts from; 0: the start of the first run there is a row of.
    qint64 startUtcNs = 0;
    struct Column {
        QString path;
        QString title{};     // empty: the path, and its unit where it has one
        // A value of another run beside them: whose it is (session 0: all of its sessions), and
        // how far its times are moved.
        QString runId{};
        qint64 session = 0, shiftNs = 0;
    };
    QVector<Column> columns{}; // none: every value of the runs, by their paths
    QString timeTitle{}, secondsTitle{}; // "Time of day", "Seconds from start"
    quint64 generation = 0;  // as HistoryRequest::generation
};

// The one reader of a program's recordings: one worker thread, started at the
// first query and kept, and one read-only SQLite connection per database,
// opened once, its schema checked once and again only when the file's schema
// or version changes. A connection unused for idleCloseMs is closed, so a
// recording nobody looks at is not held open.
//
// Owner-thread API. Queries run one at a time in the order submitted. A
// consumer is a QObject on the owner thread with lanes of its own (a curve
// each, say); a newer query on the same consumer and lane takes the place of
// one that has not started, which finishes superseded. A result is delivered
// to its consumer's callback through that consumer's event queue, never after
// the consumer or the reader is gone.
class HistoryReader final : public QObject {
    Q_OBJECT
public:
    using Delivery = std::function<void(HistoryResult)>;
    // How much of a table is written, 0 to 1, and its rows so far.
    using Progress = std::function<void(double done, qint64 rows)>;
    struct Statistics {
        quint64 threads = 0;      // worker threads started (one per reader)
        quint64 connections = 0;  // SQLite connections opened
        quint64 closed = 0;       // ... and closed again
        quint64 schemaChecks = 0; // full schema validations
        quint64 queries = 0;      // queries executed by the worker
        quint64 superseded = 0;   // queued queries replaced by a newer one
        int open = 0;             // connections open now
    };
    explicit HistoryReader(QObject* parent = nullptr);
    // Cancels every query, joins the worker and closes every connection.
    ~HistoryReader() override;
    // The token of the queued query, or 0 when it was refused (problem()).
    quint64 submit(QObject* consumer, HistoryRequest request, Delivery done, quint32 lane = 0);
    // Writes a table, on the worker too, in slices of some 20 ms: the queries of others are answered
    // between two of them, and the recording that is written is never waited for. progress is told ten
    // times a second at most; the result has rows and bytes, or error in words. Cancelled, failed or
    // with nothing to write (error empty, rows 0) no file is left, and one that was there stays as it
    // was. The token, or 0 when it was refused. May still change.
    quint64 write(QObject* consumer, HistoryTable table, Progress progress, Delivery done, quint32 lane = 0);
    // How many rows that table would have, target unused: rows of the result, and truncated where
    // it is about so many, for values that were read apart make more rows than one of them has.
    // May still change.
    quint64 count(QObject* consumer, HistoryTable table, Delivery done, quint32 lane = 0);
    // Waits for a query or a table to be finished, so long at most, and says whether it is; its result
    // still comes through the consumer's queue. For what is short and has to be there when the call
    // returns. May still change.
    bool waitFor(quint64 token, int milliseconds);
    // A consumer's queued queries finish cancelled at once, its running one at
    // its next row. A lane of -1 means all of the consumer's lanes.
    void cancel(QObject* consumer, qint64 lane = -1);
    // Closes every connection under folder, then calls done on the owner
    // thread. From now until done has returned, no query under that root runs:
    // queued and running ones are cancelled and new ones finish with an error.
    // Before a recording's file is removed (Windows refuses an open file).
    void release(const QString& folder, std::function<void()> done);
    QString problem() const { return problem_; } // the last synchronous refusal
    Statistics statistics() const;
    void setIdleCloseMs(int milliseconds);
    static constexpr int defaultIdleCloseMs = 5000;
private:
    struct Shared;
    struct Job;
    // Owner-thread bookkeeping for a query until its result reaches its consumer.
    struct Pending {
        QPointer<QObject> consumer;
        const QObject* key = nullptr;
        quint32 lane = 0;
        std::shared_ptr<Job> job;
        Delivery done;
        Progress progress{};
        bool delivered = false; // its result is posted to the consumer and not yet run
    };
    struct Release {
        QString root;
        std::function<void()> done;
    };
    static void run(const std::shared_ptr<Shared>& shared, HistoryReader* owner);
    quint64 begin(QObject* consumer, HistoryTable table, bool counts, Progress progress, Delivery done, quint32 lane);
    quint64 enqueue(QObject* consumer, std::shared_ptr<Job> job, Delivery done, Progress progress, quint32 lane);
    void deliver(quint64 token, HistoryResult result);
    void told(quint64 token, double done, qint64 rows);
    void dropped(const std::shared_ptr<Job>& job, bool superseded);
    void released(quint64 ticket);
    void purge();
    std::shared_ptr<Shared> shared_;
    QThread* thread_ = nullptr;
    QHash<quint64, Pending> pending_;
    QHash<quint64, Release> releases_;
    quint64 nextToken_ = 0, nextRelease_ = 0;
    QString problem_;
};

// One query at a time over a HistoryReader, its own or a shared one: the
// interface HistoryView reads through.
// Owner-thread API. One outstanding query. No pending query queue: query() returns 0 while busy.
// Results have bounded owned data; the host rejects obsolete generation/token
// values before changing a view.
class RecordingHistory final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
public:
    // With its own reader, which it closes when it goes.
    explicit RecordingHistory(QObject* parent = nullptr);
    // Through a reader shared with other consumers; it must outlive this.
    explicit RecordingHistory(HistoryReader* reader, QObject* parent = nullptr);
    ~RecordingHistory() override;
    bool busy() const { return busy_; }
    quint64 query(HistoryRequest request);
    void cancel();
    QString problem() const { return problem_; } // synchronous admission refusal
    HistoryReader& reader() const { return *reader_; }
Q_SIGNALS:
    void changed();
    void finished(telemetry::recording::HistoryResult result);
private:
    void complete(HistoryResult result);
    std::unique_ptr<HistoryReader> owned_;
    HistoryReader* reader_ = nullptr;
    quint64 token_ = 0;
    bool busy_ = false;
    QString problem_;
};
} // namespace telemetry::recording
namespace telemetry::recording::detail {
// NOT API, and may change or go: the statements a page of a range runs (the
// samples, and with gap events, gapMode 1 for few of them and 2 for many, theirs), for this library's checks to ask SQLite
// for their plans. Bound as the reader binds them: the value's key and the run
// and session first (the gap statement: run, session, value), then from, through,
// the resume key (time twice, sequence twice, ordinal) and the limit.
QStringList historyStatements(int gapMode);
} // namespace telemetry::recording::detail
Q_DECLARE_METATYPE(telemetry::recording::HistoryResult)
#endif
