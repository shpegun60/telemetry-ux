// Ordered, bounded presentation over one borrowed Session execution source. MIT.
#pragma once
#include "DynamicModels.hpp"
#include <Telemetry/UX/Status.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <QtCore/QAbstractListModel>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace telemetry::ux {
struct OwnSchema;
struct BatchRow {
	client::Operation operation = client::Operation::FieldRead;
	quint32 id = 0, session = 0, requestType = 0, responseType = 0;
	unsigned responseBytes = 0;
	QString name, status = QStringLiteral("Draft");
	QByteArray request, response;
	QVariantMap result;
	bool hasValue = false, historical = false;
	// Who the row is to the history (UR-1): given when the Batch takes it,
	// kept through Execute, the same when Undo puts the row back.
	quint64 uid = 0;
	// The request as Execute last sent it (BA-4a): a value that differs is
	// not yet sent, and a result from then is stale. Null before any run.
	QByteArray sent;
	// What the run ended with for an item it checked no result of: "Unknown"
	// (it left, and may have run) or "NotSent" (it certainly never left).
	client::Status lost = client::Status::Ok;
	// Its value was read, and something other than this run changed the
	// device since: kept, and shown old.
	bool old = false;
	// The value a read brought, for its row: "230.4" and "V", or a
	// structure's summary. rounded: as it is drawn, with as many digits after the
	// point as the device says; empty where that is shown.
	QString shown, unit, rounded;
	// The request's values in one line, "value=2 factor=0.1", and when the
	// item last ran, "14:02:11".
	QString line, at;
	// What a write's request started from when it was made: "read" (the
	// value last read), "zero" (the type's initial values) or "" (unknown).
	QString startsFrom;
	// That start itself (DE-3): until the first run a value that differs from
	// it is one the operator set, and is marked. Null where nothing tells.
	QByteArray start;
	// What an item of an earlier connection is shown from (DE-5), the session
	// having taken its own away: the endpoint's facts as Details says them,
	// the device's schema in this program's memory (the Batch sets it when it
	// takes the row), and the bytes its last run brought.
	QVariantMap info;
	std::shared_ptr<const OwnSchema> schema;
	QByteArray answer;
	bool operator==(const BatchRow&) const = default;
};

class BatchListModel final : public QAbstractListModel {
	Q_OBJECT
public:
	enum Role {
		NameRole = Qt::UserRole + 1,
		OperationRole,
		EndpointIdRole,
		StatusRole,
		HasValueRole,
		HistoricalRole,
		ResultRole,
		// BA-4a: the values in one line; whether they changed since the run;
		// when it ran; the item's uid.
		LineRole,
		ChangedRole,
		AtRole,
		UidRole,
		// Whether the item's outcome is a failure: a refusal, or no checked
		// outcome after a run (BA-4c).
		FailedRole,
		// The Outcome column's words: "–" before a run, "Read", "Written",
		// "Executed", "Done", "Accepted, not confirmed", "Refused", "Failed",
		// "Unknown", "Not sent", "Cancelled", with ", changed since" when the values changed
		// after it. A failed item changed since says "Changed" alone.
		OutcomeRole,
		// BA-5: the transfer the item goes in, from 1 (the list's section),
		// and whether a stop left it unsent.
		TransferRole,
		NotSentRole,
		// Why, in one sentence: "Refused at 12:18:08: <why>.", "Unknown at
		// 12:18:08: <why>.", "Not sent: <why>.", or what "Changed" was before,
		// "Refused at 12:18:08; its values changed since."; else empty.
		OutcomeTipRole,
		// Sent, and no checked result: a warning, not a failure.
		UnknownRole,
		// Held, and the device may have changed since.
		OldRole,
		// The value a read brought and its unit, empty for anything else.
		ValueRole,
		ValueUnitRole,
		// The value as it is drawn, with as many digits after the point as the
		// device says; empty where that is the value. May still change.
		RoundedRole
	};
	Q_ENUM(Role)
	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role) const override;
	QHash<int, QByteArray> roleNames() const override;
	bool changing() const noexcept;
	const std::vector<BatchRow>& rows() const noexcept;
	// The rows as they are now, told by what differs, each row known by its uid:
	// added, taken out, one moved, or changed in place. Never a reset, which would
	// have every view make all of its rows again for one that was added.
	void replace(std::vector<BatchRow> rows);
	// One row changed in place: its roles say so, the list is not reset.
	void update(int row, BatchRow value);
	void setValueGuard(std::function<bool()> guard);
	// Each row's transfer, from 1 (BA-5); the rows whose transfer moved say so.
	void setTransfers(std::vector<int> transfers);

