// Independent Qt panel over one borrowed native view. Ruslan Kovtun, codexAi. MIT.
#pragma once
#include "DynamicConfiguratorBinding.hpp"
#include <Telemetry/UX/PanelProvider.hpp>
#include <Telemetry/UX/PathCompletion.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <Telemetry/UX/WatchSample.hpp>
#include <Telemetry/UX/WatchFrame.hpp>
#include <QtCore/QAbstractItemModel>
#include <QtCore/QUrl>
#include <memory>

namespace telemetry::ux {
struct WatchlistSource;
struct BatchSource;
class EndpointPreviews;

class DynamicConfiguratorProvider;

// The Batch's selected item as Details shows it (BA-4a): the right pane is an
// EndpointPanel over this, under Details' names. Its values are the item's
// request (a Command's arguments, a Service's request, the value a write
// writes), edited live into the item, or the value its read returned; its
// responses a Service's response. An item of an earlier connection shows
// nothing to edit. Made by the provider (batchItem), on its thread.
class BatchItemDetails final : public EndpointDetails {
	Q_OBJECT
	// The item's number (1-based, 0 for none), its operation (read, write,
	// command, service) and its values in one line. Its path, tables, status
	// line and the rest are the EndpointDetails members; it offers no actions
	// (the Batch's Execute runs the item), so fieldActions and calls are null.
	Q_PROPERTY(int item READ item NOTIFY changed)
	Q_PROPERTY(QString operation READ operation NOTIFY changed)
	Q_PROPERTY(QString line READ line NOTIFY changed)
	// False for an item of an earlier connection.
	Q_PROPERTY(bool historical READ historical NOTIFY changed)
public:
	explicit BatchItemDetails(DynamicConfiguratorProvider* provider);
	int item() const;
	QString operation() const;
	QString line() const;
	bool historical() const;
	// The same, as every panel of Details asks: shown as it was, muted.
	bool retained() const override;
	// The Batch is running.
	bool busy() const override;
	bool connected() const override;
	bool allowMutations() const override;
	void setAllowMutations(bool allowed) override;
	QString selection() const override;
	QVariantMap selectionInfo() const override;
	QAbstractItemModel* values() const override;
	QAbstractItemModel* responses() const override;
	QString serviceResponseEndpoint() const override;
	bool commandSelected() const override;
	bool serviceSelected() const override;
	// The item is its own draft: never a Details draft.
	bool editing() const override { return false; }
	bool switchable() const override;
	// The item's values take text now.
	bool canEdit() const override;
	// The pane's status line, as DynamicConfiguratorProvider::detailsStatus.
	QVariantMap status() const override;
	// A Field item's definition, as Details' provider has it: its row under
	// its group and its members from the schema, for its structure before
	// the Batch has read it. No row while the item is not a Field.
	QAbstractItemModel* definitions() const override;
	QModelIndex definitionRootIndex() const override;
	// What the values start from, under a write's table: "Starts from the
	// last value read." / "Starts at zero; ..."; empty on other items.
	QString valueNote() const override;
	// A value's text into the item, live; false for text that is no value.
	bool setScalarText(const QModelIndex& index, const QString& text) override;
	// A cell was left: the next change of it is a new step.
	void closeValue() override;
	// "read" or "write" for a Field item (Read | Write), as one step; a write
	// starts from the value last read, else from the type's initial value.
	bool setOperation(const QString& operation) override;
	// VL-3 R2, as Details' provider has them: the item's values under row
	// that declare a default, and all that differ put back as one step of the
	// Batch's history; the count put back. Taking them back takes that step.
	QVariantMap defaultsUnder(const QString& row) const override;
	int resetDefaultsUnder(const QString& row) override;
	int takeBackDefaults() override;
	UndoHistory* history() const override;

private:
	DynamicConfiguratorProvider* provider_;
};

// The provider's Modbus map as the ModbusMap facet: every member forwards to
// the provider's method of the same meaning, and changed() is the provider's
// modbusMapChanged() - and its stateChanged() when connected, busy or
// allowMutations moved, or its historyChanged(), passed on. No logic is here.
class ProviderModbusMap final : public ModbusMap {
	Q_OBJECT
public:
	explicit ProviderModbusMap(DynamicConfiguratorProvider* provider);
	bool connected() const override;
	bool busy() const override;
	bool allowMutations() const override;
	void setAllowMutations(bool allowed) override;
	UndoHistory* history() const override;
	QString state() const override;
	QString problem() const override;
	QString summary() const override;
	QString line(const QString& path) const override;
	QStringList facts(const QString& path) const override;
	int values(const QString& scope) const override;
	QString exportName(const QString& format) const override;
	QVariantMap exportTo(const QString& scope, const QUrl& file, const QString& format) const override;

private:
	DynamicConfiguratorProvider* provider_;
	bool connected_ = false, busy_ = false, allowMutations_ = false;
};

class DynamicConfiguratorProvider final : public PanelProvider, public PathCompletionSource {
	Q_OBJECT
	Q_INTERFACES(telemetry::ux::PathCompletionSource)
	// The device's name for the "+" rows' words ("Not on Emulated device");
	// empty says "this device". The host sets it.
	Q_PROPERTY(QString deviceName READ deviceName WRITE setDeviceName NOTIFY stateChanged)
	// What the Batch holds by kind, for the guard before Execute (DD-2):
	// {items, reads, writes, commands, services}.
	// The Device tree - endpoints, selection, reveal - is the `tree` facet (a
	// DeviceTree) and its previews `tree.previews` (PV-2: how often a cycle
	// reads the Fields in view, 1000 to 10000 ms, one value for every tree on
	// this connection); a value's declarations are `declarations` and a
	// drop's plan and effect `drops`. The members below stay for C++.
	// The selected Batch item as Details shows it (a BatchItemDetails).
	// The device's Modbus map (MB-1c; the SDK's doc/ModbusMap.md) is the
	// `modbusMap` facet (a ModbusMap): its state, problem, summary, line,
	// values and export. The members below stay for C++.
	// The status line asks for attention: a run failed, or an item was not done.
	// A Batch longer than one transfer (BA-5). Its transfers as shown, each
	// {index, first, last (items, from 1), count, state ("draft", "waiting",
	// "sending", "done", "stopped", "notSent"), stateText ("–", "sending…",
	// "done 14:02:11.231", "stopped", "not sent"), at ("14:02:11.231" or
	// ""), why (where it ends and why, in words)}; empty with no Batch.
	// What one transfer of this device takes: {items, requestBytes,
	// replyBytes, most (the items a Batch holds, 1,024)}; empty with no Batch.
	// The item a stopped run goes on from (from 1: "Execute from item 40"); 0 when none.
	// The Watchlist - its rows, polling, writing a row, number formats, limits,
	// parameter sets and the Device tree's watch boxes - is the `watch` facet (a
	// WatchValues; UX-4d) and its `formats`, `limits` and `sets`. Their C++
	// methods below stay. `watchlist`, `watchCount`, `watchPaths` and
	// `addWatchPaths` are `watch.rows`, `.count`, `.paths()` and `.addPaths()`;
	// the host API of section 3.6 keeps its QML names.
	// Every watched value's last ten minutes of readings, and which of them
	// the live Plot shows (a WatchTraces, LP-1). It outlives the Watchlist's
	// rows: a value removed keeps its readings.
	// Where the Watchlist's changes go as steps to undo (UR-1): rows added and
	// removed ("watch.rows", by path, with their places and own formats) and
	// number formats chosen ("watch.format"), values' limits
	// ("watch.limits"), the live Plot's curves
	// (watchTraces' "plot.*") and the Batch's items ("batch.items"). A host
	// makes one UndoHistory and gives it; null, the default, records nothing.
	Q_PROPERTY(telemetry::ux::UndoHistory* history READ history WRITE setHistory NOTIFY historyChanged)
	// `connected`, `busy` and `allowMutations` are PanelFacet's: every facet carries them.
	Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
	// The selected endpoint - its path, tables, status line and what it can do -
	// is the `details` facet (an EndpointDetails, with fieldActions and calls
	// under it, UX-4c). Its status line is detailsStatus(): {text, failed,
	// tip}, "Read 12:04:31 - took 9 ms", "Edited, not applied - 2 changes",
	// "Applied 12:05:02 - read back", "Executed 12:05:10 - accepted - took 4
	// ms", "Called 12:05:21 - took 3 ms", "Reading...", "Not called yet", or
	// "Read failed 12:06:07 - <why>" with failed true; empty with nothing
	// selected. The members below stay for C++.
	Q_PROPERTY(QString presentationProblem READ presentationProblem NOTIFY stateChanged)
public:
	explicit DynamicConfiguratorProvider(DynamicConfiguratorBinding* binding = nullptr,
	                                     QObject* parent = nullptr);
	~DynamicConfiguratorProvider() override;
	void setBinding(DynamicConfiguratorBinding* binding);
	QAbstractItemModel* endpoints() const;
	QVariantMap selectionInfo() const;
	QAbstractItemModel* definitions() const;
	QModelIndex definitionRootIndex() const;
	bool previewsSupported() const;
	int previewIntervalMs() const;
	void setPreviewIntervalMs(int ms);
	// Read the Fields in view now, without waiting for the interval.
	void readPreviewsNow();
	bool setPreviewDemand(QObject* view, const QVariantList& indexes);
	void clearPreviewDemand(QObject* view);
	QAbstractItemModel* values() const;
	QAbstractItemModel* responses() const;
	QAbstractItemModel* batchItems() const;
	QObject* batchItem() const;
	bool batchSupported() const;
	bool batchPending() const;
	bool canExecuteBatch() const;
	int batchCount() const;
	int batchSelection() const;
	QString batchStatus() const;
	bool batchAttention() const;
	QVariantList batchTransfers() const;
	QVariantMap batchLimits() const;
	int batchResumeFrom() const;
	bool removeBatch(int row);
	bool moveBatch(int row, int delta);
	// The item at row dragged to place to (BA-4c): one undo step.
	bool moveBatchTo(int row, int to);
	// A copy of the item at row right below it (BA-7): {status, message,
	// serial}; status "ok", or a refusal's ("full", "busy", ...) with its words.
	QVariantMap duplicateBatch(int row);
	// Whether duplicateBatch(row) would be taken, and if not why, in words.
	QVariantMap checkDuplicateBatch(int row) const;
	bool clearBatch();
	bool selectBatch(int row);
	bool executeBatch();
	// The items from row (from 0) to the end, in transfers made afresh: a
	// stopped run's "Execute from item 40", the row menu's "Execute from
	// here" (BA-5). Never a step, as Execute.
	bool executeBatchFrom(int row);
	bool canExecuteBatchFrom(int row) const;
	// What executing from this item sends again that may have run, in words
	// that end in the question to ask first ("Items 33-64 may already have
	// run on the device. Send them again?"); empty when nothing would be.
	QString batchRepeatWords(int row) const;
	// The one question before the Batch is sent from this item on, or whole with -1: { title, text,
	// reason, device, on, goes }, as BatchList::question() has it; empty when nothing is to be asked. executeBatch() and
	// executeBatchFrom() ask nobody. May still change.
	QVariantMap batchQuestion(int row) const;
	// The same of the selected Command or Service, answered by this device in doubt the last time or
	// not at all. Of those without an answer a TelemetrySession keeps account (its log's Problems).
	// May still change.
	QString callRepeatWords() const;
	// The one question before the selected Command or Service is sent: { title, text, reason, device, on, goes }, as
	// CallActions::question() has it; empty when nothing is to be asked. executeCommand() and
	// callService() ask nobody. May still change.
	QVariantMap callQuestion() const;
	// Who keeps the account: words that name every one of these changes (1 a Field, 2 a Command, 3 a
	// Service, and its path) that may have run on this device already, without a question; ""
	// when none has. May still change.
	void setUnanswered(std::function<QString(const QList<std::pair<int, QString>>& changes)> words);
	// Adding to the Batch by name or path (BA-1, WL-10b): a Field is read (a
	// write-only one written), a Command runs and a Service is called, its
	// request at its initial values or at those typed after it in its own
	// form ("control/Scale value=2 factor=3"); "path = value" writes a Field
	// (a value inside one: the Field with it set). A group brings every
	// Field, Command and Service under it, in tree order (DD-2); with
	// changes off its reads come and its Commands and Services are left out,
	// in words. What the "+" row lists is PathCompletion's.
	// checkBatchPath: {status: adds; missing; error; unsupported (no Batch
	// on this device); permission (changes are off); previous (items of an
	// earlier connection held); busy; full; or empty; message (= words); path;
	// operation; item (the place it would take); also (an item that already
	// has it, 0 if none); adds {reads, writes, commands, services}; allow
	// (changes are off: "Allow changes" lifts it)}.
	QVariantMap checkBatchPath(const QString& text) const;
	// Every line, in order, or none, as one step: {status: ok, refused,
	// unsupported, permission, previous, busy or full; added; first (the first
	// new item); items: [{path, operation, what}]; refused: [{line, path,
	// reason}]; message (what was added, or why not, in words); reads,
	// writes, commands, services (added, by kind); calls (the uids of the
	// Commands and Services added); leftOut (left out with changes off, in
	// words); serial (the step's, 0 when none was recorded)}.
	QVariantMap addBatchPaths(const QStringList& lines);
	// How many items addBatchPaths would add for these lines: a Field once
	// however many of its members are named, a group as its Fields.
	int batchItemCount(const QStringList& lines) const;
	// The items of the Batch with these uids out, as one step in words
	// ("Keep only the reads": a mixed drop's Commands and Services, DD-2):
	// {status: ok or refused, removed, serial}.
	QVariantMap removeBatchItems(const QVariantList& uids, const QString& words = {});
	QVariantMap batchKinds() const;
	// Every item in the "+" row's own form, one per item (Ctrl+C, WL-10b):
	// "device/Config", "device/Setpoint = 3", "adc/Config Gain=2 mode=Run (1)",
	// "control/Scale value=2 factor=3" - a Batch pastes into a Batch.
	QStringList batchLines() const;
	QString deviceName() const;
	void setDeviceName(const QString& name);
	// Which device this is, by its identity file: what was typed for one of two of a kind
	// comes back to that one alone. reading: it has not said yet; "" for one that does not
	// say: what was typed before a break stands beside what it holds then, and polling
	// begins by hand. QtConnectionBinding tells it. An identity is of one binding: tell it
	// before setBinding(), each time, or as soon as the device has said it. One told once more
	// with another ID is of the binding to come. A binding nothing was told for has a device
	// that does not say: to go on with the same device over another binding, leave the old one
	// first (setBinding(nullptr)), then tell, then bind. May still change.
	void setDeviceIdentity(const QString& id, const QString& name, bool reading);
	// The same of all that is known of it (deviceHere()); the one above takes the name as the
	// device's own word. May still change.
	void setDeviceIdentity(const DeviceSaid& said);
	// The Plot's "+ Value" (WL-10b): what a typed path would plot, in words,
	// and plotting it, as a drop does - read by the Plot's own reader where
	// the Watchlist does not hold it (RD-1a): {status: adds or refused, words, count, values,
	// colorIndex (the next curve's colour place)}; plotPaths answers as
	// dropOn does. on: another Plot on these readings (WatchTraces::newPlot),
	// null for the provider's own.
	QVariantMap checkPlotPath(const QString& text, const WatchTraces* on = nullptr) const;
	QVariantMap plotPaths(const QStringList& lines, WatchTraces* on = nullptr);
	// PathCompletionSource: what the "+" rows list and say.
	QVector<Endpoint> completionEndpoints() const override;
	QVector<Member> completionMembers(const QString& typed, int limit) const override;
	Note completionNote(int target, const QString& path, int category) const override;
	QVariantMap completionCheck(int target, const QString& text) const override;
	// The same for another Plot's "+ Value": what is on that Plot, and its room.
	Note completionNote(int target, const QString& path, int category, const WatchTraces* on) const;
	QVariantMap completionCheck(int target, const QString& text, const WatchTraces* on) const;
	QAbstractItemModel* watchlist() const;
	// RD-1a: the values the Plots read themselves, as rows (WatchlistModel): the
	// provider's own Plot, and each that has a feed of its own (PlotFeed::forPlot).
	QAbstractItemModel* plotReads() const;
	QObject* watchRows() const;
	QObject* watchTraces() const;
	bool watchReadManySupported() const;

