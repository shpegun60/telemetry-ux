// A recording's runs, drawn by the live Plot's TracePlot (TR-2; here since DQ-1f). MIT.
#ifndef TELEMETRY_UX_RECORDED_TRACES_HPP
#define TELEMETRY_UX_RECORDED_TRACES_HPP
#pragma once
#include <Telemetry/Recording/RecordingHistory.hpp>
#include <Telemetry/Recording/TableSaver.hpp>
#include <Telemetry/UX/SameDevice.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace telemetry::ux {
using namespace telemetry::recording;

// One run and session of a recording, its chosen values read into a
// WatchTraces that TracePlot draws as it draws the live Plot: the cursor and
// reference, the end pin and Measure, box zoom and Back, copy and CSV, lanes,
// the curve dialog and find all work on it unchanged. GUI-thread owned; every
// read goes through the program's one HistoryReader.
//
// Each plotted value is read whole first: every reading when the first page
// of them holds the value (4,096), else first, lowest, highest and last per
// bucket over the run, 2,048 buckets, so All draws at once; then every reading
// again when the value has at most 16,384 of them. A state (a bool or an enum)
// is read as its changes. Zoomed in to a span whose readings fit the same
// 16,384, every reading of the span is read and merged in place of the
// buckets there, so the lines, the cursor and Measure's statistics come from
// the readings as recorded; a later view supersedes a read not yet done. The
// bound keeps a read of 16 values to a few pages each: the reader's pages of a
// long range cost more the more of it is left. A run
// this program is writing (liveRunId) is followed: twice a second the readings
// after the last one read are added. One another program writes gains them when
// the host asks: refresh(), or open() of the same file.
//
// All runs (TR-4, selectAllRuns): every run of the file one after another on
// the time of day, each plotted value one curve across them. Each run's part
// of a value is read as one run's value is, its share of the budget the
// runs' (the page, the buckets and what is read whole divided among them),
// moved onto the newest run's clock by its time of day, and joined: the line
// breaks between two runs, and the time between them is a pause, "No
// recording 20:36-22:14". Zoomed in, a part's every reading is read as for
// one run. From run start has no meaning there: the axis is the time of day.
// "From another run..." does not apply (every run is there already).
//
// Whole runs (setWholeRuns): the connection lost and back makes a new
// session of the same run, and to who looks at a run it is one run. runs then has an entry for
// each run and not for each session, and one run is shown as every run is: each session's part
// of a value read by itself, on the run's own time, the line broken and a pause between two.
// Where only the values that are recorded were changed the line goes on, and there is no pause
// (HistoryRun::goesOnFrom). A session that begins joins what is shown; nothing is read anew and
// the zoom stays.
//
// Every run and session of the file is listed, however many values each has. The first read
// brings the values of the newest ones with them, up to recording::recordingValues; those of
// an older one are read when it is chosen or asked for (valuesOf), and for every run on one
// axis the plotted values alone are read, in all of them.
//
// What a host keeps of it (capture/restore):
// the file, the run and session, the values plotted and their looks, and the
// axis. The saved Trend of version 1 to 3 - a series by run, session and Field
// id, a colour, a visibility and k and b - is read too: each visible series is
// plotted by its path, its colour and k and b kept.
// Every signal is told from a turn of the event loop of its own, in the order
// they came to be, each once however often it happened: what hears one may do
// anything, destroy this too. The properties are never behind.
class RecordedTraces : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* traces READ traces CONSTANT)
    Q_PROPERTY(bool hasDatabase READ hasDatabase NOTIFY changed)
    Q_PROPERTY(QString databasePath READ databasePath NOTIFY changed)
    // The runs and sessions of the file (with whole runs its runs), newest first, for the run picker:
    // {key, runId, session, sessions, label, name, title, detail, tooltip,
    // recording, unclean, startUtcMs, endUtcMs}. With whole runs also breaks, each {fromUtcMs,
    // toUtcMs, why, wrong}, wrongs, how many of them were no matter of the connection, elsewhere:
    // another program is writing it, and waits: this one goes on with it when the device is back.
    // These five may still change. And whose it is: device, its ID, "" of one that said none, and
    // whose, what that is called now, "Without an ID" for those. May still change.
    Q_PROPERTY(QVariantList runs READ runs NOTIFY runsChanged)
    Q_PROPERTY(int runIndex READ runIndex NOTIFY runsChanged)
    Q_PROPERTY(QVariantMap run READ run NOTIFY runsChanged)
    // The newest run of each recording that the host has beside this file, where there is more than
    // one device among them all (ofSeveral), and none otherwise: {key, device, whose, title, detail, startUtcMs, endUtcMs}; openBeside(key) shows it. May still change.
    Q_PROPERTY(QVariantList beside READ beside NOTIFY runsChanged)
    // What the host says at the end of that list, that there are more of them for one: "" for nothing, and without
    // such a list. May still change.
    Q_PROPERTY(QString besideNote READ besideNote NOTIFY runsChanged)
    // The runs here, and those beside them, are of more than one device: a list of them says whose
    // each is. May still change.
    Q_PROPERTY(bool ofSeveral READ ofSeveral NOTIFY runsChanged)
    // Whether runs has an entry for each run, or one for each of its sessions. May still change.
    Q_PROPERTY(bool wholeRuns READ wholeRuns CONSTANT)
    // Every run of the file is shown on one axis (selectAllRuns); run is then
    // allRunsEntry.
    Q_PROPERTY(bool allRuns READ allRuns NOTIFY runsChanged)
    // The run picker's entry for every run: {label, name, title, detail,
    // tooltip, runs}; runs counts the runs (a run's sessions are one run).
    Q_PROPERTY(QVariantMap allRunsEntry READ allRunsEntry NOTIFY runsChanged)
    // The chosen run and session's recorded values: {path, states,
    // hasSamples}, in the catalogue's order; empty while they are read
    // (loading). Whether one is plotted is the traces' (plotted).
    Q_PROPERTY(QVariantList values READ values NOTIFY runsChanged)
    // Something recorded is not offered: with every run shown, values only older runs have,
    // past recording::recordingValues series; or the oldest of more than
    // recording::recordingSessions runs and sessions, whose readings are not
    // among those of every run either.
    Q_PROPERTY(bool catalogLimited READ catalogLimited NOTIFY runsChanged)
    // Reads in flight; a plotted value not read yet, or none of them with a
    // reading while more is read or the run is still written, until a read
    // fails (problem); a state with more changes than are kept (65,536).
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(bool partial READ partial NOTIFY changed)
    // The chosen run is the one this program is writing: Follow is offered.
    Q_PROPERTY(bool writing READ writing NOTIFY changed)
    // Every plotted value is read and none has a reading in the view.
    Q_PROPERTY(bool emptyView READ emptyView NOTIFY changed)
    // Why it cannot be read; empty while there is nothing to say. What failed
    // is read again with the file's runs: refresh(), open(), or the run shown
    // chosen again.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // The run WatchRecording writes now, or empty.
    Q_PROPERTY(QString liveRunId READ liveRunId WRITE setLiveRunId NOTIFY changed)
    // The time axis counts from the run's start (the default) or is the time
    // of day; kept by capture().
    Q_PROPERTY(bool fromStart READ fromStart WRITE setFromStart NOTIFY changed)
    // What of it can be saved as a table, every reading of it: {what: "view" (the values drawn, in
    // the time that is in view or from the reference to the end, as they lie), "run" (those drawn of
    // the run shown, or of every run, whole) and "all" (all its values), values, fromUtcMs, toUtcMs,
    // rows, about; of the first also pinned}; rows is -1 until countSavings() has counted them in the file, 0 for none. May
    // still change.
    Q_PROPERTY(QVariantList savings READ savings NOTIFY savingsChanged)
    // The TraceView that draws the traces: its view decides what is read in full.
    Q_PROPERTY(QObject* view READ view WRITE setView NOTIFY viewChanged)
    // Values to plot when a run opens with none (the live Plot's), if recorded.
    Q_PROPERTY(QStringList preferredPaths READ preferredPaths WRITE setPreferredPaths NOTIFY changed)
