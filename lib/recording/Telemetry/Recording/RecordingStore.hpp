// Exact recordings of a device's values with bounded asynchronous storage. MIT.
#ifndef TELEMETRY_RECORDING_STORE_HPP
#define TELEMETRY_RECORDING_STORE_HPP
#pragma once

#include "LocalPath.hpp"
#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QPair>
#include <QtCore/QString>
#include <QtCore/QVector>
#include <array>
#include <functional>
#include <deque>
#include <memory>
#include <utility>

class QSqlDatabase;
class QThread;

namespace telemetry::recording {
// The recording format written and read here: version 7, the compact layout (a
// run an integer, a sample a row of a WITHOUT ROWID table keyed by its value and
// sequence, its time its batch's). Versions 1 to 6 are older formats (1 to 5 named
// the series "group.name", 6 kept a time, a UUID and two B-trees with every
// sample): such a file is neither read nor converted, and recordingOldPathsWords()
// says so.
inline constexpr int recordingVersion = 7;
QString recordingOldPathsWords();
// The same for a file made by a newer version of this program (a schema version
// above recordingVersion): not read, not touched.
QString recordingNewerWords();
// A recording may lie deeper than Windows' MAX_PATH (260): SQLite opens it by
// its extended-length name (LocalPath.hpp), through the long-path VFS.
void nameRecordingDatabase(QSqlDatabase& db, const QString& path, const QString& options);

// How much one recording takes, said here once: the writer, the reader's catalogue, the
// Trend and a host that asks before it starts follow these numbers.
// The values of one session: a full Watchlist (watchlistRowLimit, Telemetry/UX/WatchSample.hpp).
inline constexpr int recordingValues = 8192;
// What their description may weigh in memory (paths, units, ranges, names of enums): 2 KiB for
// each of them, where a value under a path of 200 characters weighs about 600 bytes.
inline constexpr qint64 recordingDescriptionBytes = qint64{2048} * recordingValues;
// The sessions a frame may belong to: the newest, and those before it that a read sent for an
// earlier list can still come back to. What an older one declared is not kept, however often a
// run's list changes.
inline constexpr int recordingOpenSessions = 4;
// What may wait for the disk: the longest description and as much again beside it for reads.
inline constexpr qint64 recordingQueueBytes = 2 * recordingDescriptionBytes;

// These values are the recording format, NOT casts of SDK enum ordinals.
enum class RecordedScalar : quint8 { Boolean = 1, U8, S8, U16, S16, U32, S32, U64, S64, F32, F64 };
enum class FrameDisposition : quint8 { Applied = 1, Failed, Drained };
// Batch: one Field of a Batch of FieldReads (WL-6), its frame holding that
// Field's values only, as a FieldRead's does.
enum class RecordedOperation : quint8 { FieldRead = 1, ReadMany, Batch };
struct RecordedEnumLabel {
    QByteArray raw; // exact declared-width little-endian code; no signed/JS conversion
    QString name;
};
// One recorded series: a whole Field (id is its endpoint id) or one value
// inside a struct or array Field (id is the Watchlist's key, endpoint |
// (1 + leaf ordinal) << 32). path names it in the one path grammar, as the
// Watchlist and the live Plot do: "device/Config", "device/Config.Gain",
// "demo/adc/channel1/Samples[3]" - every group, the endpoint, then the
// member, a name's own "/ . [ ] \" escaped.
struct RecordedField {
    quint64 id = 0;
    QString path;
    RecordedScalar scalar = RecordedScalar::U8;
    bool enumeration = false;
    QVector<RecordedEnumLabel> labels{}; // frozen at admission, at most 256
    bool labelsComplete = false; // false for a bounded dictionary
    quint32 endpoint = 0; // a whole Field's may stay 0: it is its id
    // What the device declared for the value when it was recorded (CL-3): its
    // unit ("V"), and its range as two little-endian values of its scalar's
    // width; empty for none. An enum or a bool has neither.
    QString unit{};
    QByteArray low{}, high{};
};
struct RecordedSession {
    qint64 key = 0;
    QString nativeSession, admission;
    // Why it begins: "admission" (a device admitted), "watchlist" (the
    // Watchlist changed while recording); saved as the session's event. A recorder
    // says "connection", "values" (others are recorded from now on), "silence" (nothing came
    // for many readings though the connection stood: RecordingPace), and after it had
    // to stop "stopped:" and what stopped it: full, readonly, locked, slow, disk.
    QString reason = QStringLiteral("admission");
    QByteArray fingerprint;
    qint64 utcMs = 0, monotonicNs = 0;
    QVector<RecordedField> fields;
};
struct RecordedRow {
    quint64 field = 0; // the series: RecordedField::id
    qint32 status = 0;
    qint32 valueStatus = 0; // native value validation, separate from per-item status
    quint8 width = 0; // 0 means no value. Otherwise exactly the declared scalar width.
    std::array<quint8, 8> raw{}; // canonical little-endian wire bytes, never a double
};
// A value's readings lie at most 256 places out of time order: a read takes its sequence
// when it is sent, and the pushes that waited behind it (up to 256,
// DynamicWatchlist::makeRoomWaiting()) are numbered after it with their own, earlier times.
// The reader finds a value's first and last time among 257 readings from each end of its
// sequence, so a range read holds every reading within that. A reading further out of time
// order may be left out of a range read; it is still in the file.
struct RecordedFrame {
    qint64 sequence = 0, session = 0, cycle = 0, portion = 0;
    qint64 startedNs = 0, completedNs = 0, utcMs = 0;
    qint32 status = 0, dispatch = 0, endpointStatus = 0, codec = 0, valueStatus = 0;
    RecordedOperation operation = RecordedOperation::ReadMany;
    FrameDisposition disposition = FrameDisposition::Applied;
    quint8 count = 0;
    std::array<RecordedRow, 32> rows{};
};
struct RecordingContext {
    QString folder; // an existing folder by its canonical path, with no link in it
    QString file; // inside it, "2026/pump.sqlite" (databaseName, LocalPath.hpp); folders are made
    // A run that is in the file goes on, with initialSession as one session more of it: of
    // the same source, the same start. Its sequence goes on where it was. May still change.
    QString runId, sourceId, sourceConfidence;
    // The start by both clocks, and every time after it by std::chrono::steady_clock, as a WatchFrame
    // has it. On Linux that clock stands still while the computer sleeps: the store adds what was
    // slept since the run began, so that what comes after it is at its time of day.
    qint64 startedUtcMs = 0, monotonicOriginNs = 0;
    RecordedSession initialSession;
};
// What waits for the disk is bounded by the memory it holds, not by a count of requests: the
// 32 MiB asked for by default hold about 30,000 completed requests of up to 32 values each.
// How long a pause of the disk that rides out follows from the rate of the requests alone;
// README.md of this library has the times measured. A disk slower than the reads fills it in
// the end, and the recording ends then (RetainedAtCapacity).
struct RecordingLimits {
    qsizetype queuedItems = 0; // at most this many requests as well; 0: the bytes alone
    qint64 queuedBytes = recordingQueueBytes; // at most 64 MiB
    // How long a file that another program holds locked is waited for, at the start of each
    // transaction, before the recording ends with SQLite's own words; at most 10 minutes. The
    // reads wait in the queue meanwhile and are bounded as above. Opening the file does not
    // wait for it (1 s), nor does a store being destroyed.
    int lockedMs = 30000;
    // The same for the opening, at most 10 minutes, where a second is not enough: a run that goes
    // on after a break would end at a backup that has the file just then. Progress::lockedMs says it,
    // the state is Starting, and stop() ends the wait: the file stays as it was. May still change.
    int openLockedMs = 0;
};
// How many of a session's values, counted from its first, one recording takes: all of them,
// or as many as recordingValues and recordingDescriptionBytes leave room for. What may be wrong
// with a value itself is not asked here: a session with such a value is refused by start().
qsizetype recordableValues(const RecordedSession& session);

// Owner-thread API. The worker alone creates/uses/removes its SQL connection.
// One bounded ordinary queue, one reserved terminal-frame slot and an independent
// terminal-event/stop flag. No event per frame and no borrowed device/GUI objects.
class RecordingStore final : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Starting, Recording, Draining, Finished, Failed };
    enum class Submission { Refused, Queued, RetainedAtCapacity };
    Q_ENUM(State)
    Q_ENUM(Submission)
    struct Progress {
        State state = State::Idle;
        qint64 accepted = 0, committed = 0;
        qint64 lastAccepted = 0, lastCommitted = 0;
        qint64 failedFrom = 0, failedThrough = 0;
        qsizetype queuedItems = 0;
        qint64 queuedBytes = 0;
        // Another program holds the file locked, and it has been waited for this long, told
        // about once a second; 0 when it is not. At RecordingLimits::lockedMs the recording ends.
        qint64 lockedMs = 0;
        QString error, sqlErrorCode, databasePath;
    };
    explicit RecordingStore(QObject* parent = nullptr);
    ~RecordingStore() override;
    bool start(RecordingContext context, RecordingLimits limits = {});
    // Call before starting work in the new admission. False means it was NOT queued. Frames of
    // the last recordingOpenSessions sessions are taken from then on, of an older one refused.
    bool beginSession(RecordedSession session);
    // Every well-formed frame submitted while Recording is retained, including ONE
    // frame at capacity. RetainedAtCapacity stops further admission and drains with
    // a visible backpressure error. The caller must stop the next poll immediately.
    // A Refused result never means accepted/durable; do not hide it from the user.
    Submission submit(RecordedFrame frame);
    // Call only AFTER accepted device work has drained and its terminal frame was
    // submitted. This reserves the end/gap event independently of a full queue.
    bool stop(QString reason = QStringLiteral("stopped"));
    Progress progress() const;
    // True only for Recording with ordinary room for another maximum-size frame.
    bool hasCapacity() const;
    // What the computer has slept since the run began, looked at now, as it is added to a time that is
    // given (RecordingContext); 0 where the steady clock goes on meanwhile. May still change.
    qint64 sleptNs() const;
    // Back to Idle, forgetting a finished or failed run's progress and path:
    // after its file was removed. False, and nothing changes, while a run is
    // still starting, recording or draining.
    bool reset();