private:
	std::vector<BatchRow> rows_;
	std::vector<int> transfers_;
	bool changing_ = false;
	std::function<bool()> valueGuard_;
};

// One transfer of a Batch (BA-5): the rows [first, first + count), why it
// ends where it does, and how it went. A Batch longer than the device takes
// in one transfer runs as consecutive transfers in list order.
struct BatchTransfer {
	// Where it ends: at the last item; before the item that would pass the
	// device's item, request-byte or reply-byte limit; or before the item a
	// run was executed from.
	enum class End { Last, Items, Request, Reply, Resume };
	enum class State { Draft, Waiting, Sending, Done, Stopped, NotSent };
	int first = 0, count = 0;
	End end = End::Last;
	State state = State::Draft;
	// When its reply came, ms since the epoch; 0 before.
	qint64 at = 0;
	bool operator==(const BatchTransfer&) const = default;
};

struct BatchCompletion {
	struct Row {
		quint32 id = 0;
		client::Operation operation = client::Operation::FieldRead;
		QVariantMap result;
		QByteArray payload;
		bool hasValue = false;
	};

	client::Status status = client::Status::Ok;
	QString valueStatus = QStringLiteral("NoValue");
	bool succeeded = false;
	int count = 0;
	std::array<Row, 32> rows{};
	// When the reply came, ms since the epoch; 0 says "when it was polled".
	qint64 at = 0;
};

// The completion slot contains owned bytes/facts only. The native callback
// writes it without calling a QObject or emitting a model notification.
struct BatchSource {
	struct Limits {
		unsigned items = 0, requestBytes = 0, replyBytes = 0;
	};

	struct Request {
		client::Operation operation;
		quint32 id;
		client::Input payload;
	};

	using Completion = std::shared_ptr<std::optional<BatchCompletion>>;
	std::shared_ptr<void> storage;
	std::function<bool()> current, busy;
	std::function<quint32()> session;
	std::function<runtime::RuntimeSchema()> schema;
	std::function<std::optional<Limits>()> capability;
	std::function<client::Submission(std::span<const Request>, Completion)> submit;
};