public:
    static constexpr int limit = WatchTraces::limit;
    static constexpr int overviewBuckets = 2048; // two reads of the reader's 1,024
    static constexpr qint64 wholeReadings = 16384;
    static constexpr qint64 changesKept = 65536;
    static constexpr int followMs = 500;

    explicit RecordedTraces(HistoryReader* reader = nullptr, QObject* parent = nullptr);
    ~RecordedTraces() override;

    QObject* traces() { return &traces_; }
    WatchTraces& watchTraces() { return traces_; }
    bool hasDatabase() const { return !database_.isEmpty(); }
    QString databasePath() const { return database_; }
    QVariantList runs() const { return runsCache_; }
    int runIndex() const;
    QVariantMap run() const;
    QVariantList beside() const { return besideCache_; }
    QString besideNote() const { return besideNoteCache_; }
    bool ofSeveral() const { return ofSeveral_; }
    bool wholeRuns() const { return wholeRuns_; }
    bool allRuns() const { return byParts_ && only_.isEmpty(); }
    QVariantMap allRunsEntry() const { return allRunsCache_; }
    QVariantList values() const { return valuesCache_; }
    bool catalogLimited() const { return catalogLimited_; }
    bool busy() const { return inFlight_ > 0; }
    bool loading() const;
    bool partial() const;
    bool writing() const;
    bool emptyView() const { return emptyView_; }
    QString problem() const { return problem_; }
    QString liveRunId() const { return liveRun_; }
    void setLiveRunId(const QString& runId);
    // The run shown is the one this program writes, or the last it wrote.
    bool showsLiveRun() const;
    // Always the time of day while every run is shown.
    bool fromStart() const { return fromStart_ && !allRuns(); }
    void setFromStart(bool fromStart);
    QObject* view() const { return view_; }
    void setView(QObject* view);
    QStringList preferredPaths() const { return preferred_; }
    void setPreferredPaths(const QStringList& paths);

    QVariantList savings() const { return savings_; }
    Q_INVOKABLE void countSavings();
    // One of them into a file, by the traces' saver: empty when it has begun, else why not. What is
    // in view is that of the moment it was counted, and what follows a run that is written goes
    // to this one; "again" is what was wanted last. May still change.
    Q_INVOKABLE QString saveReadings(const QString& what, const QUrl& file);
    // How large the file is now, in bytes, what waits beside it for its place included. May still
    // change.
    Q_INVOKABLE double fileBytes() const;

    // The folder the recordings are in, by its canonical path: a file is opened
    // and kept (capture) by its name inside it. Another folder, or none, lets
    // the open file go.
    QString folder() const { return folder_; }
    void setFolder(const QString& folder);
    // Opens a recording of the folder, by its name in it or its absolute path,
    // at preferredRun's newest session when given, else at the newest run.
    Q_INVOKABLE bool open(const QString& database, const QString& preferredRun = {});
    // Lets the file go (before it is removed); the saved choice is untouched.
    Q_INVOKABLE void closeDatabase();
    // Reads the file's runs again, and what the plotted values gained since they were read: in a
    // file another program writes nothing is looked for by itself. A host that shows such a file
    // calls it when it wants to see it grow, and again once busy is over: a call takes the place of
    // the one before whose answer has not come.
    Q_INVOKABLE void refresh();
    // The recording of that row of beside, at its newest run. May still change.
    Q_INVOKABLE bool openBeside(const QString& key) { return open(key); }
    Q_INVOKABLE bool selectRun(int index);
    // Every run of the file on one time axis; selectRun goes back to one.
    Q_INVOKABLE bool selectAllRuns();
    // + Value: plots a value of the chosen run; empty, or why not in words.
    Q_INVOKABLE QString add(const QString& path);
    Q_INVOKABLE void remove(const QString& path);
    // + Value > From another run...: the values recorded in run runIndex (an
    // index of runs), {path, states, hasSamples, key, plotted}; key is the
    // name the value has on the Trend when it is plotted from there -
    // "measure.Voltage · 18:02", the run's start as the chip's suffix - and
    // what remove() takes it off by. It is drawn beside the chosen run's
    // curves: from its own run's start on "From run start", at its own time of
    // day on "Time of day" (the traces keep an anchor per curve). Empty, or
    // why not in words. A run's value overlaid stays when another run is
    // chosen; capture() does not keep it. The values of a run that is not
    // read yet are read when valuesOf asks, which is empty until runsChanged.
    Q_INVOKABLE QVariantList valuesOf(int runIndex) const;
    Q_INVOKABLE QString addFromRun(int runIndex, const QString& path);
    Q_INVOKABLE bool isOverlay(const QString& key) const { return overlays_.count(key) > 0; }
    Q_INVOKABLE QVariantMap capture() const;
    Q_INVOKABLE bool restore(const QVariantMap& state);
    // "measure.Signal 04", "device.Config.Gain", "data.Samples[3]".
    static QString pathOf(const HistorySeries& series);