Q_SIGNALS:
    void changed();
    void ready(); // database/schema/initial session committed, not merely thread started
    void finished(); // all accepted frames committed or explicitly reported failed
private:
    struct Shared;
    // Each open session's declared widths by field, the newest session last.
    using Widths = std::deque<std::pair<qint64, QHash<quint64, int>>>;
    void worker(const std::shared_ptr<Shared>& state, RecordingContext context);
    void notify(const std::shared_ptr<Shared>& state);
    void deliver(const std::shared_ptr<Shared>& state);
    std::shared_ptr<Shared> state_;
    QThread* thread_ = nullptr;
    Widths widths_; // owner thread: the sessions queued so far, for submit()
    // The run of this store, what the computer had slept as it began, and since, as it was last added.
    qint64 slept() { return slept_ = sleptNs(); }
    QString run_;
    qint64 sleptBefore_ = 0, slept_ = 0;
};
namespace detail {
// NOT API, and may change or go: what the first 100 bytes of a file say of it,
// before SQLite opens it (opening a WAL file leaves -wal and -shm beside it, and a
// writer that closes one checkpoints into it). Ours (TLR1) with a schema version of
// 1 to 6 is Older, above recordingVersion is Newer; anything else, a file that is
// no recording or does not exist included, is Fine here and judged by the open.
enum class FileVerdict { Fine, Older, Newer };
FileVerdict recordingFileVerdict(const QString& path);
// The same name as nameRecordingDatabase() gives, for a file that is read alone: no -wal is looked for, no -shm made and
// nothing locked. Only where nobody writes it.
void nameRecordingFile(QSqlDatabase& db, const QString& path, const QString& options);
// NOT API, and may change or go: whether a SQLite database is there, a recording or any other, or
// what lies beside one (-wal, -shm, -journal, .lock). A file by its content, so by whatever name or
// link: nothing else that is written takes its place.
bool holdsDatabase(const QString& path);
// NOT API, and may change or go: for this library's own checks, which can reach
// installed headers only. Run by the worker after it has published its end and told
// the owner, and before its thread returns - the window in which a run is over and
// its thread is not. Empty by default.
void setWorkerExitHook(std::function<void()> hook);
// NOT API, and may change or go: what this computer has slept since it was started, ns, as far as its
// steady clock stood still meanwhile, in place of what the system says; empty: the system's again.
void setSleptClock(std::function<qint64()> sleptNs);
} // namespace detail
} // namespace telemetry::recording
#endif
