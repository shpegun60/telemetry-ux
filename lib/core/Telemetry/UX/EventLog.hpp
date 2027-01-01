/*
 * @file EventLog.hpp
 * @brief The window's Log and Problems: what happened, and what is wrong now.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Two typed models, as an IDE keeps its output and its diagnostics apart -
 * no topic bus between them (WINDOW_LAYOUT.md, "The bottom panel"):
 * - LogModel: every event, newest first, at most `capacity`; Copy and Save as
 *   write it as text.
 * - ProblemsModel: what is wrong now, keyed: raise() a problem under a key,
 *   resolve() it when its cause ends, resolveScope() all of one scope (the
 *   device's, on a disconnect). A new problem writes one Log line; the same
 *   raised again changes its words and writes none.
 * Each source of problems has one adapter (SessionProblems for the
 * connection), so nothing is reported twice. The window's thread only, but for
 * LogModel::post().
 *
 * A line says what happened, to what (LG-1, the designer's §7): record()
 * takes an event with its target - the kind glyph's name, the path, what
 * follows the path ("= 2", "(2, 3) → 6") - and its outcome in words, its
 * severity from the outcome (a Telemetry.Outcome: Done, Unknown, Refused...),
 * never from the words. One line per operation: a pending event (None) shows only
 * once the operation has run progressThresholdMs, and its outcome then takes
 * that line's place; a later word on the same operation (what a refused
 * Field holds) does too. A grouped event holds its list (items), which the
 * current row opens: 20 lines, then "and 12 more".
 *
 * A program of one's own has both ready, as its session's log
 * (Telemetry/TelemetryLog.hpp).
 */
#ifndef TELEMETRY_UX_EVENT_LOG_HPP
#define TELEMETRY_UX_EVENT_LOG_HPP
#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QDateTime>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtCore/QSortFilterProxyModel>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <QtCore/QVariantMap>
#include <Telemetry/UX/Status.hpp>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace telemetry::ux {

// How bad: an event in the Log, a problem in Problems. In QML the same are
// Telemetry.Info, Telemetry.Warning and Telemetry.Error.
class Severity {
	Q_GADGET
public:
	enum Value { Info = 0, Warning = 1, Error = 2 };
	Q_ENUM(Value)
};

// An event as C++ gives it to LogModel::post(); LogModel::record() says what
// each is. May still change. Name those that there are, log.post({.source = "Pump", .text = "started"}):
// the others are as they stand here, and no compiler has a word about them.
struct LogEvent {
	int severity = Severity::Info;
	// Decides the severity where there is one.
	std::optional<Outcome> result = {};
	QString source = {}, text = {}, kind = {}, path = {}, values = {}, key = {};
	QStringList items = {};
	// One of several that may follow each other quickly, a slider's writes: it joins the
	// line of the one before - the same source and path, the same words, less than
	// joinedWithinMs ago, and nothing but such lines since. That line then says how many and when the
	// last was. A refusal, a `result`, has a line of its own always.
	bool join = false;
	// When it happened; now, when it is not said.
	QDateTime time = {};
};