protected:
    // A run is one entry of runs() and is shown whole, however many sessions it has. Before
    // anything is opened. May still change.
    void setWholeRuns() { wholeRuns_ = true; }
    // What cannot be read and what finds no place is said as to who uses a program, not in words().
    // Before anything is opened. May still change.
    void setProgramWords() { programWords_ = true; }
    // The run this program goes on with when its device is back: open in the file, and not one that
    // ended unexpectedly. May still change.
    // stopped: why it is not written though the device is there, "the disk is full".
    // goesOn: what it waits for in the host's own words, "Goes on once you connect to the device
    // again": who looks for the device is another matter in each program.
    void setOpenRun(const QString& runId, const QString& stopped = {}, const QString& goesOn = {});
    // The devices that this program has met, {id, name, keeps} each as TelemetrySession::calledAll()
    // has them: a file has only the ID of each. May still change.
    void setKnownDevices(const QVariantList& devices);
    // One of them, as it says itself now. May still change.
    void meet(const DeviceSaid& device);
    // The recordings beside this one, the newest run of each: {key, the file as open() takes it;
    // device, its ID; runs, how many there are; runId, and open, that it is not closed in the file; elsewhere,
    // another program is writing it; startUtcMs, endUtcMs}. note: besideNote. May still change.
    void setBeside(const QVariantList& recordings, const QString& note = {});
    // The list of runs is looked at: the moment to look for what lies beside. May still change.
    virtual void lookBeside() {}
    // The run another program is writing now, "" without one. May still change.
    QString runElsewhere() const { return elsewhere_; }
    // Reads through another's reader from now on, kept for as long as this does.
    void share(std::shared_ptr<HistoryReader> reader);
    void setProblem(const QString& text);
    // A host that keeps its recordings in a layout of its own says which names
    // are recordings, and has words of its own for them.
    virtual bool accepts(const QString& file) const;
    // What is said when there is no folder, no such recording in it, a saved
    // choice whose file is gone (%1) or that cannot be read, and a file that
    // cannot be (%1, why).
    struct Words {
        QString noFolder, notFound, missing, malformed, unreadable;
    };
    virtual Words words() const;