class DynamicBatch final {
public:
	DynamicBatch();
	~DynamicBatch();
	void setNotify(std::function<void()> notify, std::function<bool()> blocked,
	               std::function<bool()> allowed, std::function<void()> finished);
	void setSource(BatchSource source);
	void retire();
	void invalidateValues();
	void poll();
	bool supported() const;
	// The current device's schema, as the source has it; invalid otherwise.
	runtime::RuntimeSchema schema() const;
	bool pending() const;
	bool active() const;
	bool canAdd(const BatchRow& row) const;
	bool add(BatchRow row);
	// Why rows could not be added, the first thing to fix first (BA-1):
	// Previous when the Batch still holds items of an earlier connection.
	// canAdd(row) is refusal of that row alone being None.
	enum class Refusal { None, Busy, Session, Previous, Permission, Items, Bytes };
	[[nodiscard]] Refusal refusal(std::span<const BatchRow> rows) const;
	// All of rows after the others, in order, as one change; none if any is refused.
	bool add(std::vector<BatchRow> rows);
	// The most items a Batch holds (BA-5): it runs as as many transfers as
	// its items need.
	static constexpr int mostItems = 1024;
	// mostItems when this device has a Batch; 0 when it has none.
	[[nodiscard]] int itemLimit() const;
	// What one transfer takes on this device: its batch.bin capability within
	// what one request of this library carries (32 items, 4,096 request bytes,
	// 65,536 reply bytes); none when it has no Batch.
	[[nodiscard]] std::optional<BatchSource::Limits> transferLimits() const;
	// The Batch's transfers as shown (BA-5): the last run's while the list is
	// as it ran - its states and reply times - else as Execute would make them
	// now, each Draft. Empty for an empty Batch or a device with none.
	[[nodiscard]] std::vector<BatchTransfer> transfers() const;
	// The row a stopped run would go on from ("Execute from item 40"); -1
	// when none, and once the list changes.
	[[nodiscard]] int resumeFrom() const;
	// What executing from this item would send again that may have run, in
	// words that end in the question to ask first; empty when nothing would be:
	// items the device checked done ("Items 41-45 already ran; executing from
	// item 40 runs them again.") and items whose outcome is unknown, the reply
	// lost or late ("Items 33-64 may already have run on the device. Send them
	// again?"). Items never sent do not count. asking: with the question at the end; else why alone.
	[[nodiscard]] QString repeatWords(int from, bool asking = true) const;
	// What changes the device from that item on, or in all with -1: each its category and its path.
	// unasked: without those that repeatWords() names.
	[[nodiscard]] QList<std::pair<int, QString>> changesFrom(int from, bool unasked) const;
	bool remove(int row);
	// The items with these uids out as one step, in words ("Remove 3
	// Commands and 1 Service from the Batch": a mixed drop's "Keep only the
	// reads", DD-2). false when none is held.
	bool removeMany(const QList<quint64>& uids, const QString& words);
	bool move(int row, int delta);
	// The item at row to place to, the others closing up (a drag, BA-4c): one
	// step, merged with the item's other moves as move() is.
	bool moveTo(int row, int to);
	// A copy of the item at row right below it (BA-7): its path, Read or
	// Write and the request it holds, not yet run, selected; one step
	// ("Duplicate device/Config in the Batch"). Refused as add() refuses.
	bool duplicate(int row);
	// Why duplicate(row) would be refused; None when it would not.
	[[nodiscard]] Refusal duplicateRefusal(int row) const;
	bool clear();
	// Where the Batch's changes go as steps (UR-1): add, remove, move and
	// Clear, as "batch.items" by uid with each row's place and the row itself
	// ("Add device.Voltage to the Batch", "Move device.Voltage to item 2 in
	// the Batch", "Clear the Batch"). Moves of one item within two seconds
	// merge. Execute is never a step. Null records nothing. A step puts its
	// rows back whatever the connection: rows of an earlier one come back as
	// historical rows, as a reconnect leaves them.
	void setHistory(UndoHistory* history);
	[[nodiscard]] UndoHistory* history() const;
	// The serial of the step the last change recorded; 0 when it recorded none.
	[[nodiscard]] int lastSerial() const;
	bool select(int row);
	// The selected item as Details shows it (BA-4a): its request's values
	// (a Command's, a Service's, a write's), editable while it may change, or
	// the value its read returned; responses() a Service's response.
	ValueModel* values() const;
	[[nodiscard]] const BatchRow* selectedRow() const;
	// The selected item's values take text now: not while the Batch runs,
	// never for an item of an earlier connection.
	[[nodiscard]] bool canEdit() const;
	// Puts a value's text into the selected item's request, live: one step
	// "Set factor of item 3" per value until the cell is left (closeValue).
	bool setScalarText(const QModelIndex& index, const QString& text);
	void closeValue();
	// VL-3 R2: the selected item's values at or under row (a value path, ""
	// for all) that declare a default, as EndpointDetails::defaultsUnder()
	// answers - known false and differing 0 while the item takes no text - and
	// every one that differs put back to its default as one step, "Reset 2
	// values of item 3 to their defaults"; the count put back.
	[[nodiscard]] QVariantMap defaultsUnder(const QString& row) const;
	int resetDefaultsUnder(const QString& row);
	// That step taken back, as undo() does, while it is the last one; how many
	// values. May still change.
	int takeBackDefaults();
	// A row's request bytes, checked against its type; the line follows and
	// the result and what was sent stay. Refused while the Batch runs, for an
	// item of an earlier connection and for bytes of another shape.
	bool setRequest(int row, const QByteArray& bytes);
	// A row made another operation of the same endpoint (Read | Write), as
	// one step in words ("Make item 2 a write"); its uid stays.
	bool replace(int row, BatchRow value, const QString& words);
	// "value=2 factor=0.1", "3", "{Gain 1, …}": a request's values in one line;
	// scalarsOnly leaves out a struct's or array's members, which the "+"
	// row's form cannot carry (WL-10b's copy).
	[[nodiscard]] static QString lineOf(const runtime::RuntimeSchema& schema, TypeId type, const QByteArray& bytes,
	                                    bool scalarsOnly = false);
	// Execute from row on (0: the whole Batch): its items in transfers made
	// afresh, one after another; a transfer with an item not done stops the
	// run before the next one, whose items are said not sent (BA-5).
	bool canExecute(int from = 0) const;
	bool execute(int from = 0);
	int count() const;
	int selection() const;
	// The status line, never empty (Details layout §8): "Add Fields,
	// Commands and Services; …" for an empty Batch, "Not executed yet" -
	// naming what acts until a run, "Not executed yet · 29 items · runs 4
	// Commands · calls 1 Service" (DD-2) -
	// "Sending 3 items in one request…", "Executed 14:02:11 · 3 of 3 done",
	// "Executed 14:02:11 · 2 of 3 done · item 3 refused its arguments", or
	// why a run failed as a whole, in words (BA-4c). With two transfers or
	// more (BA-5): "Sending transfer 2 of 3…", "Executed 14:02:11 in 3
	// transfers over 27 ms · 70 of 70 done · values from different transfers
	// are up to 21 ms apart", "Stopped after transfer 2 of 3: item 40,
	// device/Config, refused its value · items 65-70 not sent"; before a run
	// it ends "· values from different transfers are read at different
	// moments".
	QString status() const;
	// Why an item that ran was not done, in words: whether the device did not
	// take it; the reason from the one status table (the item pane's words);
	// the status line's after "item 3 " ("was refused: ...", "failed on the
	// device"); and the Outcome column's ("Refused", "Failed").
	struct Why {
		// The device did not take it (else it ran and failed, or was never answered).
		bool refused = false;
		QString words, sentence, outcome;
	};
	[[nodiscard]] static Why why(const BatchRow& row);
	// Whether an item that ran was not done: a refusal, an unreadable value,
	// no checked outcome (the Outcome column's failure).
	[[nodiscard]] static bool itemFailed(const BatchRow& row);
	[[nodiscard]] static bool itemUnknown(const BatchRow& row);
	// The status line asks for attention: a run that failed as a whole, or an
	// item that was not done.
	bool attention() const;
	// The run for the Log. While it goes: None and "sending 6 items…". Then how it went as a whole, no better
	// than its worst item, "5 of 6 done · 1 refused", and each of its items with what became of it. changes:
	// it holds something besides reads, which write no line.
	struct Told {
		Outcome outcome = Outcome::None;
		QString text;
		QStringList items;
		bool changes = false;
		// What it sent besides reads, as DynamicConfiguratorProvider::operationOutcome() tells it.
		QVariantList sent;
	};
	[[nodiscard]] Told told() const;
	QString responseEndpoint() const;
	BatchListModel* model() const;
	ValueModel* responses() const;

private:
	struct Impl;
	std::shared_ptr<Impl> d;
};
} // namespace telemetry::ux

Q_DECLARE_METATYPE(telemetry::ux::BatchRow)