class LogModel : public QAbstractListModel {
	Q_OBJECT
	Q_PROPERTY(int count READ count NOTIFY countChanged)
	Q_PROPERTY(int errorCount READ errorCount NOTIFY countChanged)
	Q_PROPERTY(int capacity READ capacity CONSTANT)
	// What clear() took away and undoClear() brings back, and when it did: "14:20".
	// May still change.
	Q_PROPERTY(int clearedCount READ clearedCount NOTIFY clearedChanged)
	Q_PROPERTY(QString clearedText READ clearedText NOTIFY clearedChanged)
	// Older events have left: the log was full. May still change.
	Q_PROPERTY(bool dropped READ dropped NOTIFY countChanged)
	// The newest event, as added() tells one; empty while there is none. May still change.
	Q_PROPERTY(QVariantMap last READ last NOTIFY lastChanged)
	// Whose log it is, for the first line and the name of a file: the device's name.
	// May still change.
	Q_PROPERTY(QString device READ device WRITE setDevice NOTIFY deviceChanged)
public:
	enum Role {
		SeverityRole = Qt::UserRole + 1, // Severity::Value
		SourceRole,                      // "Connection", "Command", "Transfers"
		TimeRole,                        // QDateTime
		TimeTextRole,                    // "14:02:07"
		TextRole,                        // the words: the whole event, or an operation's outcome
		ProblemRole,                     // Warning or Error: what the old Log called a problem
		KindRole,   // the kind glyph before the path ("value", "struct", "array", "command", "service"), or empty
		PathRole,   // the target's path ("control/Reset", "device/Config.Gain"), or empty
		ValuesRole, // what follows the path: "= 2", "(2, 3) → 6", or empty
		DetailRole, // a grouped event's list as the current row opens it, or empty
		LineRole,   // path, values and words as one line: what the row says aloud
		// The event's own number, larger than any before it and the same for its life,
		// while its row changes. May still change.
		NumberRole
	};
	Q_ENUM(Role)

	// The most entries kept; the oldest leave first.
	static constexpr int maxEntries = 2000;
	// How long an operation runs before the Log says it is under way (the
	// design's §7, the qt-ui-design skill's §1.1): one constant for every
	// source, the providers included.
	static constexpr int progressThresholdMs = 1000;
	// The lines of a grouped event's list the current row shows before
	// "and 12 more".
	static constexpr int detailLines = 20;
	// Of events that join: how long after the last one, and how long after the first a
	// new line begins. May still change.
	static constexpr int joinedWithinMs = 10000, joinedAtMostMs = 60000;

	explicit LogModel(QObject* parent = nullptr);

	int count() const noexcept { return static_cast<int>(entries_.size()); }
	int errorCount() const noexcept { return errors_; }
	static constexpr int capacity() noexcept { return maxEntries; }
	int clearedCount() const noexcept { return static_cast<int>(cleared_.size()); }
	QString clearedText() const;
	bool dropped() const noexcept { return dropped_; }
	QVariantMap last() const;
	QString device() const { return device_; }
	void setDevice(const QString& name);

	// An event, now; it becomes row 0.
	Q_INVOKABLE void append(int severity, const QString& source, const QString& text);
	// An event with its target (LG-1): {severity or result, source, kind,
	// path, values, text, items, key, join}. result, a Telemetry.Outcome when
	// given, decides the severity: None (pending) and Done are Info, Accepted,
	// Unknown (not confirmed) and Differs a Warning, Refused an Error; a value
	// that is not an Outcome is no result. key names one
	// operation: a pending event under a key waits progressThresholdMs
	// before it shows, and an outcome under it before then is the only line;
	// under a key already shown, the event takes that line's place, its time
	// kept. items: a grouped event's list. join: LogEvent. Its line's number, 0
	// for one that shows later or never.
	Q_INVOKABLE quint64 record(const QVariantMap& event);
	// The same from any thread, as long as the log lives: its time is this moment's, and it is a
	// row at the next turn of the window's thread, all that came until then at once, in their
	// order. What is recorded or appended meanwhile comes after it. May still change.
	void post(LogEvent event);
	static LogEvent eventOf(const QVariantMap& event);
	// The events leave the view and are kept, until the next clear() or until they and the
	// new ones are more than capacity: undoClear() puts them back under what came since.
	Q_INVOKABLE void clear();
	// May still change.
	Q_INVOKABLE void undoClear();
	// The newest event's line, or empty.
	Q_INVOKABLE QString newest() const;
	// The whole log, or these of its rows - no rows, no text - oldest first, one a line:
	// "2026-12-26 14:02:07  Error  Connection  The device stopped answering." - what
	// Copy puts on the clipboard. An operation's line is
	// its target and its outcome, "control/Reset  executed"; a grouped
	// event's list follows it, every item, each on a line of its own.
	Q_INVOKABLE QString text() const;
	Q_INVOKABLE QString text(const QVariantList& rows) const;
	// The same under a first line that says whose log it is, when it was saved, how many
	// events are in it and what they were chosen by: "Log of Thermostat, saved 2026-12-26
	// 14:20. 4 of 15 events, warnings and errors." May still change.
	Q_INVOKABLE QString fileText() const;
	Q_INVOKABLE QString fileText(const QVariantList& rows, const QString& chosenBy) const;
	// What a file of it is called: "Thermostat log 2026-12-26 1420.txt"; a title takes the place of
	// the first two words. May still change.
	Q_INVOKABLE QString fileName(const QString& title = {}) const;
	// Writes text() to a local file, whole or not at all; empty when written,
	// else why not, in words. A file dialog's "file:" URL names one too.
	Q_INVOKABLE QString saveTo(const QString& localFile) const;
	Q_INVOKABLE QString saveTo(const QString& localFile, const QVariantList& rows) const;
	// Saves an already captured export. Capture text() before opening a save
	// dialog: row numbers move when new events arrive or the oldest leave.
	Q_INVOKABLE QString saveText(const QString& localFile, const QString& capturedText) const;
	// The row of an event by its number, -1 for one that has left; and the newest error
	// after an event, as last tells one, with how many came after it: `newer`. Empty for
	// none. May still change.
	Q_INVOKABLE int rowOf(quint64 number) const;
	Q_INVOKABLE QVariantMap errorAfter(quint64 number) const;

	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QHash<int, QByteArray> roleNames() const override;