Q_SIGNALS:
    void changed();
    // The runs, the run chosen or its values changed: only then, so a list
    // open on them keeps its place while the reads come in.
    void runsChanged();
    void viewChanged();
    void savingsChanged();
    // Another run is shown: pins and the cursor on the old one mean nothing.
    void runChanged();
    // A Follow tick, or a look at a file another program writes that found it
    // grown, asks for what was recorded since the last (refreshing), and has
    // it all (refreshed): the measurement's ends of a refresh.
    void refreshing();
    void refreshed();

private Q_SLOTS:
    void viewMoved();

private:
    friend class TelemetryHistoryTraces; // picked_, restored_, restoring(), switching_ and catalogOut_
    struct RunRow {
        QString key, runId, state; // key: sessionKey()
        qint64 session = 0, runUtcMs = 0, originNs = 0, sessionUtcMs = 0;
        qint64 firstNs = 0, lastNs = 0; // the whole run's readings
        qint64 sessionFirstNs = 0, sessionLastNs = 0; // the session's own, 0 without one
        qint64 valueFirstNs = 0, valueLastNs = 0;     // of those the ones that brought values: a break is between two of them
        QString reason; // why the session began, as the file has it
        QString device; // the ID, "" of one that said none
        bool maybeAnother = false; // as HistoryRun has it
        qint64 goesOnFrom = 0; // as HistoryRun has it
        bool any = false;
        int sessions = 1;
    };
    struct Detail {
        qint64 fromNs = 0, throughNs = 0;
        std::vector<TraceReading> rows;
    };
    struct Curve {
        HistorySeries series;
        bool states = false;
        int slot = 0; // its three lanes; no two curves have ever had the same
        quint64 generation = 0;
        quint64 tickets[3] = {0, 0, 0};
        // Read whole: every reading (exact) or the buckets, through this time.
        bool loaded = false, exact = false, capped = false;
        std::vector<TraceReading> overview;
        qint64 overviewThroughNs = 0;
        qint64 pieceNs = 0; // the time of one bucket of the overview; 0 for a state's changes
        qint64 rows = 0;          // readings through overviewThroughNs
        bool wholeOut = false;    // a read of the whole is on its way: another would take its place
        // Every reading since overviewThroughNs, as Follow adds them.
        std::vector<TraceReading> tail;
        qint64 lastNs = 0;        // the newest reading read
        qint64 listedNs = 0;      // the newest there is, by the file's runs as they were read last
        std::optional<Detail> detail;
        bool detailWanted = false, following = false;
        // Every reading of the whole value is being read: no view of it is.
        bool wholePending = false;
        // A read of the whole ended without it: made again when the file's runs are read again.
        bool unread = false;
        // A run's part of a value shown across every run: the value's path,
        // the shift from its run's clock to the newest run's, its run's
        // start (the parts' order), and how many parts share the budget.
        QString owner;
        qint64 shift = 0, startUtcMs = 0;
        int share = 1;
    };
    enum Kind { Overview = 0, Range = 1, Tail = 2 };
    struct Read {
        HistoryRequest request;
        quint64 generation = 0, ticket = 0;
        std::vector<TraceReading> rows;
        qint64 scanned = 0;
        qint64 firstNs = 0, lastNs = 0; // the value's first and last time, as a read of it alone finds them
        int pages = 0, maximumPages = 1;
        bool capped = false;
    };
    using Finish = std::function<void(Curve*, Read&)>;  // null: the read was dropped

    // A value of another run on the Trend, by its key; with whole runs of all its sessions
    // (session 0), a part each as the shown run's are.
    struct Overlay {
        QString runId, path;
        qint64 session = 0;
    };
    // Whether a path is drawn part by part, and the parts of a laid one.
    bool inParts(const QString& path) const;
    // Which of them are looked up by the path the file has.
    QString recordedPath(const QString& path) const;
    const RunRow* runOf(const QString& runId, qint64 session) const;
    // "18:02", with the second when another run starts in the same minute and
    // " · session N" for a run of several.
    QString suffixOf(const RunRow& row) const;
    // "device/Config.Gain · 18:02": suffix is suffixOf() of its run, worked out once a list.
    static QString overlayKey(const QString& path, const QString& suffix) { return path + QStringLiteral(" \u00b7 ") + suffix; }
    // A curve's shift from the time its own run recorded to the shared time
    // of the traces (the view's).
    qint64 shiftOf(const QString& path) const { return traces_.shiftNs(path); }
    // The same for a curve, a run's part of a value included.
    qint64 shiftOf(const QString& key, const Curve& curve) const
    {
        return curve.owner.isEmpty() ? shiftOf(key) : overlays_.count(curve.owner) ? shiftOf(curve.owner) : curve.shift;
    }
    // By parts: the series of a path, one a run and session; a part's key.
    std::vector<const HistorySeries*> partsOf(const QString& path) const;
    static QString partKey(const QString& path, const HistorySeries& series);
    // Shows every run, or the sessions of the run only alone, part by part.
    void enterParts(const QString& only, bool keepPlotted);
    // Of what is shown by parts.
    bool among(const QString& runId) const { return only_.isEmpty() || runId == only_; }
    // The row of an entry of runs(): with whole runs the newest session of that run. -1: none.
    int rowAt(int index) const;
    // The newest session of a run, null when it is not listed.
    const RunRow* newestOf(const QString& runId) const;
    // The run meant when the runs came again: one asked for, the one shown, else the newest.
    void showWholeRun(const QString& previousRun);
    // An empty plot is filled with the preferred values the run has.
    void plotPreferred();
    // The readings of the series go on: the session this program writes.
    bool written(const HistorySeries& series) const;
    // A session's part of a run's budget, by the time it takes of it: one in so many.
    static int shareOf(qint64 own, qint64 all, int parts);
    void startPart(const QString& path, const HistorySeries& series, int share, bool first);
    // A value of another run laid over the one shown.
    bool laid(const HistorySeries& series) const;
    // The parts of a value joined into its one curve, at most once an
    // event-loop turn however many reads come in.
    void queueJoin(const QString& path);
    void publishJoined(const QString& path);
    // The pauses between two runs, with whole runs between two sessions, on the axis's clock.
    void setRunGaps();
    std::vector<TraceReading> mergedOf(const Curve& curve) const;
    // Where mergedOf() has buckets or changes and not every reading.
    static std::vector<WatchTraces::Thinned> thinnedOf(const Curve& curve);
    QVariantMap listAllRuns() const;
    // What each device of these lists is called, by its ID.
    QHash<QString, QString> whoseAll() const;
    QVariantList listBeside(const QHash<QString, QString>& whose) const;
    // What a run is at, as both lists say it: it is written here or by another program, waits for its device, or was
    // cut short. Empty for one that has ended.
    QStringList stateWords(bool recording, bool elsewhere, bool waits, bool cut, qint64 endUtcMs) const;
    bool hasRun(const QString& runId) const;
    // A run's readings moved onto the axis's clock (the oldest run's) by its time of day.
    qint64 runShift(const RunRow& row) const;

    void clear();
    HistoryRequest base() const;
    void readCatalog();
    void catalogArrived(HistoryResult result);
    void rebuildRuns(const QVector<HistoryRun>& runs);
    // What a session's values are kept under.
    static QString sessionKey(const QString& runId, qint64 session) { return runId + u'/' + QString::number(session); }
    // Every value of the session is in catalog_.
    bool known(const RunRow& row) const { return known_.contains(row.key); }
    // The chosen session's values are being read: what is plotted waits for them.
    bool waiting() const;
    void readValues(const RunRow& row, bool toShow);
    // Every path a whole run ever recorded, where the sessions that are known are not all of it: a
    // value that was taken off the list long ago is one of its values too.
    void readEver(const QString& run);
    const QVector<HistorySeries>* everOf(const QString& run) const;
    // The sessions of the values laid over the one shown, those that gained readings: read again
    // one at a time, for a newer request takes the place of one on its lane that has not begun.
    // Whoever chose a session in between is served first: this goes on when nothing is asked for.
    void readLaid();
    void valuesArrived(const QString& key, qint64 through, HistoryResult result);
    // The session has a newer reading than when its values were read: which of them have
    // readings may have changed since.
    bool gained(const QString& key) const;
    // Out of recent_, what is more than a few: the oldest, the one shown never.
    QStringList takeOldest(const QString& shown);
    // The second half of choose(), once the session's values are known.
    void settle(bool keepPlotted);
    // Every run shown: whether each run's part of the value is known; the read of those not.
    bool partsKnown(const QString& path) const;
    // Every value of every session of a run is in catalog_; of every run, "".
    bool covered(const QString& run) const;
    // The single series of sessions whose values are not known: parts, of these paths or (none) of any.
    void dropParts(const QStringList& paths = {});
    void readParts(QStringList paths);
    // The words of the states of catalog_, every run shown; and of one value, as its parts read
    // them: the newest run's that has any.
    void nameStates();
    void nameState(const QString& path);
    // The runs' and values' lists afresh; runsChanged() when they differ.
    void refreshLists();
    QVariantList listRuns(const QHash<QString, QString>& whose) const;
    // Whole runs: an entry each, with its breaks and why.
    QVariantList listWhole(const QHash<QString, QString>& whose) const;
    // Why nothing was recorded before a session that began so, for inside a sentence; wrong: it was
    // not the connection, nor somebody's wish.
    static QString whyOf(const QString& reason, bool* wrong = nullptr);
    // The same, and that the device may be another one since.
    static QString doubted(const QString& why);
    QVariantList listValues() const;
    bool choose(int index, bool keepPlotted);
    const RunRow* chosen() const;
    const HistorySeries* seriesOf(const QString& path) const;
    void reconcile();
    // The unit and the range of a plotted number, as its recording kept them.
    void declare(const QString& path);
    void startCurve(const QString& path);
    void stopCurve(const QString& path);
    void loadWhole(const QString& path);
    void readWhole(const QString& path);
    void read(const QString& path, Kind kind, HistoryRequest request, int maximumPages, Finish finish);
    void submitPage(const QString& path, Kind kind, std::shared_ptr<Read> state, Finish finish);
    void publish(const QString& path);
    // Reads what was recorded after each value's newest reading; force: also
    // when the run is not written by this program (its last readings, or what
    // another program added).
    void follow(bool force = false);
    // The file has readings after the newest one read, and nobody follows the run: another program
    // writes it, or this one while an older run is shown with the value laid over it.
    bool behind(const Curve& curve) const;
    // The file's runs read again: a value whose read failed is read again, and one listed before
    // its first reading when it has one, for a run no longer written is not followed.
    void lookAgain(const QString& path, const HistorySeries& now);
    void lookAgain(); // every curve
    void updateFollowTimers();
    void planRanges();
    void requestRanges();
    std::pair<qint64, qint64> viewNs() const;
    void updateEmptyView();
    void applyPending();
    // A saved Trend still waits for its values, and what is plotted now would go with it.
    bool restoring() const { return pending_ && chosen(); }
    // The user went to a run, or to every run (null), before it came: it is plotted there.
    void redirectPending(const RunRow* row);
    // What to tell in the next turn.
    enum Told : unsigned { Runs = 1, Run = 2, View = 4, Refreshing = 8, Refreshed = 16, Changed = 32 };
    void tell(unsigned what);
    void notify() { tell(Changed); }

    // What is drawn between two times of the axis, as a table of the file's own readings.
    HistoryTable tableOf(qint64 fromNs, qint64 throughNs) const;
    HistoryTable tableOf(const QString& what) const;
    QString full(const QString& path) const; // no room for another
    void tellSavings();
    // The sentence of a read that failed.
    QString unreadable(QString why) const;
    // The name inside the folder of an existing recording; empty: none of it.
    QString nameOf(const QString& database) const;

    std::shared_ptr<HistoryReader> owned_;
    HistoryReader* reader_ = nullptr;
    WatchTraces traces_;
    TableSaver saver_; // what is saved of them is every reading, though traces_ has not all
    QString folder_, relative_, database_, problem_, liveRun_, lastLiveRun_, openRun_, openStop_, openWaits_, elsewhere_, preferredRun_;
    qint64 preferredSession_ = 0;
    // The run shown, or every run, was chosen (selectRun, selectAllRuns, open, a saved choice), and
    // not come to by following the recorder.
    bool picked_ = false;
    // The values of a saved choice just taken up, until TelemetryHistoryTraces has seen them.
    std::optional<QStringList> restored_;
    // The values known: the newest sessions' (the first read), those of the sessions read by
    // themselves (recent_, the oldest first, a few), and single ones: a value laid over
    // another run, and with every run shown the parts_ of what is plotted.
    QVector<HistorySeries> catalog_;
    QSet<QString> known_, asked_, parts_;
    // Of the run shown, and of the one asked for last: the paths, and the newest session there was then.
    struct Ever {
        QString run;
        qint64 session = 0;
        bool out = false, failed = false; // still being read; not to be had until the file's runs are read again
        QVector<HistorySeries> values;
    };
    std::vector<Ever> ever_;
    QString failed_; // the session whose values problem_ speaks of
    QSet<QString> partsIn_; // the sessions there were when the parts_ were looked up
    // The newest reading each of those sessions, and of the known_ ones, had at that time.
    QHash<QString, qint64> through_;
    QStringList recent_;
    static constexpr int recentSessions = 3;
    bool whole_ = true;       // the first read had every session's values
    // A bound of the reader left something out for good: of the runs, of a value's parts.
    bool cut_ = false, partsCut_ = false;
    bool settleWanted_ = false, keepWanted_ = false;
    quint64 partsTicket_ = 0;
    std::vector<RunRow> runs_;
    QHash<QString, int> rowOf_; // by key
    int slots_ = 0;
    QVariantList met_, beside_, besideCache_; // as the host said them, and the list of them
    QString besideNote_, besideNoteCache_;
    bool ofSeveral_ = false;
    QVariantList runsCache_, valuesCache_;
    QVariantMap allRunsCache_;
    QVariantList savings_;
    std::optional<HistoryTable> viewTable_; // what was in view when they were counted
    HistoryTable savedTable_;               // the one wanted last
    quint64 savingsTicket_ = 0;
    int runIndex_ = -1;
    int shownRunIndex_ = -1; // the runIndex_ runsChanged last announced
    bool catalogLimited_ = false, emptyView_ = false, fromStart_ = true;
    // Shown part by part, a session each: every run, or the run only_ alone (wholeRuns_).
    bool byParts_ = false, shownAllRuns_ = false, joinQueued_ = false;
    bool wholeRuns_ = false, programWords_ = false;
    QString only_;
    std::vector<int> firstRows_; // wholeRuns_: the row of each run's newest session, runs()'s order
    QSet<QString> joins_;
    quint64 generation_ = 0, curveGeneration_ = 0, catalogTicket_ = 0;
    quint64 catalogOut_ = 0; // the catalogue on its way, 0 when none is
    int inFlight_ = 0, tailsOut_ = 0;
    quint64 followEpoch_ = 0; // moved with every reset of tailsOut_
    bool followAgain_ = false; // the run ended while a follow was out: once more, for its last readings
    std::map<QString, Curve> curves_;
    std::map<QString, Overlay> overlays_;
    QTimer followTimer_, rangeTimer_, catalogTimer_;
    QPointer<QObject> view_;
    QStringList preferred_;
    // A restore waiting for the file's catalogue.
    struct Pending {
        QString runId;
        qint64 session = 0;
        QStringList paths;
        QVariantMap curves;
        bool showPoints = false, allRuns = false;
        // Version 1 to 3: series by Field id, with a look each.
        struct Old { qint64 field = 0; QString color; double multiplier = 1, offset = 0; };
        std::vector<Old> fields;
    };
    std::optional<Pending> pending_;
    bool switching_ = false;
    unsigned told_ = 0;
};
} // namespace telemetry::ux
#endif