	bool watchRequiresExplicitIndividual() const
	{
		return true;
	}

	bool watchActive() const;
	bool watchPending() const;
	// The Watchlist's own rows alone, without those the Plot reads itself (RD-1a): for who
	// keeps the Watchlist's readings, as a recording does, and has to know when they end.
	bool watchlistActive() const;
	bool watchlistPending() const;
	// Somebody has stopped its reading since it was started last, stopWatch(): true at once, though a
	// last request may still be on its way. One that ended by itself, for the device went or a request
	// ran out of time, was not stopped. May still change.
	bool watchlistStopped() const;
	bool canAddWatch() const;
	int watchCount() const;
	// RD-1a: how many plotted values the Plot reads itself - those the
	// Watchlist does not hold - on the device attached.
	int plotReadCount() const;
	bool watchReadable() const;
	QString watchStatus() const;
	QVariantMap watchPace() const;
	bool watchIndividual() const;
	int watchIntervalMs() const;
	static constexpr int watchIntervalMinimumMs() noexcept { return 0; }
	void setWatchIndividual(bool individual);
	void setWatchIntervalMs(int milliseconds);
	bool watchPushAllowed() const;
	void setWatchPushAllowed(bool allowed);
	bool watchPushOffered() const;
	bool addWatch();
	bool watchCandidate(const QModelIndex& index) const;
	QVariantMap addWatchMany(const QVariantList& sourceIndexes);
	void removeWatch(int row);
	// Stops watching the Watchlist's rows given (a tree node's values) as one
	// step: {status: ok, invalid or refused, changed, serial (the step's, 0
	// when none was recorded)}.
	QVariantMap removeWatchRows(const QVariantList& rows);
	QString watchFormat() const;
	// The Watchlist's format as a project or host sets it: no step.
	void setWatchFormat(const QString& format);
	// The Watchlist's format as the panel's user chooses it (WL-2c): one
	// step, merged with the next choice within two seconds. false for an
	// unknown format.
	bool chooseWatchFormat(const QString& format);
	// Gives rows a format of their own ("original", "dec", "hex"), or "" to
	// follow the Watchlist's, as one step; false, and nothing changed, for an
	// unknown format or a row that is not one.
	bool setWatchRowFormat(const QVariantList& rows, const QString& format);
	// The formats rows have of their own by path, {"device.Config.Gain":
	// "hex"}, as a project saves them; setWatchRowFormats puts them back, for
	// rows watched now and rows added later.
	Q_INVOKABLE QVariantMap watchRowFormats() const;
	QVariantMap watchLimits() const;
	QStringList watchRangeBeyond() const;
	// The Watchlist row of a watched path, or -1 (VL-3 V1's Go to).
	int watchRowOf(const QString& path) const;
	// Gives the values of rows limits, as one step: low and high a number,
	// or null for no bound; both null clears them. {status: ok, unchanged or
	// refused, message (why not, in words), serial}.
	QVariantMap setWatchLimits(const QVariantList& rows, const QVariant& low, const QVariant& high);
	// Saved limits back, as a project puts them: no step. false, and nothing
	// changed, for a map that is not limits.
	Q_INVOKABLE bool restoreWatchLimits(const QVariantMap& limits);
	// A parameter set (S6-A): the values of rows (every row when none is
	// given) that can be written and have been read, as "path = value" lines
	// in no number format - the lines a Batch, the "+" row and a set file
	// read alike - under "#" lines naming the device and the time. {status:
	// ok or refused, saved, skipped (not writable or not read), message}.
	QVariantMap saveWatchSet(const QUrl& file, const QVariantList& rows = {});
	// Reads a set to compare the Watchlist with; blank and "#" lines are
	// skipped, a line with no " = " is counted as ignored. {status: ok or
	// refused, values, ignored, message}.
	QVariantMap loadWatchSet(const QUrl& file);
	void clearWatchSet();
	QVariantMap watchSet() const;
	QString watchSetName() const;
	// How the value in row compares with the set: {saved (the set's value,
	// absent when it has none), current (as a write takes it), differs};
	// empty without a set.
	QVariantMap watchSetEntry(int row) const;
	// The set's paths the Watchlist does not watch, in the file's order.
	QStringList watchSetMissing() const;
	// Why the saved values of those rows that differ cannot be Batch steps, in
	// words, or empty, as watchDefaultsRefusal. May still change.
	QString watchSetRefusal(const QVariantList& rows) const;
	// Whether any watched value is shown other than as Original: the
	// Watchlist's format, or a row's own that is not Original.
	bool watchFormatsDiffer() const;
	int watchOwnFormatCount() const;
	// Every value back to Original (WL-3b): the Watchlist's format and every
	// format of a row's own, those kept for paths not watched now too, as one
	// step. {status: ok, unchanged (nothing to reset) or refused, rows: the
	// watched rows that were shown in a format of their own, as
	// watchOwnFormatCount counts them, serial}.
	QVariantMap resetWatchFormats();
	// The Watchlist's "+" row (WL-4b, WL-10b). What a typed path would add,
	// in words for the line under it: {status: "adds", "watched",
	// "missing", "error" or "empty", message (= words), adds, already, row
	// (a watched value's row, or -1)}. A group adds every value under it.
	// What the row lists is PathCompletion's.
	QVariantMap checkWatchPath(const QString& text) const;
	// Adds what each line names - a path ("device.Config.Gain", or a struct or
	// array for all its values) or a line copied from the Watchlist
	// ("path = value", "path<Tab>value") - as one step: {status: ok, capacity
	// or refused, added, already, missing: [paths], refused: [{path, reason}],
	// serial}.
	QVariantMap addWatchPaths(const QStringList& lines);
	// Drag and drop with nested groups (the designer's section 16). items are
	// the rows picked in the Device tree, [{kind, path}], kind "group",
	// "field", "member", "element", "command" or "service"; target is
	// "watchlist", "plot" or "batch". A group gives everything under it at any
	// depth; a row under a picked group or Field counts once; tree order.
	// The Watchlist and the Plot take values and leave Commands and Services
	// out; the Batch takes one item per Field, and a Command or a Service only
	// when it was picked by itself. All or nothing: no part of a drop that
	// does not fit is added.
	// dropPlan says what a drop would do, for the target's frame while it is
	// dragged over: {status: ok, held (everything watched already), refused
	// or empty; count (values, or Batch items); already; joins (values new
	// to the Watchlist, for the Plot); words ("Drop to add 312 values from
	// power · 6 already watched"); refusal (why not, in words); leftOut
	// ("3 Commands and 1 Service"); from; lines; values (the Plot's)}.
	// The `drops` facet's plan() and drop() are the QML names. on: the Plot
	// that "plot" is, another on these readings; null for the provider's own.
	QVariantMap dropPlan(const QVariantList& items, const QString& target, const WatchTraces* on = nullptr) const;
	// Does it as one step - a drop on the Plot plots its values, and the Plot
	// reads those the Watchlist does not: the plan with {added, serial,
	// message ("Added 312 values from power · 3 Commands and 1 Service are
	// not values"), rows (held: the Watchlist rows already holding it)}.
	QVariantMap dropOn(const QVariantList& items, const QString& target, WatchTraces* on = nullptr);
	// A saved Watchlist back in its order (WL-4c): every row this device has,
	// and the rest as rows that say they are not on it, found again on a
	// device that has them. A restore, never a step. {status, added, missing:
	// [positions of the rows not on this device]}.
	Q_INVOKABLE QVariantMap restoreWatchBindings(const QVariantList& bindings);
	Q_INVOKABLE bool setWatchRowFormats(const QVariantMap& formats);
	// While a row's value is typed (WL-3b): {preview: "= 0x40000000" - the
	// other form of what Enter would write, hex for a number and the value for
	// hex - or error: why it can't be, the type's range for a number past it}.
	// Both empty before the row's first reading, for an enum and for nothing typed.
	QVariantMap watchEditPreview(int row, const QString& text) const;
	// The text typed into a row moved by the step its device declares (VL-2),
	// in the row's own format (hex stays hex), held to the range; empty when
	// it declares none or the text is not a number of the row's type yet.
	QString watchEditStep(int row, const QString& text, int direction) const;
	// A text about to be written to a row - typed, saved or a default - held
	// to its device's range (VL-3b): the refusal ("Enter a whole number from
	// 100 to 10000 Hz."), or empty when the device takes it or declares none.
	QString watchRangeRefusal(int row, const QString& text) const;
	// The values under a row of Details (its path as PathRole holds it, "" the
	// root) whose device declares a default, as EndpointDetails::defaultsUnder()
	// answers (VL-3e R2).
	QVariantMap defaultsUnder(const QString& row) const;
	// Each of them that differs set to its default, as a typed value is set:
	// into the draft or the request, nothing sent, told once. Returns how many
	// were set.
	int resetDefaultsUnder(const QString& row);
	// What that replaced, put back until the next change; how many values. May
	// still change.
	int takeBackDefaults();
	// What was typed before the break (detailsStatus().typedBefore) put in as if typed now;
	// nothing is sent. May still change.
	bool useTyped();
	// It is left out (detailsStatus().typedWaits): the Log has it, and a call is as it starts.
	// May still change.
	bool dropTyped();
	// The answer to detailsOvertaken(), there and then: somebody types in the cell of this row (its path),
	// and text stands in it; none where nothing is typed, or what is no value. May still change.
	void stayOpen(const QString& row = {}, const QString& text = {});
	// busy(), and by nothing but a read of the Field under that cell: setScalarText() takes text all the
	// same, and that stands over what the read brings. May still change.
	bool rereads() const;
	// setScalarText() of the value from before: nothing that was typed stands in the row any more. May
	// still change.
	bool takeBackText(const QModelIndex& index, const QString& text);
	// What the device declares for a value by its path ("device/Config.Gain"):
	// {path, unit, range, step, defaultWords, declared} for its properties
	// (VL-3g); a value that declares nothing gives declared false. With a
	// Modbus map that serves it, modbus is its line (modbusLine()).
	QVariantMap valueProperties(const QString& path) const;
	// The same for a value of the selected Service's reply, by its row
	// ("voltage", "phase[1].rms"): no path names it, so it has none here.
	QVariantMap replyProperties(const QString& row) const;
	// The path of a row of Details from its PathRole form ("" the root).
	QString detailsPath(const QString& row) const;
	// Details' Modbus line for a value or a Field by its path, from the map
	// the device publishes: "Holding 0x3000 · 43001 · FC 03/06/16 · i16 × 0.1
	// V · range 0 to 500 V"; a struct by its first and last address. Empty
	// when the map is not known or does not serve the path.
	QString modbusLine(const QString& path) const;
	// The same in parts, one fact a line (ModbusMap::facts()).
	QStringList modbusFacts(const QString& path) const;
	// How many values the map serves under a path in the one grammar - a
	// Field, a member or a group; "" the whole device.
	int modbusValues(const QString& scope) const;
	// The file name an export takes: "bench-a-modbus-2026-12-12.xlsx" after
	// deviceName; format is "xlsx" or "csv".
	QString modbusExportName(const QString& format) const;
	// Writes the map's rows under scope ("" the whole device) to file, as an
	// Excel workbook ("xlsx") or CSV ("csv"): {saved, values, path} or
	// {saved: false, error} in words. Nothing is read from the device.
	QVariantMap exportModbusMap(const QString& scope, const QUrl& file, const QString& format) const;
	QString modbusMapState() const;
	QString modbusMapProblem() const;
	QString modbusMapSummary() const;
	// The `modbusMap` facet over the members above; made with the provider.
	ModbusMap* modbusMap() const override;
	// The Device tree, the drops and the declarations the same way (UX-4b).
	DeviceTree* tree() const override;
	TreeDrops* drops() const override;
	ValueDeclarations* declarations() const override;
	// The selected endpoint as Details shows it, with its actions (UX-4c).
	EndpointDetails* details() const override;
	// The Watchlist's values and abilities (UX-4d).
	WatchValues* watch() const override;
	PlotFeed* plot() const override;
	BatchList* batch() const override;
	// "path = default" for each of the rows whose value has a default the
	// device declares (VL-1), in their order: a Batch step that writes them.
	QStringList watchDefaultLines(const QVariantList& rows) const;
	// Why those lines cannot be Batch steps, in words, or empty: a value inside
	// a struct is written with the whole Field. May still change.
	QString watchDefaultsRefusal(const QVariantList& rows) const;
	// Every row out, as one step ("Clear the Watchlist") that puts them back
	// in their order with their formats.
	void clearWatch();
	int watchRevision() const;
	// The Watchlist polls this value now, every watchIntervalMs.
	bool polls(quint64 key) const;
	UndoHistory* history() const;
	void setHistory(UndoHistory* history);
	static constexpr int watchLimit() noexcept { return watchlistRowLimit; }
	static constexpr bool watchChangesWhilePolling() noexcept { return true; }
	// A tree row's watch box: -1 when nothing at or below it can be watched
	// (a Command, a Service, a Field the Watchlist cannot hold, a stale index);
	// otherwise Qt::Unchecked, Qt::PartiallyChecked or Qt::Checked as an int.
	int watchState(const QModelIndex& index) const;
	// Why a Field row's box is off while watchState is -1, in words: a
	// struct or array, one of its members, a write-only Field, or a group with
	// nothing the Watchlist can hold. Empty where the box is on, for Commands
	// and Services, and while the tree is changing.
	QString watchRefusal(const QModelIndex& index) const;
	// setWatchMany's map also holds `values` (a struct's or array's values were
	// asked) and, when adding, `adding`: how many rows it would add.
	// What a row's box counts, for its words: {watched, total, kind}, kind
	// "members", "elements", "values" (a struct or an array, or a group with
	// one below) or "fields"; empty where there is no box.
	QVariantMap watchTally(const QModelIndex& index) const;
	// The Watchlist as a project saves it: each row in order as {group, name}
	// (a whole Field) or {group, name, member} (a value inside one); empty
	// when it cannot tell. addWatchBindings puts such rows after the others in
	// one change: {status, added (values), duplicate, capacity, missing:
	// [positions of entries this device has no value for]}; each of those is
	// kept as a row by its path (WL-4c), saying why, once. A restore, never a
	// step.
	Q_INVOKABLE QVariantList watchBindings() const;
	Q_INVOKABLE QVariantMap addWatchBindings(const QVariantList& bindings);
	// Every row's path in row order, as the Watchlist names it and the live
	// Plot and the recording key it: "demo/adc/channel1/Samples[3]",
	// "device/Config.Gain" (the one path grammar, PathGrammar.hpp).
	QStringList watchPaths() const;
	// Watches, or stops watching, every Field the Watchlist can hold at or
	// under each index, in tree order, as one step: {status: ok, refused,
	// invalid, stale or capacity, changed, unchanged, fields, room, serial}.
	// At capacity nothing changes; room says how many more fit.
	QVariantMap setWatchMany(const QVariantList& sourceIndexes, bool watched);
	void refreshWatch();
	void startWatch();
	void stopWatch();
	// Writes `text` to the watched Field in `row`, as Details would: its own
	// read, an exact draft, the write and a confirming read. Never moves the
	// Details selection. Refused without permission, for a Field that is not
	// writable, or while another row write is in flight.
	bool writeWatch(int row, const QString& text);
	// A text that is no value, left in its row by Tab or a click away (WL-9
	// C4), held there with its reason until a write of the row succeeds, Esc
	// on the row (dropWatchHeld), the row goes or another device attaches. A
	// refused write is held by the provider itself.
	bool holdWatchText(int row, const QString& text, const QString& reason);
	bool dropWatchHeld(int row);
	bool canWriteWatch() const;
	bool watchWriting() const;
	QString watchWriteOutcome() const;
	QString watchWriteKind() const;
	double watchWriteAt() const;
	// When the device last answered a row's write, on the clock of WatchFrame's
	// startedNs: a frame that began later was read after it. 0 before any.
	[[nodiscard]] qint64 watchWriteEndedNs() const noexcept;
	QString selection() const;
	QModelIndex selectedEndpointIndex() const;
	QString serviceResponseEndpoint() const;
	bool connected() const;
	bool busy() const;
	bool editing() const;
	// The selected Field's own read is on its way: not a write, a Command, a
	// Service or the Batch.
	bool reading() const;
	// Includes invalid user text; a host may ask before changing endpoints.
	bool selectionRequiresDiscard() const;
	bool allowMutations() const;
	void setAllowMutations(bool allowed);
	bool canEdit() const;
	bool canApply() const;
	bool canRefresh() const;
	bool commandSelected() const;
	bool canExecute() const;
	bool serviceSelected() const;
	bool canCallService() const;
	QString writeOutcome() const;
	QString commandOutcome() const;
	QString serviceOutcome() const;
	bool writeOutcomeNeedsAttention() const;
	bool commandOutcomeNeedsAttention() const;
	bool serviceOutcomeNeedsAttention() const;
	QString statusText() const;
	QVariantMap detailsStatus() const;
	// Details shows what was kept of the picked endpoint when the connection
	// dropped (DE-5): its last values, what was typed and not applied, its
	// facts. On the same device again (SameDevice.hpp) the endpoint is picked
	// again and a Field read once; for another device the Log says what was
	// typed, and one that does not say which it is shows it beside its own
	// values. Nothing kept is ever sent by itself.
	bool detailsRetained() const;
	Q_INVOKABLE bool setPresentation(const QByteArray& json);
	QString presentationProblem() const;
	bool selectEndpoint(const QModelIndex& index);
	bool refresh();
	bool beginEdit();
	void cancelEdit();
	bool apply();
	bool executeCommand();
	bool callService();
	bool setScalarText(const QModelIndex& index, const QString& text);
	// Asks every Device tree on this provider to show a group and make it
	// its current row (Details' breadcrumb): its path in the one grammar,
	// "metrology/harmonics". No I/O.
	void revealGroup(const QString& path);

Q_SIGNALS:
	void stateChanged();
	void historyChanged();
	void revealGroupRequested(const QString& path);
	// modbusMapState, modbusMapProblem or modbusMapSummary changed, and with
	// them every modbusLine.
	void modbusMapChanged();
	// Direct owner-thread publication of one accepted terminal Watch request.
	// Owns exact bytes; Current describes source validity, not atomic UI commit.
	void watchCompleted(const telemetry::ux::WatchFrame& frame);
	// A frame of the values the Plot reads itself (RD-1a); watchCompleted
	// stays the Watchlist's (a recording records the Watchlist).
	void plotReadCompleted(const telemetry::ux::WatchFrame& frame);
	void readFinished(bool published);
	// Something else changes the device. A panel in which somebody types answers with stayOpen():
	// the rows stay, a Field is read again under the open cell (rereads()), and what is typed stands over it.
	// Without an answer detailsClosing() follows. May still change.
	void detailsOvertaken();
	// The binding is about to retire, or something else has changed the device and
	// the view is about to go; the draft still takes text: a panel closes the cell
	// being typed into (EndpointDetails::closing()).
	void detailsClosing();
	void applyFinished(bool confirmed);
	void commandFinished(bool executed, bool accepted);
	void serviceFinished(bool succeeded, bool published);
	void batchFinished();
	// A write from a Watchlist row finished; `confirmed` when the device
	// accepted it and a fresh read published the value.
	void watchWriteFinished(bool confirmed);
	// An operation for the Log (LG-1), as LogModel::record takes it: Details'
	// Apply, Execute and Call, and a Watchlist row's write. {key, source
	// (the kind word: "Field", "Command", "Service"), kind (the glyph:
	// "value", "struct", "array", "command", "service"), path
	// ("device/Config.Gain"), values ("= 2", "(true)", "(2, 3) → 6"), result,
	// text}. result is a Telemetry.Outcome - None (pending) at the start, then
	// Done, Differs (read back another value), Unknown (not read back, not
	// confirmed: the reply was lost), Accepted (a Command the device took and
	// has not said is finished) or Refused (known not done: the device or the
	// program said no, or nothing was sent) - and text its words: Details' verb in the past and " · " a detail ("written · read
	// back 2", "executed", "called · 19 ms", "refused · the device does not
	// take this value"); past LogModel::progressThresholdMs the time it took.
	// changes, which may still change: what was sent, for whoever keeps account of what was not answered - a list of
	// {category, path, values, lost}, lost for one whose answer did not come, a write of those with `wrote`, the
	// values by their paths; and beside it `why`. None of it for one that was never sent or that the device refused.
	// One key per operation, of all providers of the program: its start, its outcome and a later word on it
	// (what the device holds after a refused write) share it, so the Log
	// keeps one line. A host passes it on as it is and decides nothing from
	// the words.
	void operationOutcome(const QVariantMap& outcome);
	// A run of the Batch for the Log, in the same form and one line for all of it: None and "sending 6
	// items…" at its start, then source "Batch", text "5 of 6 done · 1 refused" and items, each with what
	// became of it ("room/Limit = 24  written"). result is no better than its worst item. A run that
	// only reads tells nothing, as a read does not. May still change.
	void batchOutcome(const QVariantMap& outcome);

private:
	friend class QtConnectionBinding;
	friend class BatchItemDetails;
	friend class ConnectionViews;
	friend class ProviderPlotFeed;
	friend class ProviderTreeDrops;
	// The feed and the drops of one of the Plots on these readings, made when
	// first asked for; null for traces with readings of their own.
	PlotFeed* feedOf(WatchTraces* traces);
	TreeDrops* dropsOf(WatchTraces* traces);
	void setEndpointPreviews(EndpointPreviews* previews);
	// The connection's Modbus map, as its session holds it: state is
	// "absent", "reading", "known" or "unreadable"; bytes are modbus.bin's
	// when known.
	void setModbusMap(const QString& state, const QByteArray& bytes, const QString& problem);
	void setWatchSource(WatchlistSource source);
	void pollWatch();
	void setBatchSource(BatchSource source);
	void pollBatch();
	bool canSetPresentation() const;
	void setPresentationOverlay(const PresentationOverlay& overlay);
	// restoreWatchBindings (replace) and addWatchBindings (after the rows).
	QVariantMap putWatchBindings(const QVariantList& bindings, bool replace);
	struct Impl;
	// A model notification may delete the provider. In-flight methods retain the
	// models until their structural notification returns; native leases are host-owned.
	std::shared_ptr<Impl> d;
};
} // namespace telemetry::ux