	// "Error", "Warning", "Info" - the words the Log and its text use.
	static QString severityWord(int severity);
	// The severity of an outcome (see record); -1 for a value that is no Outcome.
	static int severityOf(const QVariant& result);
	// A list as a row opens it: its first detailLines items, one a line,
	// then "and 12 more".
	static QString detailText(const QStringList& items);
	// path, values and words as one line: "device/Config.Gain = 2  written";
	// the words alone without a path.
	static QString lineText(const QString& path, const QString& values, const QString& text);

Q_SIGNALS:
	void countChanged();
	// One line added. text is its line (lineText). A line that is there and changes - an
	// operation that ends, a write that joins - is told by added() alone.
	void appended(int severity, const QString& source, const QString& text);
	// Once for every event, an operation when its outcome is known: {number, time, timeText,
	// severity, source, kind, path, values, text, detail, line}, as the roles. May still change.
	void added(const QVariantMap& line);
	// These three may still change.
	void clearedChanged();
	void lastChanged();
	void deviceChanged();

private:
	friend class LogFilterModel;
	struct Entry {
		int severity = Severity::Info;
		QString source, text, kind, path, values, key;
		QStringList items;
		QDateTime time, last;
		int times = 1;
		quint64 number = 0;
		// Under way; and one of those that others may join.
		bool pending = false, joins = false;
	};
	// Of the newest lines, those looked through for one to join.
	static constexpr int joinedAcross = 40;
	static Entry entryOf(LogEvent event);
	quint64 take(std::vector<LogEvent> events);
	void takePosted();
	std::vector<LogEvent> posted() const;
	quint64 insert(std::vector<Entry> fresh);
	void trimCleared(std::size_t coming);
	void showHeld();
	void waitForHeld();
	static QString words(const Entry& entry);
	static QVariantMap mapOf(const Entry& entry);
	static QString line(const Entry& entry);
	static QString textOf(const Entry& entry);
	QString heading(const QString& what) const;

	std::deque<Entry> entries_; // newest first
	// Of the lines there are, those of an operation, by its key.
	QHash<QString, quint64> keyed_;
	std::deque<Entry> cleared_;
	QDateTime clearedAt_;
	QString device_;
	int errors_ = 0;
	bool dropped_ = false, clearedDropped_ = false;
	quint64 lastNumber_ = 0;
	// Operations under way and not yet shown, by key: each shows once it has
	// run progressThresholdMs, unless its outcome came first.
	struct Held {
		Entry entry;
		quint64 serial = 0;
	};
	std::map<QString, Held> held_;
	// In the order they began, those that have ended among them; one timer for all.
	struct Due {
		QString key;
		quint64 serial = 0;
		QDeadlineTimer at;
	};
	std::deque<Due> due_;
	QTimer dueTimer_;
	quint64 heldSerial_ = 0;
	mutable std::mutex postedLock_;
	std::vector<LogEvent> posted_;
};

// The Log as a view shows it: words to find and the least severity to show. Every word that was
// typed is in the line, the source or the event's list, in whatever order; one with a colon, "13:12", is
// looked for in the time too. A proxy of LogModel; the rows it maps are the Log's own.
class LogFilterModel : public QSortFilterProxyModel {
	Q_OBJECT
	Q_PROPERTY(QString text READ text WRITE setText NOTIFY filterChanged)
	Q_PROPERTY(int minimumSeverity READ minimumSeverity WRITE setMinimumSeverity NOTIFY filterChanged)
	// The log it shows; one made in QML is given it here. May still change.
	Q_PROPERTY(telemetry::ux::LogModel* log READ log WRITE setLog NOTIFY logChanged)
public:
	explicit LogFilterModel(LogModel* log = nullptr, QObject* parent = nullptr);

	LogModel* log() const;
	void setLog(LogModel* log);
	QString text() const { return text_; }
	void setText(const QString& text);
	int minimumSeverity() const noexcept { return minimumSeverity_; }
	void setMinimumSeverity(int severity);
	// The rows shown, as rows of the Log: what Copy and Save as take.
	Q_INVOKABLE QVariantList sourceRows() const;
	// The row of an event by its number, -1 where the filter hides it or it has left; and the number of a row's.
	// May still change.
	Q_INVOKABLE int rowOf(quint64 number) const;
	Q_INVOKABLE quint64 numberAt(int row) const;
	// The day to stand over a row, "2026-12-25": where the row above is of another one, and over
	// the top row where that is not today's. "" for none. May still change.
	Q_INVOKABLE QString dayOver(int row) const;
	// What came after an event: {count, worst}, worst a severity. May still change.
	Q_INVOKABLE QVariantMap after(quint64 number) const;

Q_SIGNALS:
	void filterChanged();
	// May still change.
	void logChanged();

protected:
	bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
	const LogModel::Entry* entry(int row) const;

	QString text_;
	QStringList words_;
	int minimumSeverity_ = Severity::Info;
};

class ProblemsModel : public QAbstractListModel {
	Q_OBJECT
	Q_PROPERTY(int count READ count NOTIFY countsChanged)
	Q_PROPERTY(int errorCount READ errorCount NOTIFY countsChanged)
	Q_PROPERTY(int warningCount READ warningCount NOTIFY countsChanged)
	// The first of them by its roles' names, for a place with one line; empty for none. And
	// whether any has a list to open, or something to press. May still change.
	Q_PROPERTY(QVariantMap first READ first NOTIFY changed)
	Q_PROPERTY(bool lists READ lists NOTIFY changed)
	Q_PROPERTY(bool offers READ offers NOTIFY changed)
public:
	enum Role {
		KeyRole = Qt::UserRole + 1,
		SeverityRole,  // Severity::Warning or Severity::Error
		SourceRole,
		ScopeRole,     // "device", or empty: what resolveScope() clears
		TextRole,      // the words; a grouped problem's summary
		SinceRole,     // QDateTime, when it was first raised
		SinceTextRole, // "14:02:07"
		DetailRole,    // a grouped problem's list as the current row opens it, or empty
		// What offer() said: the words of the link that mends it, and whether it leads
		// somewhere. May still change.
		FixRole,
		PlaceRole,
		// What offerAlso() said. May still change.
		AlsoRole
	};
	Q_ENUM(Role)

	// A Log to write a new problem to, and its resolution; may be null.
	explicit ProblemsModel(LogModel* log = nullptr, QObject* parent = nullptr);

	int count() const noexcept { return static_cast<int>(problems_.size()); }
	int errorCount() const noexcept;
	int warningCount() const noexcept;
	// The Log it writes to; null for none. May still change.
	LogModel* log() const { return log_; }
	QVariantMap first() const;
	bool lists() const noexcept;
	bool offers() const noexcept;

	// A problem under `key`. New: added - errors before warnings - and one
	// Log line. Raised again: its severity and words change in place, and
	// the Log hears nothing. items: a grouped problem's list, text its one
	// summary line ("8 watched values wait for a device"); the Log's line
	// and the current row hold the list.
	Q_INVOKABLE void raise(const QString& key, int severity, const QString& source, const QString& text,
	                       const QString& scope = {}, const QStringList& items = {});
	// The same, and the Log hears nothing: whoever calls has said there what happened. May
	// still change.
	Q_INVOKABLE void raiseSaid(const QString& key, int severity, const QString& source, const QString& text,
	                           const QString& scope = {}, const QStringList& items = {});
	// What whoever raised it can do about it: the words of a link, "" for none, and whether
	// it has a place to lead to. A view that is pressed calls fix() or goTo(), and
	// fixAsked() or placeAsked() says so to him. Both stay when it is raised again.
	// May still change.
	Q_INVOKABLE void offer(const QString& key, const QString& fixText, bool place = false);
	// A second way beside it, for the open row and its menu: "Put away", "" for none. A view that is pressed calls also(), and alsoAsked() says so. May still change.
	Q_INVOKABLE void offerAlso(const QString& key, const QString& words);
	Q_INVOKABLE void also(const QString& key);
	// The words of that link, "" for none. May still change.
	Q_INVOKABLE QString fixOf(const QString& key) const;
	Q_INVOKABLE void fix(const QString& key);
	Q_INVOKABLE void goTo(const QString& key);
	// Its cause ended: it leaves, and the Log says so once - "Resolved: "
	// and its summary, never its list.
	Q_INVOKABLE void resolve(const QString& key);
	// Its cause ended, and the Log says what changed in words of its own:
	// "All 8 watched values found on Emulated device". severity and items
	// are that line's (a resolution that leaves something behind is a
	// warning with the list of what is left).
	Q_INVOKABLE void resolveWith(const QString& key, const QString& words, int severity = Severity::Info,
	                             const QStringList& items = {});
	// It leaves and the Log hears nothing: whoever calls has said it. May still change.
	Q_INVOKABLE void withdraw(const QString& key);
	// Every problem of a scope at once ("device", on a disconnect).
	Q_INVOKABLE void resolveScope(const QString& scope);
	Q_INVOKABLE bool has(const QString& key) const;
	// The number of the Log's line that said it, 0 for none. May still change.
	Q_INVOKABLE quint64 lineOf(const QString& key) const;
	// The keys raised, those starting with prefix when one is given: what an
	// adapter checks against its own state.
	Q_INVOKABLE QStringList keys(const QString& prefix = {}) const;
	// Rows as the Log writes its own, one a line, in the order shown, all of them when
	// `rows` is empty: "2026-12-26 12:04:31  Error  Transfers  words" - Copy and Copy all. A
	// grouped problem's list follows its line.
	Q_INVOKABLE QString text(const QVariantList& rows = {}) const;

	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
	void countsChanged();
	// Anything of any of them; and what a view was pressed for (offer). These three may still change.
	void changed();
	void fixAsked(const QString& key);
	void placeAsked(const QString& key);
	void alsoAsked(const QString& key);

private:
	struct Problem {
		QString key, source, scope, text;
		QStringList items;
		int severity = Severity::Warning;
		QDateTime since;
		QString fix, also;
		bool place = false;
		quint64 line = 0;
	};
	int rowOf(const QString& key) const;
	void put(const QString& key, int severity, const QString& source, const QString& text, const QString& scope,
	         const QStringList& items, bool told);
	// Removes row; told, the Log hears words (with severity and items), or
	// "Resolved: " and its summary when words are empty.
	bool remove(int row, bool told, const QString& words = {}, int severity = Severity::Info,
	            const QStringList& items = {});

	QPointer<LogModel> log_;
	std::vector<Problem> problems_;
};

} // namespace telemetry::ux
#endif
