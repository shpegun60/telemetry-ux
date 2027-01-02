// Shared native execution, independent Qt presentation. Ruslan Kovtun, codexAi. MIT.
#include "DynamicConfiguratorProvider.hpp"
#include "TraceDescription.hpp"
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include "RequestArguments.hpp"
#include <Telemetry/UX/SentChange.hpp>
#include <Telemetry/UX/SchemaText.hpp>
#include "EndpointPreviews.hpp"
#include <Telemetry/UX/DynamicWatchlist.hpp>
#include "DynamicBatch.hpp"
#include "EndpointPaths.hpp"
#include <Telemetry/UX/EventLog.hpp>
#include "ModbusExport.hpp"
#include "ModbusMapRows.hpp"
#include "NumberArrays.hpp"
#include "OwnSchema.hpp"
#include "ProviderFacets.hpp"
#include <Telemetry/UX/PathGrammar.hpp>
#include <Telemetry/UX/RunQuestion.hpp>
#include <Telemetry/UX/SameDevice.hpp>
#include <Telemetry/UX/ScalarEditor.hpp>
#include <Telemetry/UX/ScalarEditorMetadata.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include <Telemetry/UX/Wording.hpp>
#include <Telemetry/UX/WatchCoverage.hpp>
#include <Telemetry/UX/WatchRows.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <Telemetry/UX/WatchFormat.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QTime>
#include <QtCore/QPersistentModelIndex>
#include <QtCore/QRegularExpression>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>
#include <QtCore/QUrl>
#include <QtCore/QLocale>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QSortFilterProxyModel>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace telemetry::ux {
namespace cl = telemetry::client;
namespace ins = telemetry::integration::inspector;
namespace wb = telemetry::integration::workbench;
namespace rt = telemetry::runtime;

class DynamicViewState {
public:
	// A provider may outlive its binding after owner retirement. Keep backing
	// storage alive independently, and destroy it after the native view.
	std::shared_ptr<void> storage;
	// These are panel response bytes, not a second client/transport/FIFO.
	std::array<std::byte, 65536> response{};
	WorkbenchView view;
	enum class Action {
		None,
		Read,
		Apply,
		Command,
		Service
	} action = Action::None;
	std::optional<ins::ReadResult> read;
	std::optional<wb::ApplyResult> applied;
	std::optional<ins::OperationResult> commanded;
	std::optional<wb::ServiceResult> serviced;
	bool retired = false, dirty = false, staleData = false;
	bool eventReported = true;
	// Which Fields the mutations since the last synchronisation wrote, or all
	// of them (a Command or a Service may have changed anything); and a draft
	// or a prepared request kept through them, with whether the Field written
	// is the draft's.
	bool staleAll = false, keepDraft = false, draftOutdated = false;
	std::vector<std::uint32_t> staleFields;
	// Told just before a mutation invalidates the view, while its values can
	// still be read. True: it keeps what it has, for somebody types in it.
	std::function<bool()> losing;
	// Told as the binding retires, while the view can still be read: what it
	// showed is kept past the link's end (DE-5).
	std::function<void()> closing;
	std::uint32_t endpointId = 0, submittedSession = 0;
	std::uint64_t sequence = 0;
	// Another one for each view, and each is of one connection: on the one thread that makes them.
	const std::uint64_t serial = [] { static std::uint64_t last = 0; return ++last; }();

	DynamicViewState(Workbench& owner, std::shared_ptr<void> token)
	    : storage(std::move(token)), view(owner, response)
	{}

	void retire()
	{
		if (!retired) {
			retired = true;
			view.retire();
			dirty = true;
		}
	}
};

struct DynamicConfiguratorBinding::Impl {
	Workbench& owner;
	std::shared_ptr<void> storage;
	std::vector<std::shared_ptr<DynamicViewState>> views;
	std::uint64_t admission;
	std::uint32_t session;
	QString fingerprint;
	bool retired = false, allowed = false, notifying = false;
	// The write in hand (WriteScope), if any.
	struct Scope {
		std::uint32_t field = 0;
		const DynamicViewState* origin = nullptr;
		bool keepDrafts = false;
	};
	std::optional<Scope> scope;
	// The host's admitted schema, for the tables' structure (setSchemaSource).
	std::function<runtime::RuntimeSchema()> schema;

	Impl(Workbench& value, std::shared_ptr<void> token, QString identity)
	    : owner(value), storage(std::move(token)), admission(value.snapshotInfo().admission),
	      session(value.session()), fingerprint(std::move(identity))
	{}

	bool current() const
	{
		return storage && !retired && owner.isCurrent() && owner.session() == session &&
		       owner.snapshotInfo().admission == admission;
	}
};

DynamicConfiguratorBinding::DynamicConfiguratorBinding(Workbench& owner,
                                                       std::shared_ptr<void> ownerStorage,
                                                       QObject* parent, QString fingerprint)
    : QObject(parent),
      d(std::make_unique<Impl>(owner, std::move(ownerStorage), std::move(fingerprint)))
{}

DynamicConfiguratorBinding::~DynamicConfiguratorBinding()
{
	retire();
	// The host owns progress and transport retirement. Destroying a registry
	// cannot silently release a callback's native buffers before completion.
	if (!drained())
		qFatal("DynamicConfiguratorBinding must be drained before destruction");
	poll();
}

bool DynamicConfiguratorBinding::current() const
{
	return d->current();
}

QString DynamicConfiguratorBinding::fingerprint() const
{
	return current() ? d->fingerprint : QString{};
}

void DynamicConfiguratorBinding::setSchemaSource(std::function<runtime::RuntimeSchema()> source)
{
	Q_ASSERT(thread() == QThread::currentThread());
	d->schema = std::move(source);
}

runtime::RuntimeSchema DynamicConfiguratorBinding::schema() const
{
	return current() && d->schema ? d->schema() : runtime::RuntimeSchema{};
}

bool DynamicConfiguratorBinding::drained() const
{
	return std::all_of(d->views.begin(), d->views.end(), [](const auto& state) {
		return state->view.drained();
	});
}

bool DynamicConfiguratorBinding::mutationsAllowed() const
{
	return current() && d->allowed;
}

void DynamicConfiguratorBinding::setMutationsAllowed(bool allowed)
{
	Q_ASSERT(thread() == QThread::currentThread());
	if (d->allowed == allowed)
		return;
	d->allowed = allowed;
	Q_EMIT changed();
}

std::shared_ptr<DynamicViewState> DynamicConfiguratorBinding::acquire()
{
	Q_ASSERT(thread() == QThread::currentThread());
	if (!current())
		return {};
	auto state = std::make_shared<DynamicViewState>(d->owner, d->storage);
	if (state->view.synchronize() != cl::Status::Ok)
		return {};
	d->views.push_back(state);
	return state;
}

void DynamicConfiguratorBinding::retire()
{
	Q_ASSERT(thread() == QThread::currentThread());
	if (d->retired)
		return;
	// A copy: whoever hears it may take or drop a view.
	const auto views = d->views;
	for (const auto& state : views)
		if (state->closing && !state->retired)
			state->closing();
	if (d->retired)
		return;
	d->retired = true;
	d->allowed = false;
	for (const auto& state : d->views)
		state->retire();
}

void DynamicConfiguratorBinding::poll()
{
	Q_ASSERT(thread() == QThread::currentThread());
	if (d->notifying)
		return;
	if (!current())
		retire();
	const bool dirty = std::any_of(d->views.begin(), d->views.end(), [](const auto& state) {
		return state->dirty;
	});
	std::vector<QVariantMap> completed;
	for (const auto& state : d->views) {
		if (state->eventReported)
			continue;
		const ins::OperationResult* operation = nullptr;
		if (state->read)
			operation = &state->read->operation;
		else if (state->applied)
			operation = &state->applied->write;
		else if (state->commanded)
			operation = &*state->commanded;
		else if (state->serviced)
			operation = &state->serviced->operation;
		if (!operation)
			continue;
		QVariantMap facts{
		    {QStringLiteral("operation"), static_cast<unsigned>(operation->operation)},
		    {QStringLiteral("status"), static_cast<unsigned>(operation->status)},
		    {QStringLiteral("dispatch"), operation->dispatch},
		    {QStringLiteral("endpointStatus"), operation->endpointStatus},
		    {QStringLiteral("succeeded"), operation->succeeded()},
		    {QStringLiteral("accepted"), operation->accepted()},
		    {QStringLiteral("executed"), operation->executed()},
		    {QStringLiteral("session"), state->submittedSession},
		    {QStringLiteral("endpointId"), state->endpointId},
		    {QStringLiteral("sequence"), QString::number(state->sequence)},
		    {QStringLiteral("panelRetired"), state->retired}};
		if (state->applied) {
			facts.insert(QStringLiteral("refreshAttempted"), state->applied->refreshAttempted);
			facts.insert(QStringLiteral("refreshPublished"), state->applied->refresh.published);
		}
		if (state->serviced) {
			facts.insert(QStringLiteral("published"), state->serviced->published);
			facts.insert(QStringLiteral("valueStatus"),
			             static_cast<unsigned>(state->serviced->valueStatus));
		}
		state->eventReported = true;
		completed.push_back(std::move(facts));
	}
	// Reclamation occurs after the native completion/publication stack returned.
	std::erase_if(d->views, [](const auto& state) {
		return state->retired && state->view.drained() && state.use_count() == 1;
	});
	if (dirty || !completed.empty()) {
		d->notifying = true;
		QPointer<DynamicConfiguratorBinding> alive(this);
		for (const auto& facts : completed) {
			Q_EMIT operationFinished(facts);
			if (!alive)
				return;
		}
		Q_EMIT changed();
		if (alive)
			d->notifying = false;
	}
}

DynamicConfiguratorBinding::WriteScope::WriteScope(DynamicConfiguratorBinding* binding, std::uint32_t field,
                                                   const DynamicViewState* origin, bool keepDrafts)
    : binding_(binding)
{
	if (!binding_)
		return;
	if ((had_ = binding_->d->scope.has_value())) {
		field_ = binding_->d->scope->field;
		origin_ = binding_->d->scope->origin;
		keep_ = binding_->d->scope->keepDrafts;
	}
	binding_->d->scope = Impl::Scope{field, origin, keepDrafts};
}

DynamicConfiguratorBinding::WriteScope::~WriteScope()
{
	if (!binding_)
		return;
	if (had_)
		binding_->d->scope = Impl::Scope{field_, origin_, keep_};
	else
		binding_->d->scope.reset();
}

void DynamicConfiguratorBinding::mutationAccepted(const std::shared_ptr<DynamicViewState>& origin)
{
	QPointer<DynamicConfiguratorBinding> alive(this);
	const auto scope = d->scope;
	// A copy: whoever hears it may take or drop a view.
	const auto views = d->views;
	for (const auto& state : views) {
		if (state == origin || state->retired)
			continue;
		// A write from a row leaves a draft and typed arguments where they are.
		const bool keeps = scope && scope->keepDrafts && state.get() != scope->origin &&
		                   (state->view.editing() || state->view.commandSelected() || state->view.serviceSelected());
		if (keeps) {
			state->keepDraft = true;
			state->draftOutdated = state->draftOutdated || (state->view.editing() && state->endpointId == scope->field);
		} else {
			const bool stays = state->losing && state->losing();
			if (!alive)
				return;
			if (state->retired)
				continue;
			if (stays)
				state->keepDraft = true;
			else
				state->view.invalidateData();
		}
		state->staleData = state->dirty = true;
		if (scope)
			state->staleFields.push_back(scope->field);
		else
			state->staleAll = true;
	}
	if (origin)
		Q_EMIT managedMutationAccepted();
	if (alive)
		poll();
}

void DynamicConfiguratorBinding::invalidateData()
{
	mutationAccepted({});
}

void DynamicConfiguratorBinding::requestSubmitted()
{
	Q_ASSERT(thread() == QThread::currentThread());
	Q_EMIT submitted();
}

namespace {
QString said(const char* text)
{
	return QCoreApplication::translate("DynamicConfiguratorProvider", text);
}

// Why something may have run already, with the question after it: several stand in lines.
QString asked(const QString& reason)
{
	return reason.isEmpty()                    ? reason
	       : reason.contains(QLatin1Char('\n')) ? reason + QLatin1Char('\n') + said("Send them again?")
	                                           : reason + QLatin1Char(' ') + said("Send it again?");
}

// Why an action did not finish, in words for "Couldn't read: <why>." - from
// the one table (S4-F), with the protocol's term in the developer view.
QString whyText(const ins::OperationResult& result)
{
	return status_words::said(result.status, result.operation, result.dispatch, result.endpointStatus);
}

// The same for a Field written as a whole: refused for its value, it is its
// values the device does not take (WL-9 C4), the device not saying which.
QString valuesWhyText(const ins::OperationResult& result)
{
	if (result.status == cl::Status::Ok && result.operation == cl::Operation::FieldWrite && result.dispatch == 0 &&
	    result.endpointStatus == 3)
		return Wording::withTerm(said("the device does not take these values"),
		                         status_words::term(result.status, result.operation, result.dispatch, result.endpointStatus));
	return whyText(result);
}

QString clockText()
{
	return QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
}

QString operationText(const ins::OperationResult& result)
{
	if (result.status == cl::Status::OutcomeUnknown)
		return said("No answer: it may have been carried out, and it is not sent again");
	if (result.accepted())
		return QStringLiteral("Accepted - execution is not confirmed");
	if (result.executed())
		return QStringLiteral("Executed");
	return QStringLiteral("Status %1 - dispatch %2 - endpoint %3")
	    .arg(static_cast<unsigned>(result.status))
	    .arg(result.dispatch)
	    .arg(result.endpointStatus);
}

// Answered, and still nobody knows whether it was done (the router's 6 to 8).
bool answeredInDoubt(const ins::OperationResult& result)
{
	return result.status == cl::Status::Ok && status_words::mayHaveRun(result.operation, result.dispatch);
}

// What became of an operation that did not succeed: turned down by the
// device (values, busy, unavailable, not there), failed there, never sent from
// here, or sent and not known: no checked reply, or one that leaves it open.
enum class Lost { Refused, Failed, NotSent, Unknown };

Lost lostAs(const ins::OperationResult& result)
{
	if (answeredInDoubt(result))
		return Lost::Unknown;
	if (result.status == cl::Status::Ok)
		return status_words::ranAndFailed(result.operation, result.dispatch, result.endpointStatus) ? Lost::Failed : Lost::Refused;
	return status_words::neverSent(result.status, result.operation != cl::Operation::FieldRead) ? Lost::NotSent
	                                                                                          : Lost::Unknown;
}

using OperationOutcome = telemetry::ux::Outcome; // Impl has an Outcome of its own

// The same for the Log (LG-1), its Outcome and its words, as the library's elements
// have them. The backends complete a request lost after its handoff as
// OutcomeUnknown whatever the cause, so no other status means "sent".
status_words::NotDone unsuccessfulEnd(const ins::OperationResult& result)
{
	return status_words::notDone(result.status, result.operation, result.dispatch, result.endpointStatus);
}

// How long an operation took, in the Log's words: "19 ms" under the
// progress threshold, "2.6 s" past it.
QString tookText(qint64 ms)
{
	return ms < LogModel::progressThresholdMs ? said("%L1 ms").arg(ms)
	                                          : said("%L1 s").arg(double(ms) / 1000.0, 0, 'f', 1);
}

// A value's place in its Field, as the path grammar writes it after the
// Field: ".Gain", "[3]", ".Phase[2].Offset"; empty for the Field itself.
QString memberSuffix(const QString& key)
{
	if (key.isEmpty())
		return {};
	return key.startsWith(QLatin1Char('[')) ? key : QLatin1Char('.') + key;
}

} // namespace

// One selected schema branch, reusing the endpoint model's local type traversal.
// It never asks the preview scheduler for demand and never invents a payload.
class EndpointDefinitionModel final : public QSortFilterProxyModel {
public:
	QPersistentModelIndex selected;
	void setSelection(const QModelIndex& index) {
		if (selected == index) return;
		beginFilterChange(); selected = index; endFilterChange(Direction::Rows);
	}
	QModelIndex rootIndex() const {
		return selected.isValid() ? mapFromSource(selected.parent()) : QModelIndex{};
	}
protected:
	bool filterAcceptsRow(int row, const QModelIndex& parent) const override {
		if (!selected.isValid() || !sourceModel()) return false;
		const auto index = sourceModel()->index(row, 0, parent);
		for (QModelIndex p = selected; p.isValid(); p = p.parent())
			if (p == index) return true;
		for (QModelIndex p = index.parent(); p.isValid(); p = p.parent())
			if (p == selected) return true;
		// Every group stays (one tree of groups: a group is a top row, with
		// no category above it), so the table's root - the selected Field's
		// group - never goes from under the table when the selection moves to
		// another group; a group under that root would be a row of the
		// table, so not those.
		if (index.data(EndpointModel::KindRole).toString() == QLatin1String("group")) {
			const auto root = selected.parent();
			for (QModelIndex p = index.parent(); p.isValid(); p = p.parent())
				if (p == root) return false;
			return true;
		}
		return false;
	}
};

struct DynamicConfiguratorProvider::Impl {
	QPointer<DynamicConfiguratorProvider> q;
	QPointer<DynamicConfiguratorBinding> binding, desired;
	std::shared_ptr<DynamicViewState> state;
	// A second view only for writes from Watchlist rows, so a row write never
	// moves the Details selection or touches its draft.
	std::shared_ptr<DynamicViewState> writer;
	quint32 writeId = 0, watchWriteSession = 0;
	QString writeText, writeName, watchWrite, watchWriteKind;
	// The written row's type, to say why a text is not a value of it, and its
	// form, to say a range in the form the row shows (WL-8).
	WatchValueType writeType;
	WatchNumberFormat writeForm = WatchNumberFormat::Original;
	// A value inside a struct or array Field: where it is, so the write walks
	// to it in the Field just read; and the value as it will be written.
	std::optional<WatchLeaves::Leaf> writeLeaf;
	QString writeIntended;
	bool watchWroteLast = false;
	// WL-9 C4/C5: the row written, by key; the text as typed (what a refusal
	// holds in the row); when the outcome came (ms since the epoch, 0 while
	// writing); and whether the outcome line adds what the device holds now.
	WatchKey writeKey = 0;
	QString writeTyped;
	double watchWriteAt = 0;
	qint64 watchWriteEndedNs = 0; // the last the device answered, on the frames' clock
	bool watchWriteHolds = false;
	WatchlistModel* watchModel() const
	{
		return qobject_cast<WatchlistModel*>(watch.model());
	}
	int writeRow() const
	{
		const auto* model = watchModel();
		return model && writeKey ? model->rowOf(writeKey) : -1;
	}
	// What was typed into Details and is not on the device as far as this
	// program knows: an Apply under way, refused (WL-9 C4) or not answered,
	// and an edit the link's end cut off (DE-5). By the value's path, as typed
	// and as the table shows it; the next read that comes puts it back over
	// what the device holds. Nothing in it is ever sent by itself.
	struct Waiting {
		QHash<QString, QString> typed, shown;
		// When it was sent and not answered; "" while it never was, or the
		// device refused it.
		QString sentAt;
		// Something else changed the device over it: the Field is read again before it can be applied.
		bool outdated = false;
		bool isEmpty() const { return typed.isEmpty(); }
	} waiting;
	// The one read after a refused Apply runs, which the status line does not
	// say; and the status line still says what became of that Apply.
	bool rereadRefused = false, applyRefused = false;
	// When the action under way was sent, "21:07:12".
	QString sentAt;
	EndpointModel endpoints;
	EndpointDefinitionModel definitions;
	// The selected Batch item's Field, for its structure before it is read.
	EndpointDefinitionModel itemDefinitions;
	QPointer<EndpointPreviews> previews;
	QList<QPointer<QObject>> previewViews;
	QMetaObject::Connection previewSourceChanged;
	quint64 previewRevision = 0;
	QPersistentModelIndex selectedIndex;
	ValueModel values, responses;
	// Before watch: a read completing while the Watchlist goes still finds it.
	WatchTraces traces;
	DynamicWatchlist watch;
	// RD-1a (the client's doc/SHARED_READING.md): the Plots' own curves - the
	// plotted values the Watchlist does not hold - read by a second reader
	// over the same source, its push off (the device's one push subscription
	// stays the Watchlist's), started and stopped with the Watchlist.
	DynamicWatchlist plotWatch;
	// After watch: it goes first, while the rows it shows still exist.
	WatchRows rows;
	// Until the Watchlist has a model: its format and the rows' own.
	WatchNumberFormat watchFormat = WatchNumberFormat::Original;
	QHash<QString, WatchNumberFormat> rowFormats;

	// What the traces' paths were taken from: both readers' memberships, and
	// a count that moves whenever either does.
	quint64 tracedWatch = ~quint64{0}, tracedPlot = ~quint64{0}, traceMembership = 0;
	quint64 traceMembershipNow()
	{
		const auto* own = qobject_cast<const WatchlistModel*>(plotWatch.model());
		const quint64 a = watchModel() ? watchModel()->membership() : 0, b = own ? own->membership() : 0;
		if (a != tracedWatch || b != tracedPlot) {
			tracedWatch = a;
			tracedPlot = b;
			++traceMembership;
		}
		return traceMembership;
	}
	// The live Plots' readings (LP-1): the paths of the Watchlist's rows and of
	// the Plots' own (RD-1a), taken again whenever either membership changed,
	// then the frame's values.
	void feedTraces(const WatchFrame& frame)
	{
		const auto* watched = qobject_cast<const WatchlistModel*>(watch.model());
		if (!watched)
			return;
		if (const auto membership = traceMembershipNow(); traces.membership() != membership) {
			QHash<quint64, QString> paths;
			QHash<QString, bool> categorical;
			const auto* own = qobject_cast<const WatchlistModel*>(plotWatch.model());
			// Of this schema alone: it ends with its connection.
			WatchLeaves leaves;
			for (const auto* model : {watched, own}) {
				for (int row = 0; model && row < model->count(); ++row) {
					const auto key = model->key(row);
					if (watch_key::isUnresolved(key))
						continue;
					const auto path = model->index(row, 0, {}).data(WatchlistModel::NameRole).toString();
					paths.insert(quint64(key), path);
					categorical.insert(path, describeTrace(traces, pathValue(schema(), leaves, path)));
				}
			}
			traces.setPaths(membership, std::move(paths), std::move(categorical), frame.completed.monotonicNs);
		}
		traces.append(frame);
	}
	// Another Plot on these readings (WatchTraces::newPlot) that a panel asked
	// the feed or the drops of; it leaves with its traces, which are the host's.
	struct OtherPlot {
		QPointer<WatchTraces> traces;
		ProviderPlotFeed* feed = nullptr;
		ProviderTreeDrops* drops = nullptr;
	};
	std::vector<OtherPlot> otherPlots;
	const OtherPlot* otherPlot(WatchTraces* other);

	// The Plots' own rows made the plotted values the Watchlist does not hold
	// on the device attached, in the Plots' order: a value taken into the
	// Watchlist leaves them, one taken out of it while still plotted joins
	// them, so no value is read by both, and one on several Plots is read
	// once. A plotted value this device lacks draws nothing until a device
	// has it.
	bool syncingPlot = false;
	int plotRetries = 0;
	void syncPlotRows()
	{
		if (syncingPlot || !plotWatch.model() || !current() || updating || endpoints.changing())
			return;
		const QScopedValueRollback<bool> guard(syncingPlot, true);
		QSet<QString> held;
		if (const auto* model = watchModel())
			for (int row = 0; row < model->count(); ++row)
				held.insert(model->index(row, 0).data(WatchlistModel::NameRole).toString());
		QStringList wanted;
		const auto want = [&](const WatchTraces& plot) {
			const auto plotted = plot.plotted();
			for (const auto& path : plotted)
				if (!held.contains(path) && !wanted.contains(path))
					wanted << path;
		};
		want(traces);
		for (const auto& other : otherPlots)
			if (other.traces)
				want(*other.traces);
		QSet<WatchKey> drop;
		QSet<QString> have;
		if (const auto* own = qobject_cast<const WatchlistModel*>(plotWatch.model()))
			for (int row = 0; row < own->count(); ++row) {
				const auto path = own->index(row, 0).data(WatchlistModel::NameRole).toString();
				if (wanted.contains(path) && !have.contains(path))
					have.insert(path);
				else
					drop.insert(own->key(row));
			}
		bool refused = !drop.isEmpty() && plotWatch.removeMany(drop).isEmpty();
		QVector<WatchEntry> add;
		for (const auto& path : std::as_const(wanted)) {
			if (have.contains(path))
				continue;
			const auto resolved = plotWatch.resolvePath(path);
			if (!resolved.missing && resolved.error.isEmpty())
				for (const auto& entry : resolved.entries)
					add.push_back(entry);
		}
		if (!add.isEmpty())
			refused = plotWatch.addEntries(add).value(QStringLiteral("status")).toString() != QLatin1String("ok") ||
			          refused;
		// The reader was in the middle of a change: again in a moment, a few
		// times, rather than leave a plotted value unread until the next change.
		if (refused && plotRetries < 20 && q) {
			++plotRetries;
			// The provider as the timer's context: gone, nothing runs.
			QTimer::singleShot(50, q.data(), [owner = q.data()] {
				owner->d->syncPlotRows();
			});
		} else if (!refused) {
			plotRetries = 0;
		}
		// Read with the Watchlist: while it polls, so do the Plot's own rows.
		if (watch.active() && plotWatch.count() > 0 && !plotWatch.active())
			plotWatch.begin(true);
		else if (plotWatch.count() == 0 && plotWatch.active())
			plotWatch.stop();
	}
	// Moves with every change of a format, from wherever it comes (a panel, a
	// project loaded, an Undo).
	quint64 formatRevision = 0;
	// The rows shown in a format of their own, counted once per change of the
	// formats or the rows, not on every reading (WL-3c).
	mutable quint64 ownCountedRevision = ~quint64{0}, ownCountedMembership = ~quint64{0};
	mutable int ownCount = 0;
	int ownFormatRows() const
	{
		const auto* model = qobject_cast<const WatchlistModel*>(watch.model());
		if (ownCountedRevision == formatRevision && ownCountedMembership == watch.membership())
			return ownCount;
		ownCount = 0;
		for (int row = 0; model && row < model->count(); ++row)
			if (const auto own = model->rowFormat(row); own && *own != watchFormat)
				++ownCount;
		ownCountedRevision = formatRevision;
		ownCountedMembership = watch.membership();
		return ownCount;
	}
	// A value's limits (S4-H), by path; NaN for a bound not set.
	struct Limit {
		double low = std::numeric_limits<double>::quiet_NaN();
		double high = std::numeric_limits<double>::quiet_NaN();
	};
	QHash<QString, Limit> limits;
	static constexpr int limitsKept = 4096;
	// The Plot draws them too (VL-3): after every change, Undo's and a
	// project's included.
	void limitsToTraces()
	{
		QHash<QString, WatchTraces::Limits> drawn;
		drawn.reserve(limits.size());
		for (auto at = limits.cbegin(); at != limits.cend(); ++at)
			drawn.insert(at.key(), {at->low, at->high});
		traces.setLimits(std::move(drawn));
	}
	// The parameter set compared with (S6-A), in its file's order.
	QStringList setPaths;
	QHash<QString, QString> setValues;
	QString setName;
	static constexpr int setKept = 65536;
	static constexpr qint64 setBytes = 8 * 1024 * 1024;
	static QVariantMap limitValue(const Limit& limit)
	{
		QVariantMap value;
		if (!std::isnan(limit.low))
			value.insert(QStringLiteral("low"), limit.low);
		if (!std::isnan(limit.high))
			value.insert(QStringLiteral("high"), limit.high);
		return value;
	}
	// A bound as given: a finite number, or null or nothing for none.
	static bool bound(const QVariant& value, double& out)
	{
		out = std::numeric_limits<double>::quiet_NaN();
		if (!value.isValid() || value.isNull())
			return true;
		const auto type = value.metaType().id();
		if (type != QMetaType::Double && type != QMetaType::Int && type != QMetaType::LongLong && type != QMetaType::Float &&
		    type != QMetaType::UInt && type != QMetaType::ULongLong)
			return false;
		out = value.toDouble();
		return std::isfinite(out);
	}
	// A saved limit: {low, high}, at least one, low below high.
	static std::optional<Limit> parseLimit(const QVariant& value)
	{
		if (value.metaType().id() != QMetaType::QVariantMap)
			return std::nullopt;
		const auto map = value.toMap();
		for (auto at = map.cbegin(); at != map.cend(); ++at)
			if (at.key() != QStringLiteral("low") && at.key() != QStringLiteral("high"))
				return std::nullopt;
		Limit limit;
		if (!bound(map.value(QStringLiteral("low")), limit.low) || !bound(map.value(QStringLiteral("high")), limit.high) ||
		    (std::isnan(limit.low) && std::isnan(limit.high)) ||
		    (!std::isnan(limit.low) && !std::isnan(limit.high) && !(limit.low < limit.high)))
			return std::nullopt;
		return limit;
	}
	// Limits as a "watch.limits" state: each path given that has some.
	QVariantMap limitState(const QStringList& paths) const
	{
		QVariantMap state;
		for (const auto& path : paths)
			if (const auto own = limits.constFind(path); own != limits.cend())
				state.insert(path, limitValue(own.value()));
		return state;
	}
	QHash<QString, WatchNumberFormat> pathFormats() const
	{
		const auto* model = qobject_cast<const WatchlistModel*>(watch.model());
		return model ? model->pathFormats() : rowFormats;
	}
	// false, and nothing changed, while the model refuses (it is changing).
	bool putPathFormats(QHash<QString, WatchNumberFormat> formats)
	{
		if (auto* model = qobject_cast<WatchlistModel*>(watch.model()))
			return model->setPathFormats(std::move(formats));
		rowFormats = std::move(formats);
		return true;
	}
	void putFormat(WatchNumberFormat format)
	{
		watchFormat = format;
		if (auto* model = qobject_cast<WatchlistModel*>(watch.model()))
			model->setFormat(format);
	}
	DynamicBatch batch;
	// The selected Batch item as Details shows it; a child of q.
	BatchItemDetails* item = nullptr;
	QString selection, responseEndpoint, status = QStringLiteral("Not connected"), write, command,
	                                     service;
	bool writeAttention = false, commandAttention = false, serviceAttention = false;
	// The last finished action of each kind (a Field's read or write, a
	// Command, a Service), for Details' status line while its endpoint shows.
	struct Outcome {
		quint32 id = 0, session = 0;
		QString text, tip;
		bool failed = false, warning = false;
		// When the Field's values it speaks of were read; "" for no read.
		QString readAt;
		// The same while there is no connection, where text sends to Read,
		// which is grey then; "" where text holds either way.
		QString away;
	};
	std::array<Outcome, 3> outcomes;
	// What the device attached last says of itself. What is kept of one has its place only in
	// the same device with the same description. An identity is of one binding: whoTold, this
	// one's was told; next, the one of the binding to come.
	DeviceSaid who;
	bool whoTold = false;
	std::optional<DeviceSaid> next;
	static SameDevice same(const DeviceSaid& before, const DeviceSaid& now)
	{
		return sameDescription(before, now) ? sameDevice(before, now) : SameDevice::No;
	}
	// DE-5: what Details keeps of the picked endpoint when the link ends. The
	// session takes its schema, its tree and its views with it, so all of this
	// is this program's own.
	// What was typed and has no place now, until a person takes it over or leaves it out
	// (useTyped, dropTyped): typed before the break, on a device that does not say which one
	// it is, and shown beside what this one holds; or the arguments of a call that something
	// else has outdated by changing the device.
	struct TypedBefore {
		QHash<QString, QString> texts;
		QString sentAt, line; // when it was sent and not answered; as the Log writes it
		DeviceSaid who;
		bool outdated = false; // on this connection, and not by a break
		bool held = false;     // a Field's: the device holds all of it, by the last read
	};
	std::optional<TypedBefore> typedBefore;
	// Somebody types in a cell of this while something else changes the device (stayOpen): the rows
	// stay, and a Field is read again under the open cell. What is typed meanwhile is taken as ever
	// (putUnder), and all of it goes back over what the read brings. What the device's value comes to
	// and goes past is no edit for that moment and stands all the same, until nobody types here.
	struct Typing {
		bool said = false;    // by the panel, as it is asked
		QString row, text;    // the open cell, and what stands in it; no text: nothing typed
		QHash<QString, QString> put; // what went back over the last read, by path
		bool reads = false;   // that read is on its way
		bool next = false;    // it is asked for after this turn
		bool again = false;   // changed once more meanwhile
		bool since = false;   // a call's arguments, or a Field that cannot be read: changed since they were typed
	} typing;
	// What is typed waits for the next read.
	void holdTypedOn()
	{
		const auto put = std::exchange(typing.put, {});
		if (state->view.editing()) {
			holdTyped(false);
		} else {
			holdTexts();
			waiting = {};
		}
		for (auto at = put.cbegin(); at != put.cend(); ++at)
			holdText(values.indexOfPath(at.key()), at.value());
	}
	// A row that has this text has what somebody typed.
	void holdText(const QModelIndex& index, const QString& text)
	{
		if (!index.isValid() || values.data(index, ValueModel::EditorTextRole).toString() != text)
			return;
		const auto path = values.data(index, ValueModel::PathRole).toString();
		waiting.typed.insert(path, text);
		waiting.shown.insert(path, values.data(index, ValueModel::ValueRole).toString());
	}
	// A text for the Field that is being read again: the view has no values until that has come, so it
	// waits with what was typed before it. One that goes back is nothing typed.
	bool takesUnder() const
	{
		return typing.reads && category == 1 && state && current() && !updating && !values.changing() &&
		       allowed && binding->mutationsAllowed();
	}
	bool putUnder(const QModelIndex& index, const QString& text, bool back)
	{
		const auto value = [&](int role) { return values.data(index, role).toString(); };
		if (!values.putText(index, text)) {
			if (index.isValid())
				invalid.insert(index.internalId());
			return false;
		}
		invalid.remove(index.internalId());
		values.clearNote(index);
		replaced.clear();
		if (back && value(ValueModel::EditorTextRole) == value(ValueModel::DeviceTextRole)) {
			waiting.typed.remove(value(ValueModel::PathRole));
			waiting.shown.remove(value(ValueModel::PathRole));
		} else {
			holdText(index, value(ValueModel::EditorTextRole));
		}
		return true;
	}
	// The texts of the draft, for the read that takes it from the view.
	void holdTyped(bool outdated)
	{
		waiting.typed = values.unsentTexts();
		waiting.shown = only(values.shownTexts(), waiting.typed);
		waiting.sentAt.clear();
		waiting.outdated = outdated && !waiting.isEmpty();
		applyRefused = false;
	}
	bool isTypedIn()
	{
		const auto guard = q;
		if (!guard || category == 0 || (busy() && !typing.reads))
			return false;
		typing.said = false;
		Q_EMIT guard->detailsOvertaken();
		return guard && state && !state->retired && std::exchange(typing.said, false);
	}
	// Something else changes the device, and the view goes with what is typed in it. A Field's
	// edits wait for its next read, and a call's arguments are offered. True where it stays.
	bool outdate()
	{
		if (isTypedIn()) {
			if (category != 1 || !info().value(QStringLiteral("readable"), true).toBool()) {
				typing.since = true;
				return true;
			}
			// The row has the cell's text, as its type writes it.
			const auto index = typing.text.isEmpty() ? QModelIndex{} : values.indexOfPath(typing.row);
			if (typing.reads) {
				typing.again = true;
				if (index.isValid())
					(void)putUnder(index, typing.text, false);
				return true;
			}
			if (index.isValid())
				(void)putText(index, typing.text);
			holdTypedOn();
			if (index.isValid())
				holdText(index, values.data(index, ValueModel::EditorTextRole).toString());
			typing.next = true;
			return true;
		}
		// An open cell is closed first, as when the link ends: what is no value of the type goes back
		// to what stood there, and the panel says so.
		if (const auto guard = q; guard && category != 0 && !busy()) {
			Q_EMIT guard->detailsClosing();
			if (!guard || !state || state->retired)
				return false;
		}
		// Nobody types any more: this read comes of a view that has gone. What was read before it is
		// held, and what was typed under it waits.
		const bool under = typing.reads;
		typing = {};
		if (category == 1) {
			if (under) {
				waiting.outdated = !waiting.isEmpty();
				return false;
			}
			// What was read is held since the edit began: the table has the typed texts now.
			if (!state->view.editing() || busy())
				holdTexts();
			else
				holdTyped(true);
			return false;
		}
		if (busy() || category == 0)
			return false;
		const auto changed = changedTexts();
		// What went out from here has its line in the Log.
		if (!requestChanged() || changed.isEmpty() || (sentHere() && wentOut(changed)))
			return false;
		if (!typedBefore) {
			typedBefore = TypedBefore{};
			typedBefore->outdated = true;
		}
		if (typedBefore->outdated)
			typedBefore->who = who;
		typedBefore->texts.insert(changed);
		auto all = values.texts();
		all.insert(typedBefore->texts);
		typedBefore->line = values.callLine(all);
		return false;
	}
	struct Kept {
		QString device, at; // the descriptor's fingerprint; when the link ended
		DeviceSaid who;
		QString path;
		int category = 0;
		quint32 id = 0, session = 0;
		QVariantMap info;
		QString modbus;
		QStringList modbusFacts;
		std::shared_ptr<const OwnSchema> schema;
		TypeId valueType = 0, responseType = 0;
		// A Field: what was read last, when, and what was typed over it.
		bool read = false;
		QString valuesAt;
		QHash<QString, QString> values;
		Waiting waiting;
		// A Command or a Service: its arguments as typed and as shown, and the
		// last response.
		QHash<QString, QString> typed, shown, response;
		QHash<QString, QString> changed; // of the typed ones those that are not as they started, and not sent
		QString responseAt;
		// The same as the Log writes them, "(2, 3)"; "" for one that nobody changed.
		QString typedLine;
		// What was on its way as the link ended, and what became of it when it
		// did not go well; else the status line says that the link dropped.
		DynamicViewState::Action onItsWay = DynamicViewState::Action::None;
		Outcome said;
		// Of the connection that ended last; not one that waited over it.
		bool here = true;
		// Typed before an earlier break and still not taken over: joined with what was
		// typed since once nothing is on its way (settleKept).
		std::optional<TypedBefore> before;
	};
	std::optional<Kept> kept;
	// The same while a new device has not said yet which one it is.
	std::optional<Kept> awaiting;
	bool mapKept = false; // what modbusMapChanged() last said of the kept lines
	// The fingerprint of the device attached last, and its descriptor parsed
	// into this program's own memory when the first of its endpoints is picked.
	QString device;
	std::shared_ptr<const OwnSchema> ownSchema;
	// Details has something to show: a device's selection, or what was kept.
	bool shows() const { return current() || kept.has_value(); }
	// The schema the tables on show are made from.
	runtime::RuntimeSchema shownSchema() const
	{
		if (const auto live = schema(); live.valid())
			return live;
		return kept && kept->schema ? kept->schema->schema : runtime::RuntimeSchema{};
	}
	// Every value a table shows, by path; those of its loaded rows once the
	// view under it is no longer current.
	static QHash<QString, QString> everyText(ValueModel& model)
	{
		const auto all = model.allTexts();
		return all.isEmpty() ? model.shownTexts() : all;
	}
	static QHash<QString, QString> only(const QHash<QString, QString>& texts, const QHash<QString, QString>& of)
	{
		QHash<QString, QString> out;
		for (auto at = of.cbegin(); at != of.cend(); ++at)
			out.insert(at.key(), texts.value(at.key(), at.value()));
		return out;
	}
	// The link is about to end and the view can still be read.
	void keep()
	{
		kept.reset();
		auto before = std::exchange(awaiting, std::nullopt);
		auto now = shownNow();
		if (!before) {
			kept = std::move(now);
			return;
		}
		// Gone again before it said which one it is: what waited for that waits on, and what
		// was typed here meanwhile is in the Log.
		if (now && !busy()) {
			now->waiting = waiting;
			tellLeft(*now);
		}
		kept = std::move(before);
	}
	std::optional<Kept> shownNow()
	{
		if (!state || state->retired || category == 0 || selection.isEmpty() || !ownSchema)
			return {};
		Kept now;
		now.device = device;
		now.who = who;
		now.at = clockText();
		now.path = selection;
		now.category = category;
		now.id = state->endpointId;
		now.session = state->view.session();
		// The session's schema is gone by now: this program's own copy says
		// the same of the endpoint and of its place in the Modbus map.
		now.info = info(ownSchema->schema);
		if (modbusState == QLatin1String("known")) {
			const auto map = readModbusMap(ownSchema->schema);
			const auto rows = modbus_rows::under(map.rows, selection);
			now.modbus = modbus_rows::line(rows);
			now.modbusFacts = modbus_rows::facts(rows);
		}
		now.schema = ownSchema;
		now.valueType = valueType;
		now.responseType = responseType;
		now.onItsWay = state->action;
		if (category == 1) {
			// A draft and a request took the values read as they began.
			if (state->view.editing()) {
				waiting.typed = values.unsentTexts();
				waiting.shown = only(values.shownTexts(), waiting.typed);
				waiting.sentAt.clear();
			} else if (!busy()) {
				holdTexts();
			}
			now.before = typedBefore;
		} else {
			now.typed = busy() ? sent.texts : values.texts();
			// One that went out has its line in the Log already.
			const auto changed = busy() ? QHash<QString, QString>{} : changedTexts();
			const bool typed = !busy() && requestChanged() && !(sentHere() && wentOut(changed));
			// Typed since, it stands; a value nobody touched since has the text from before.
			if (typedBefore)
				now.changed = typedBefore->texts;
			if (typed)
				now.changed.insert(changed);
			now.typed.insert(now.changed);
			if (typed)
				now.typedLine = values.callLine(now.typed);
			else if (typedBefore)
				now.typedLine = typedBefore->line;
			now.shown = everyText(values);
			now.response = everyText(responses);
			now.responseAt = responseAt;
		}
		return now;
	}
	// The last word on what was on its way; a Field's edit stays or is gone
	// with it.
	void settleKept()
	{
		if (!kept || !kept->here || kept->category != 1 || category != 1)
			return;
		if (kept->before && (!state || state->action == DynamicViewState::Action::None))
			joinTyped(*std::exchange(kept->before, std::nullopt));
		kept->read = valuesKept;
		kept->valuesAt = valuesAt;
		kept->values = heldValues;
		kept->waiting = waiting;
	}
	// What was typed before an earlier break, under what was typed since: the newer text of a
	// value stands. A write without an answer takes nothing beside it: the older is in the
	// Log then, where one that was sent has its line already.
	void joinTyped(const TypedBefore& older)
	{
		if (waiting.isEmpty()) {
			waiting = {older.texts, older.texts, older.sentAt};
			return;
		}
		auto rest = older.texts;
		rest.removeIf([this](const auto& text) { return waiting.typed.contains(text.key()); });
		if (!older.sentAt.isEmpty() || !waiting.sentAt.isEmpty()) {
			tellTyped(older, 1, selection, rest);
			return;
		}
		waiting.typed.insert(rest);
		waiting.shown.insert(rest);
	}
	// What was on its way as the link ended came out: said in place of the
	// dropped link when it did not go well.
	void saidLate(bool well)
	{
		if (kept && kept->here && !well && kept->onItsWay != DynamicViewState::Action::None && category >= 1 && category <= 3)
			kept->said = outcomes[std::size_t(category - 1)];
	}
	// Nothing is picked: what a selection holds goes.
	void forget()
	{
		category = 0;
		selectedIndex = QModelIndex{};
		selection.clear();
		responseEndpoint.clear();
		invalid.clear();
		valuesKept = changedSince = draftFrozen = responseOld = false;
		heldValues.clear();
		waiting = {};
		typedBefore.reset();
		rereadRefused = applyRefused = false;
		typing = {};
	}
	// The kept endpoint, with no device under it: as last read, muted, and
	// nothing in it takes text.
	void showKept()
	{
		if (!kept)
			return;
		category = kept->category;
		selection = kept->path;
		valueType = kept->valueType;
		responseType = kept->responseType;
		if (category == 1) {
			valuesKept = kept->read;
			valuesAt = kept->valuesAt;
			heldValues = kept->values;
			waiting = kept->waiting;
			present(false);
			shapeValues();
			return;
		}
		responseId = category == 3 ? kept->id : responseId;
		present(false);
		const auto known = shownSchema();
		if (known.type(valueType))
			values.resetShape(known, valueType, ValueModel::Section::Request, kept->shown);
		if (category == 3) {
			responseEndpoint = kept->path;
			showKeptResponse(*kept);
		}
	}
	void showKeptResponse(const Kept& from)
	{
		shapeResponse(from.response);
		responseAt = from.responseAt;
		responseOld = !from.response.isEmpty();
		staleResponse();
	}
	// What was typed for a device and never sent, and has no place now: each value once in
	// the Log, with whose it was.
	void tellLeft(const DeviceSaid& whose, int of, const QString& path, const QString& values, const QString& sentAt = {}, bool outdated = false)
	{
		auto from = whose.words(), here = who.words();
		// Two boards of one kind have one name as a rule: their IDs tell them apart.
		if (from == here && whose.id != who.id) {
			const auto both = [](const DeviceSaid& one) {
				return one.shown().isEmpty() || one.id.isEmpty() ? one.words() : QStringLiteral("%1 (%2)").arg(one.shown(), one.id);
			};
			from = both(whose);
			here = both(who);
		}
		const auto kind = of == 1 ? QStringLiteral("value") : of == 2 ? QStringLiteral("command") : QStringLiteral("service");
		const auto text = outdated                          ? said("typed and not sent")
		                  : !sentAt.isEmpty()               ? from.isEmpty() ? said("sent %1 before the break, no answer").arg(sentAt)
		                                                                     : said("sent to %1 at %2, no answer").arg(from, sentAt)
		                  : from.isEmpty()                  ? said("typed before the break and not sent")
		                  : here.isEmpty() || here == from ? said("typed for %1 and not sent").arg(from)
		                                                   : said("typed for %1 and not sent; this is %2").arg(from, here);
		auto line = outcomeOf(startLogged(of, kind, path, values), OperationOutcome::None, text);
		line.remove(QStringLiteral("result"));
		line.insert(QStringLiteral("severity"), int(Severity::Warning));
		logged.push_back(std::move(line));
	}
	void tellLeft(const Kept& from)
	{
		if (from.category != 1)
			tellTyped({from.changed, {}, from.typedLine, from.who}, from.category, from.path, from.changed);
		else
			tellTyped({from.waiting.typed, from.waiting.sentAt, {}, from.who}, 1, from.path, from.waiting.typed);
		if (from.before)
			tellTyped(*from.before, 1, from.path, from.before->texts);
	}
	// left: those of its texts that have no place now.
	void tellTyped(const TypedBefore& typed, int of, const QString& path, const QHash<QString, QString>& left)
	{
		// One value that was sent has its line already, with the value; several have one
		// without theirs.
		if (left.isEmpty() || (!typed.sentAt.isEmpty() && typed.texts.size() == 1))
			return;
		// A call's own line says all of it, but for what lies in a struct or an array.
		if (of != 1 && !nested(typed.line)) {
			tellLeft(typed.who, of, path, typed.line, {}, typed.outdated);
			return;
		}
		constexpr int most = 8, joined = 64;
		auto paths = left.keys();
		paths.sort();
		const auto one = [&](const QString& at) { return QStringLiteral("= ") + left.value(at); };
		for (const auto& at : std::as_const(paths).first(std::min<qsizetype>(most, paths.size())))
			tellLeft(typed.who, of, path + memberSuffix(at), one(at), typed.sentAt, typed.outdated);
		if (paths.size() <= most)
			return;
		QStringList rest;
		for (qsizetype i = most; i < std::min<qsizetype>(most + joined, paths.size()); ++i)
			rest << paths[i] + QLatin1Char(' ') + one(paths[i]);
		if (paths.size() > most + joined)
			rest << QStringLiteral("\u2026");
		tellLeft(typed.who, of, path, said("and %L1 more: %2").arg(paths.size() - most).arg(rest.join(QStringLiteral(", "))), typed.sentAt, typed.outdated);
	}
	// callLine() names a struct and an array by a mark alone.
	static bool nested(const QString& line) { return line.contains(QChar(0x2026)); }
	// Something else is sent from here, or Cancel is pressed: what was typed before the break
	// and not taken over is in the Log and no longer in the way of what happens now. now: what
	// is sent.
	void leaveTyped(const QHash<QString, QString>& now = {})
	{
		const auto typed = std::exchange(typedBefore, std::nullopt);
		if (!typed)
			return;
		auto left = typed->texts;
		left.removeIf([&](const auto& text) {
			const auto at = now.constFind(text.key());
			return at != now.cend() && (category == 1 || at.value() == text.value());
		});
		tellTyped(*typed, category, selection, left);
	}
	// What was kept of a device, once the one that is here has said which one it is, or
	// that it does not say.
	void recognize()
	{
		if (!q || updating || !current() || who.reading)
			return;
		traces.setDevice(who, state->view.session());
		// A text held in a row lives across a reconnect to the same device only (WL-9 C4).
		if (auto* model = watchModel()) {
			const auto left = model->dropHeldExcept(who);
			for (const auto& one : left)
				tellLeft(one.whose, 1, one.path, QStringLiteral("= ") + one.text);
			if (who.id.isEmpty())
				model->doubtHeld(said("Typed before the break; this device does not say which one it is"));
		}
		resumeWatch();
		if (const auto before = std::exchange(awaiting, std::nullopt))
			resumeDetails(*before);
	}
	// The same device again: the endpoint is picked again, what was typed is put back, and
	// a Field is read once. One that does not say which it is shows what it holds, with what
	// was typed beside it. For another device, or with something else picked meanwhile,
	// the Log says what was typed.
	void resumeDetails(const Kept& from)
	{
		if (!q || !current())
			return;
		const auto known = same(from.who, who);
		const auto index = endpoints.endpointIndex(from.category, from.id);
		// A program may have picked the same endpoint already: with nothing typed in it, it
		// goes on there.
		const bool picked = category == from.category && selection == from.path && state->endpointId == from.id && !typedBefore &&
		                    (category == 1 ? !state->view.editing() && waiting.isEmpty() &&
		                                         (state->action == DynamicViewState::Action::None || state->action == DynamicViewState::Action::Read)
		                                   : !busy() && !requestChanged());
		if (known == SameDevice::No || (category != 0 && !picked) || !index.isValid() ||
		    endpoints.endpoint(index).value(QStringLiteral("path")).toString() != from.path || (!picked && !q->selectEndpoint(index))) {
			tellLeft(from);
			return;
		}
		if (!q || !current())
			return;
		if (known == SameDevice::NotSaid) {
			auto texts = from.category == 1 ? from.waiting.typed : from.changed;
			if (!texts.isEmpty())
				typedBefore = TypedBefore{std::move(texts), from.category == 1 ? from.waiting.sentAt : QString{}, from.typedLine, from.who};
			// A call without an answer may have run: "Not executed yet" would deny what Problems says.
			if (from.category != 1 && from.onItsWay != DynamicViewState::Action::None && !from.said.text.isEmpty())
				finished(said("%1 · this device does not say which one it is").arg(from.said.text), from.said.failed, from.said.tip, true);
			if (from.category != 1 || !info().value(QStringLiteral("readable"), true).toBool() || !q->refresh())
				notify();
			return;
		}
		// What the last action said still stands; it is of the same endpoint.
		auto& last = outcomes[std::size_t(from.category - 1)];
		if (last.id == from.id && last.session == from.session)
			last.session = state->view.session();
		updating = true;
		if (from.category == 1) {
			valuesKept = from.read;
			valuesAt = from.valuesAt;
			heldValues = from.values;
			waiting = from.waiting;
			shapeValues();
		} else {
			putTexts(from.typed);
			if (sent.id == from.id && sent.category == from.category && sent.session == from.session)
				sent.session = state->view.session();
			if (from.category == 3 && !from.response.isEmpty()) {
				responseEndpoint = from.path;
				responseId = from.id;
				present(false);
				showKeptResponse(from);
			}
			markSent();
		}
		updating = false;
		if (from.category != 1 || !info().value(QStringLiteral("readable"), true).toBool() || !q->refresh())
			notify();
	}
	// The request on show takes values: one that something else has outdated is made anew, at
	// its start values. A Field needs none.
	bool prepared()
	{
		return category == 1 || (state->view.editing() && !state->staleData) || (q->selectEndpoint(selectedIndex) && state->view.editing());
	}
	// Typed texts put back into a request, through the editor as typing does.
	void putTexts(const QHash<QString, QString>& texts)
	{
		for (auto at = texts.cbegin(); at != texts.cend(); ++at) {
			const auto index = values.indexOfPath(at.key());
			const auto node = values.node(index);
			if (!node || values.data(index, ValueModel::EditorTextRole).toString() == at.value())
				continue;
			const auto info = state->view.editorInfo(node.value);
			bool parsed = false;
			noteStart(index);
			if (info && detail::setScalarText(state->view, node.value, info.value.code, at.value(), parsed) == rt::Status::Ok &&
			    parsed)
				values.updateScalar(index);
		}
	}
	void finished(QString text, bool failed, QString tip = {}, bool warning = false)
	{
		if (category >= 1 && category <= 3)
			outcomes[std::size_t(category - 1)] = {state ? state->endpointId : 0, state ? state->view.session() : 0,
			                                       std::move(text), std::move(tip), failed, warning, {}, {}};
	}
	// An operation of this kind that did not succeed, in the status line's
	// words; an unknown result is a warning, not a failure.
	void unsuccessful(const ins::OperationResult& result, const QString& why = {})
	{
		const auto lost = lostAs(result);
		const auto operation = result.operation;
		// Sent and never answered (DE-5): when, and what is known, not a word
		// of the protocol. A read that got no answer changed nothing.
		if (answeredInDoubt(result)) {
			finished((operation == cl::Operation::FieldWrite ? said("Write not confirmed %1 · %2")
			          : operation == cl::Operation::Command  ? said("Execute not confirmed %1 · %2")
			                                                 : said("Call not confirmed %1 · %2"))
			             .arg(clockText(), Wording::withTerm(unsuccessfulEnd(result).why, status_words::term(result.operation, result.dispatch, result.endpointStatus))),
			         false, {}, true);
			return;
		}
		if (lost == Lost::Unknown && operation != cl::Operation::FieldRead) {
			finished((operation == cl::Operation::FieldWrite
			              ? said("Unknown: sent %1, no answer. Read to see what the device holds")
			          : operation == cl::Operation::Command
			              ? said("Unknown: sent %1, no answer. The device may have executed it")
			              : said("Unknown: sent %1, no answer. The device may have run it"))
			             .arg(sentAt),
			         false, said("No answer: %1.").arg(!why.isEmpty() ? why : whyText(result)), true);
			if (operation == cl::Operation::FieldWrite && category == 1)
				outcomes[0].away = said("Unknown: sent %1, no answer. Connection dropped").arg(sentAt);
			return;
		}
		const char* words = nullptr;
		if (operation == cl::Operation::FieldRead)
			words = lost == Lost::Refused ? QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Read refused %1 · %2")
			        : lost == Lost::Failed ? QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Read failed %1 · %2")
			        : lost == Lost::NotSent ? QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Read not sent %1 · %2")
			                                : QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Read unknown %1 · %2");
		else if (operation == cl::Operation::FieldWrite)
			words = lost == Lost::Refused ? QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Write refused %1 · %2")
			        : lost == Lost::Failed ? QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Write failed %1 · %2")
			                                : QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Write not sent %1 · %2");
		else if (operation == cl::Operation::Command)
			words = lost == Lost::Refused ? QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Execute refused %1 · %2")
			        : lost == Lost::Failed ? QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Execute failed %1 · %2")
			                                : QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Execute not sent %1 · %2");
		else
			words = lost == Lost::Refused ? QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Call refused %1 · %2")
			        : lost == Lost::Failed ? QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Call failed %1 · %2")
			                                : QT_TRANSLATE_NOOP("DynamicConfiguratorProvider", "Call not sent %1 · %2");
		const auto reason = !why.isEmpty() ? why
		                    : lost == Lost::NotSent
		                        ? Wording::withTerm(status_words::notSentWhy(result.status), status_words::term(result.status))
		                        : whyText(result);
		finished(said(words).arg(clockText(), reason), lost != Lost::Unknown, {}, lost == Lost::Unknown);
	}
	// The outcome just said read the Field's values, at valuesAt.
	void readValuesSaid()
	{
		if (category == 1)
			outcomes[0].readAt = valuesAt;
	}
	// How long the action under way has taken, for "Read 22:35:47 · took 9 ms".
	QElapsedTimer actionTimer;
	qint64 took() const
	{
		return actionTimer.isValid() ? actionTimer.elapsed() : 0;
	}
	// An operation as the Log names it (LG-1): one key from its start to its
	// outcome, its target, and when it started. `action` is Details' (one
	// at a time), `watchAction` a Watchlist row's write, `refusedAction` a
	// refused Apply of one value, waiting for the read that says what the
	// device holds (member: that value's path in the Field).
	struct Logged {
		int category = 0;
		QString key, source, kind, path, values, member, text;
		// The values an Apply sent: one names its path, several are counted.
		int count = 0;
		QElapsedTimer started;
		bool active() const { return !key.isEmpty(); }
	};
	// An outcome whose words need the values this turn shows: what a Field
	// reads back, what a Service returns.
	struct Deferred {
		Logged operation;
		OperationOutcome result = OperationOutcome::None;
		QString text;
		enum class Fill { None, ReadBack, Response } fill = Fill::None;
	};
	Logged action, watchAction, refusedAction, batchAction;
	// Of a Command or a Service that a device answered so that nobody knows whether it ran, by its category and
	// path, until its next answer: what is said before it goes to that device once more.
	struct Doubt {
		std::pair<int, QString> call;
		DeviceSaid who;
		quint32 session = 0;
		QString words;
	};
	QList<Doubt> doubts;
	void noteDoubt(const Logged& operation, const ins::OperationResult& result, quint32 session)
	{
		const std::pair call{operation.category, operation.path};
		// The panel has asked, where nobody can say that it is that device, too.
		doubts.removeIf([&](const Doubt& each) { return each.call == call && sameDevice(each.who, who, each.session == session) != SameDevice::No; });
		// One without any answer is in the account of those.
		if (!answeredInDoubt(result))
			return;
		const auto line = operation.values.isEmpty() ? operation.path : operation.path + QLatin1Char(' ') + operation.values;
		doubts.append({call, who, session,
		               said("%1 was sent at %2: %3.").arg(line, QTime::currentTime().toString(QStringLiteral("HH:mm")), unsuccessfulEnd(result).why)});
	}
	// What the one who keeps account of them says of a change sent before and not answered.
	std::function<QString(const QList<std::pair<int, QString>>&)> unanswered;
	// Why the selected Command or Service may have run on this device already; "" for nothing.
	QString callRepeated() const
	{
		if ((category != 2 && category != 3) || selection.isEmpty())
			return {};
		const std::pair call{category, selection};
		if (const auto lost = unanswered ? unanswered({call}) : QString{}; !lost.isEmpty())
			return lost;
		for (auto at = doubts.crbegin(); state && at != doubts.crend(); ++at)
			if (at->call == call && sameDevice(at->who, who, at->session == state->view.session()) != SameDevice::No)
				return at->words;
		return {};
	}
	// One count for every provider there is: two of them may write to one Log.
	static inline quint64 loggedSerial = 0;
	// Outcomes taken off the queue in this turn, published once the state is.
	QList<QVariantMap> logged;
	Logged startLogged(int category, const QString& kind, const QString& path, const QString& values)
	{
		Logged started;
		started.category = category;
		started.key = QStringLiteral("operation:%1").arg(++loggedSerial);
		started.source = endpoint_paths::kindWord(category);
		started.kind = kind;
		started.path = path;
		started.values = values;
		started.started.start();
		return started;
	}
	static QVariantMap outcomeOf(const Logged& operation, OperationOutcome result, const QString& text)
	{
		QVariantMap out{{QStringLiteral("key"), operation.key},       {QStringLiteral("source"), operation.source},
		                {QStringLiteral("kind"), operation.kind},     {QStringLiteral("path"), operation.path},
		                {QStringLiteral("values"), operation.values}, {QStringLiteral("result"), int(result)},
		                {QStringLiteral("text"), text}};
		if (operation.category > 0 && result != OperationOutcome::None && result != OperationOutcome::Refused)
			out.insert(QStringLiteral("changes"), QVariantList{sent_change::map(operation.category, operation.path, operation.values, false)});
		return out;
	}
	// The same for one that did not succeed; without any answer it says what was sent. typed:
	// what an Apply of several values sent, by their places in the Field.
	static QVariantMap endOf(const Logged& operation, const ins::OperationResult& result, const QHash<QString, QString>& typed = {})
	{
		const auto end = unsuccessfulEnd(result);
		auto out = outcomeOf(operation, end.outcome, timed(operation, end.words));
		if (result.status != cl::Status::OutcomeUnknown)
			return out;
		QVariantMap values;
		if (operation.category == 1 && typed.size() > 1)
			for (auto at = typed.cbegin(); at != typed.cend(); ++at)
				values.insert(operation.path + memberSuffix(at.key()), at.value());
		else if (operation.category == 1 && operation.values.startsWith(QLatin1String("= ")))
			values.insert(operation.path, operation.values.mid(2));
		auto change = sent_change::map(operation.category, operation.path, operation.values, true);
		change.insert(QStringLiteral("wrote"), values);
		out.insert(QStringLiteral("changes"), QVariantList{change});
		out.insert(QStringLiteral("why"), end.why);
		return out;
	}
	// An outcome's words with the time it took once it outlasted the
	// progress threshold (it showed as pending): "executed · 2.6 s".
	static QString timed(const Logged& operation, const QString& text)
	{
		const auto ms = operation.started.isValid() ? operation.started.elapsed() : 0;
		return ms < LogModel::progressThresholdMs ? text : text + QStringLiteral(" · ") + tookText(ms);
	}
	// The Batch's run: that it goes, or how it went. False when the provider went.
	bool tellBatch()
	{
		// A handler of the state that execute() told may have deleted it.
		if (!q)
			return false;
		const auto told = batch.told();
		const bool begins = told.outcome == OperationOutcome::None;
		if (begins && told.changes) {
			batchAction = {};
			batchAction.key = QStringLiteral("operation:%1").arg(++loggedSerial);
			batchAction.source = said("Batch");
			batchAction.started.start();
		}
		if (!batchAction.active())
			return true;
		auto outcome = outcomeOf(batchAction, told.outcome, begins ? told.text : timed(batchAction, told.text));
		outcome.insert(QStringLiteral("items"), told.items);
		if (!told.sent.isEmpty())
			outcome.insert(QStringLiteral("changes"), told.sent);
		if (!begins)
			batchAction = {};
		const QPointer<DynamicConfiguratorProvider> alive = q;
		Q_EMIT q->batchOutcome(outcome);
		return bool(alive);
	}
	// The outcomes of this turn, in order; false when the provider went.
	bool publishLogged()
	{
		const auto outcomes = std::exchange(logged, {});
		QPointer<DynamicConfiguratorProvider> alive = q;
		for (const auto& outcome : outcomes) {
			if (!alive)
				return false;
			Q_EMIT alive->operationOutcome(outcome);
		}
		return bool(alive);
	}
	// The selected endpoint's types: a Field's value or a request, and a
	// Service's response; for the tables' structure before anything is read
	// or called, and while an action runs.
	TypeId valueType = 0, responseType = 0;
	// When the values and the response on show were read or called,
	// "22:35:47"; and whether the last try since failed, so what shows is
	// from before it.
	QString valuesAt, responseAt;
	bool valuesFailed = false, responseFailed = false;
	// The response on show is from before the link ended.
	bool responseOld = false;
	// The selected request's bytes as it started: at the device's defaults
	// where it declares them, zero elsewhere. A request that still holds
	// them is no draft to lose; the editor's own dirty() compares with the
	// zero request and would ask to discard the defaults.
	QByteArray requestStart;
	// Of its values that somebody typed over: the texts they started with, by path.
	QHash<QString, QString> startTexts;
	void noteStart(const QModelIndex& index)
	{
		if (const auto path = values.pathOf(index); !startTexts.contains(path))
			startTexts.insert(path, values.data(index, ValueModel::EditorTextRole).toString());
	}
	QHash<QString, QString> changedTexts()
	{
		QHash<QString, QString> out;
		for (auto at = startTexts.cbegin(); at != startTexts.cend(); ++at)
			if (const auto now = values.data(values.indexOfPath(at.key()), ValueModel::EditorTextRole).toString(); now != at.value())
				out.insert(at.key(), now);
		return out;
	}
	// By path: more rows may be loaded by now than as it was sent.
	bool wentOut(const QHash<QString, QString>& texts) const
	{
		for (auto at = texts.cbegin(); at != texts.cend(); ++at)
			if (sent.texts.value(at.key()) != at.value())
				return false;
		return true;
	}
	QByteArray requestBytes() const
	{
		QByteArray bytes(int(workbenchPayloadBytes), Qt::Uninitialized);
		const auto copied =
		    state->view.copyDraft(std::as_writable_bytes(std::span{bytes.data(), std::size_t(bytes.size())}));
		if (copied.status != rt::Status::Ok)
			return {};
		bytes.truncate(int(copied.value));
		return bytes;
	}
	bool requestChanged() const
	{
		if (!state->view.editing())
			return false;
		const auto now = requestBytes();
		return now.isNull() ? state->view.dirty() : now != requestStart;
	}
	// A request at its start values beside what was typed before the break: not sent like
	// that by one press. Put in, or with a value of its own, it is.
	bool startsAnew() const { return typedBefore && category != 1 && !requestChanged(); }
	// The selected request's values set to the device's defaults where it
	// declares them, through the editor as a typed value is, never sent.
	void applyRequestDefaults()
	{
		const auto current = schema();
		if (!current.valid() || selection.isEmpty() || !state)
			return;
		value_limits::forEachDefault(current, selection, valueType,
		                             [&](const QString& row, const value_limits::Facts& found, std::uint32_t, TypeId) {
			                             const auto index = values.indexOfPath(row);
			                             const auto node = values.node(index);
			                             if (!node)
				                             return;
			                             const auto info = state->view.editorInfo(node.value);
			                             if (!info)
				                             return;
			                             bool parsed = false;
			                             if (detail::setScalarText(state->view, node.value, info.value.code,
			                                                       found.defaultText, parsed) == rt::Status::Ok &&
			                                 parsed)
				                             values.updateScalar(index);
		                             });
	}
	// The current device's schema, for the tables' structure: the Batch's
	// source has it, and the previews' registry; invalid when neither does.
	runtime::RuntimeSchema schema() const
	{
		if (binding) {
			if (const auto given = binding->schema(); given.valid())
				return given;
		}
		if (const auto own = batch.schema(); own.valid())
			return own;
		return previews && current() ? previews->schema() : runtime::RuntimeSchema{};
	}
	// The response's structure with "–" (before a call), or with the values
	// it showed (while a call runs, after one failed).
	void shapeResponse(const QHash<QString, QString>& shown = {})
	{
		if (category != 3)
			return;
		const auto known = shownSchema();
		if (known.type(responseType))
			responses.resetShape(known, responseType, ValueModel::Section::Response, shown);
		else
			responses.clear();
	}
	// A Field's table holding no values of the device now - not read yet, or
	// read before something changed it: its structure from its type, with
	// what was read last, muted, or "\u2013". One table before and after the
	// first read. Without the schema there are no rows, and Details shows the
	// Field's definition.
	void shapeValues()
	{
		if (category != 1)
			return;
		const auto known = shownSchema();
		if (!known.type(valueType))
			return;
		auto texts = heldValues;
		texts.insert(waiting.shown);
		values.resetShape(known, valueType, ValueModel::Section::Value, texts);
		markHeld();
		markWaiting();
	}
	void markHeld()
	{
		if (category == 1 && !heldValues.isEmpty())
			values.setStale(true, said("From the read at %1.").arg(valuesAt));
	}
	// The values typed and not on the device, over the ones read last: each
	// says so under it, with what was read - "device holds" is said only after
	// a read that followed (restoreWaiting).
	void markWaiting()
	{
		if (category != 1 || waiting.isEmpty())
			return;
		QSet<QString> paths;
		QHash<QString, QString> notes;
		for (auto at = waiting.typed.cbegin(); at != waiting.typed.cend(); ++at) {
			paths.insert(at.key());
			const auto unit = values.data(values.indexOfPath(at.key()), ValueModel::UnitRole).toString();
			const auto last = value_limits::spoken(heldValues.value(at.key()), unit);
			notes.insert(at.key(), waiting.sentAt.isEmpty()
			                           ? (last.isEmpty() ? said("Not applied") : said("Not applied · last read %1").arg(last))
			                       : last.isEmpty() ? said("Sent %1, no answer").arg(waiting.sentAt)
			                                        : said("Sent %1, no answer · last read %2").arg(waiting.sentAt, last));
		}
		values.setWaiting(paths);
		values.setNotes(notes);
	}
	// The values as the view holds them now.
	void showValues()
	{
		// A Field with no snapshot keeps the structure it shows; a draft sent
		// and not confirmed by a read gives way to what was read before it.
		const bool draft = std::exchange(draftFrozen, false);
		if (category == 1 && !state->view.snapshotInfo().ready && values.shape()) {
			if (draft)
				shapeValues();
			else
				markHeld();
			return;
		}
		values.resetSnapshot(state->view);
		if (values.rowCount() == 0)
			shapeValues();
	}
	// Whether the selected Field has been read, its values kept while it stays
	// selected and the connection lasts; their texts, taken only when a change
	// is about to take them from the view (a whole array's cost milliseconds);
	// and whether a write, a Command or a Service was accepted since.
	bool valuesKept = false;
	QHash<QString, QString> heldValues;
	void holdTexts()
	{
		if (category == 1 && valuesKept && !values.shape())
			heldValues = everyText(values);
	}
	// A draft begins; what was read is kept, should its write and the read
	// after it both not come.
	rt::Status beginDraft()
	{
		holdTexts();
		return state->view.beginEdit();
	}
	// A text into a value of the draft or the request. Nothing is told and an
	// unchanged draft is not closed yet: settleEdit(), once for all that were put.
	// Refused: this value takes none now. Invalid: the text is no value of it.
	enum class Put { Refused, Same, Set, Invalid };
	Put putText(const QModelIndex& index, const QString& text)
	{
		const bool request = category == 2 || category == 3;
		// A Field's draft is implicit: the first change opens it.
		const bool draft = state->view.editing();
		if (!request && !draft && !(category == 1 && state->view.canEdit()))
			return Put::Refused;
		const auto node = values.node(index);
		if (!node)
			return Put::Refused;
		if (text == values.data(index, ValueModel::EditorTextRole).toString()) {
			// Put back after a text that was no value: that one opened a draft too.
			invalid.remove(index.internalId());
			return Put::Same;
		}
		const auto info = request ? state->view.editorInfo(node.value) : state->view.info(node.value);
		if (!info)
			return Put::Refused;
		if (!request && !draft && beginDraft() != rt::Status::Ok)
			return Put::Refused;
		if (request)
			noteStart(index);
		bool parsed = false;
		const auto put = detail::setScalarText(state->view, node.value, info.value.code, text, parsed);
		if (!parsed || put != rt::Status::Ok) {
			invalid.insert(index.internalId());
			return Put::Invalid;
		}
		invalid.remove(index.internalId());
		updating = true;
		values.updateScalar(index);
		// An edit clears its cell's "Not applied" line, and the draft is the
		// user's again rather than the refused one (WL-9 C4).
		values.clearNote(index);
		applyRefused = false;
		updating = false;
		return Put::Set;
	}
	// A draft that no longer differs from the value read closes itself, and the
	// response of a request that changed is an earlier one's.
	void settleEdit(bool changed)
	{
		const bool request = category == 2 || category == 3;
		if (!request && state->view.editing() && !state->view.dirty() && invalid.isEmpty())
			state->view.cancelEdit();
		if (!changed)
			return;
		if (request)
			staleResponse();
		status = QStringLiteral("Local draft updated");
	}
	// Several values as one edit, by path; what they were before it.
	QVector<QPair<QString, QString>> putTogether(const QVector<QPair<QString, QString>>& texts)
	{
		QVector<QPair<QString, QString>> before;
		for (const auto& [path, text] : texts) {
			const auto index = values.indexOfPath(path);
			const auto held = values.data(index, ValueModel::EditorTextRole).toString();
			if (index.isValid() && putText(index, text) == Put::Set)
				before.append({path, held});
		}
		settleEdit(!before.isEmpty());
		return before;
	}
	// What the last reset to the defaults replaced, by path; gone with the next
	// change, and with every reset of the rows: an Apply, a Cancel, an Execute,
	// another endpoint.
	QVector<QPair<QString, QString>> replaced;
	bool changedSince = false;
	// Whether the Field's table shows a draft on its way to the device.
	bool draftFrozen = false;
	// The values as they show now, kept while an action runs: nothing in
	// them takes text, and they do not go away.
	void freezeValues()
	{
		const auto known = schema();
		if (!known.type(valueType) || values.rowCount() == 0) {
			values.clear();
			return;
		}
		values.resetShape(known, valueType, category == 1 ? ValueModel::Section::Value : ValueModel::Section::Request,
		                  values.shownTexts());
		draftFrozen = category == 1;
	}
	// The request sent last, for its unsent marks and a stale response.
	struct Sent {
		int category = 0;
		quint32 id = 0, session = 0;
		QHash<QString, QString> texts;
		QString at;
		QElapsedTimer timer;
	} sent;
	bool sentHere() const
	{
		return state && sent.category == category && sent.id == state->endpointId &&
		       sent.session == state->view.session() && !sent.texts.isEmpty();
	}
	// texts: the request's values as they were when it was submitted.
	void remember(QHash<QString, QString> texts)
	{
		sent.category = category;
		sent.id = state->endpointId;
		sent.session = state->view.session();
		sent.texts = std::move(texts);
		sent.at = clockText();
		sent.timer.start();
	}
	// After a reset of the request's values: they are marked against what was
	// sent, and a Service's response is stale once they differ.
	void markSent()
	{
		if (category != 2 && category != 3)
			return;
		if (sentHere())
			values.setBaseline(sent.texts);
		staleResponse();
	}
	void staleResponse()
	{
		// A response from a call before the one that failed, or from before
		// the link ended.
		if (category == 3 && (responseFailed || responseOld) && responses.rowCount() > 0 && !responseAt.isEmpty()) {
			responses.setStale(true, said("From the call at %1.").arg(responseAt));
			return;
		}
		const bool changed = category == 3 && sentHere() && values.unsentCount() > 0;
		responses.setStale(changed, changed ? said("From the call at %1, with %2; the values changed since.")
		                                          .arg(sent.at, values.baselineLine())
		                                    : QString{});
	}
	std::uint32_t writeSession = 0, commandSession = 0, serviceSession = 0;
	int category = 0;
	quint32 responseId = 0;
	PresentationOverlay presentation;
	QString presentationProblem;
	bool allowed = false, updating = false;
	QSet<quintptr> invalid;
	QMetaObject::Connection changed, destroyed;
	// The Device tree's watch boxes: what can be watched under each node,
	// a counter that moves when the tree changes, the Fields held as of a
	// membership count, and the last change setWatchMany made.
	WatchCoverage coverage;
	quint64 treeEpoch = 0;
	// Moves when the boxes become answerable or stop being so (a model update,
	// a connection, a Watchlist source), so a row that answered -1 asks again.
	quint64 availability = 0;
	bool available = false;
	QSet<quint64> heldKeys;
	quint64 heldMembership = ~quint64{0};
	// Where the Watchlist's changes go as steps (UR-1), and the target the
	// steps put their states back through: "watch.rows" by path ({at,
	// format}) and "watch.format" by path, "" for the Watchlist's own.
	QPointer<UndoHistory> undoHistory;
	// Made with the provider: it keeps this alive while a step is put back,
	// so a model notification that deletes the provider ends nothing early.
	std::unique_ptr<UndoFunctions> watchTarget;

	static QString formatWords(const QString& name)
	{
		if (name == QStringLiteral("hex"))
			return DynamicConfiguratorProvider::tr("in hex");
		if (name == QStringLiteral("dec"))
			return DynamicConfiguratorProvider::tr("in decimal");
		return DynamicConfiguratorProvider::tr("as Original");
	}

	// Rows in a step's words: "device.Voltage", "4 values of device.Config"
	// (values of one struct or array Field), "3 values".
	QString rowsWords(const QVector<QPair<QString, WatchKey>>& named) const
	{
		if (named.size() == 1)
			return named.first().first;
		std::optional<quint32> field;
		bool one = true;
		for (const auto& [path, key] : named) {
			if (watch_key::isUnresolved(key) || watch_key::isWhole(key) ||
			    (field && *field != watch_key::field(key))) {
				one = false;
				break;
			}
			field = watch_key::field(key);
		}
		const auto fieldPath = one && field && current() ? endpoints.fieldPath(*field) : QString{};
		return fieldPath.isEmpty()
		           ? DynamicConfiguratorProvider::tr("%L1 values").arg(named.size())
		           : DynamicConfiguratorProvider::tr("%L1 values of %2").arg(named.size()).arg(fieldPath);
	}

	// A row as a "watch.rows" fragment: its place, its own format, and
	// whether the device attached lacked it then - one put back that the
	// device lacks is said, unless it was a missing row already.
	QVariantMap rowFragment(int at, const std::optional<WatchNumberFormat>& format, WatchKey key) const
	{
		QVariantMap fragment{{QStringLiteral("at"), at},
		                     {QStringLiteral("format"), format ? watch_format::name(*format) : QString{}}};
		if (current() && watch_key::isUnresolved(key))
			fragment.insert(QStringLiteral("missing"), true);
		return fragment;
	}

	QString writtenWhole(const QStringList& paths) const;

	// A drop's key (section 16): set while a drop on the Plot adds its values
	// to the Watchlist, so that step and the Plot's merge into one Undo.
	QString dropKey;
	quint64 drops = 0;

	int recordWatch(const QString& text, const QString& kind, QVariantMap before, QVariantMap after,
	                const QString& mergeKey = {})
	{
		if (!undoHistory)
			return 0;
		return undoHistory->record(text, {UndoPart{watchTarget.get(), kind, std::move(before), std::move(after)}},
		                           mergeKey.isEmpty() ? dropKey : mergeKey);
	}

	// The rows [from, count) just added, as one step.
	int recordAdded(int from)
	{
		const auto* model = qobject_cast<const WatchlistModel*>(watch.model());
		if (!model || !undoHistory || from >= model->count())
			return 0;
		QVariantMap after;
		QVector<QPair<QString, WatchKey>> named;
		for (int row = from; row < model->count(); ++row) {
			const auto path = model->index(row, 0).data(WatchlistModel::NameRole).toString();
			after.insert(path, rowFragment(row, model->rowFormat(row), model->key(row)));
			named.push_back({path, model->key(row)});
		}
		return recordWatch(DynamicConfiguratorProvider::tr("Add %1 to the Watchlist").arg(rowsWords(named)),
		                   QStringLiteral("watch.rows"), {}, std::move(after));
	}

	// Paths typed with no device (WL-8): each well-formed one kept as a row
	// by its path, as a disconnect keeps rows, found on a device that has it;
	// one step. Answered as addWatchPaths, with offline: true.
	QVariantMap keepWatchPaths(const QStringList& lines, QVariantMap result)
	{
		result.insert(QStringLiteral("offline"), true);
		QVector<DynamicWatchlist::PathRow> kept;
		QSet<QString> seen;
		QVariantList paths, refused;
		int already = 0;
		const int from = watch.count();
		for (const auto& line : lines) {
			const auto path = path_grammar::pathOfLine(line);
			if (path.isEmpty())
				continue;
			const auto resolved = watch.resolvePath(path, false);
			if (!resolved.offline) {
				refused.append(QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("reason"), resolved.error}});
				continue;
			}
			if (seen.contains(path) || watch.unboundRow(path) >= 0) {
				++already;
				continue;
			}
			seen.insert(path);
			paths.append(path);
			kept.push_back({from + int(kept.size()), path});
		}
		result[QStringLiteral("missing")] = paths;
		result[QStringLiteral("refused")] = refused;
		result[QStringLiteral("already")] = already;
		if (kept.isEmpty())
			return result;
		const int room = WatchlistModel::maxRows - from;
		if (kept.size() > room) {
			result[QStringLiteral("status")] = QStringLiteral("capacity");
			result[QStringLiteral("message")] =
			    DynamicConfiguratorProvider::tr("These add %L1 values; the Watchlist has room for %L2 more of its %L3. Remove some first.")
			        .arg(kept.size())
			        .arg(room)
			        .arg(WatchlistModel::maxRows);
			return result;
		}
		bool put = false;
		{
			WatchRows::Changes held{rows};
			put = watch.putBack(kept);
		}
		if (!put) {
			result[QStringLiteral("status")] = QStringLiteral("refused");
			result[QStringLiteral("message")] = DynamicConfiguratorProvider::tr("The Watchlist is busy; try again in a moment.");
			return result;
		}
		result[QStringLiteral("serial")] = recordAdded(from);
		notify();
		return result;
	}

	// The rows' own formats by key, read before they go.
	QHash<WatchKey, std::optional<WatchNumberFormat>> formatsOf(const QSet<WatchKey>& keys) const
	{
		QHash<WatchKey, std::optional<WatchNumberFormat>> formats;
		const auto* model = qobject_cast<const WatchlistModel*>(watch.model());
		for (int row = 0; model && row < model->count(); ++row)
			if (keys.contains(model->key(row)))
				formats.insert(model->key(row), model->rowFormat(row));
		return formats;
	}

	// Rows just taken out, as one step: "Remove ..." or, all of them, "Clear".
	int recordRemoved(const QVector<WatchlistModel::Removed>& removed,
	                  const QHash<WatchKey, std::optional<WatchNumberFormat>>& formats, bool cleared = false)
	{
		if (!undoHistory || removed.isEmpty())
			return 0;
		QVariantMap before;
		QVector<QPair<QString, WatchKey>> named;
		for (const auto& row : removed) {
			before.insert(row.entry.name, rowFragment(row.row, formats.value(row.entry.key), row.entry.key));
			named.push_back({row.entry.name, row.entry.key});
		}
		return recordWatch(cleared ? DynamicConfiguratorProvider::tr("Clear the Watchlist")
		                           : DynamicConfiguratorProvider::tr("Remove %1 from the Watchlist").arg(rowsWords(named)),
		                   QStringLiteral("watch.rows"), std::move(before), {});
	}

	// Formats as a "watch.format" state: the Watchlist's under "", each path
	// with one of its own under its path.
	QVariantMap formatState(const QStringList& paths, bool list) const
	{
		QVariantMap state;
		if (list)
			state.insert(QString{}, watch_format::name(watchFormat));
		const auto formats = pathFormats();
		for (const auto& path : paths)
			if (const auto own = formats.constFind(path); own != formats.cend())
				state.insert(path, watch_format::name(own.value()));
		return state;
	}

	// Why the Watchlist's steps wait: the device's tree is being made again.
	QString watchBlocked() const
	{
		if (!q)
			return {};
		if (updating || (current() && (endpoints.changing() || !watch.canTellHoldable())))
			return DynamicConfiguratorProvider::tr("The device is changing; try again in a moment.");
		return {};
	}

	UndoOutcome applyWatch(const QString& kind, const QVariantMap& state, const QStringList& keys)
	{
		if (!q)
			return {UndoOutcome::Kind::Skipped, DynamicConfiguratorProvider::tr("the Watchlist is gone")};
		if (kind == QStringLiteral("watch.limits"))
			return applyLimits(state, keys);
		return kind == QStringLiteral("watch.format") ? applyFormats(state, keys) : applyRows(state, keys);
	}

	// The limits a step names, back as it says; every other path's stay.
	UndoOutcome applyLimits(const QVariantMap& state, const QStringList& keys)
	{
		for (const auto& key : keys) {
			if (const auto limit = state.contains(key) ? parseLimit(state.value(key)) : std::nullopt)
				limits.insert(key, *limit);
			else
				limits.remove(key);
		}
		limitsToTraces();
		notify();
		return {};
	}

	// The formats a step names, back as it says; every other path's stays.
	UndoOutcome applyFormats(const QVariantMap& state, const QStringList& keys)
	{
		auto formats = pathFormats();
		auto list = watchFormat;
		for (const auto& key : keys) {
			const auto named = watch_format::parse(state.value(key).toString());
			if (key.isEmpty())
				list = named.value_or(WatchNumberFormat::Original);
			else if (state.contains(key) && named)
				formats.insert(key, *named);
			else
				formats.remove(key);
		}
		{
			WatchRows::Changes held{rows};
			if (!putPathFormats(std::move(formats)))
				return {UndoOutcome::Kind::Blocked, {}};
		}
		putFormat(list);
		++formatRevision;
		notify();
		return {};
	}

	// The rows a step names, back as it says, by path: those it says are
	// absent taken out wherever they are now; those it says are there put
	// back at their places with their formats - found on the device attached,
	// kept by their path without one (WL-4c), and said when this device does
	// not have them.
	UndoOutcome applyRows(const QVariantMap& state, const QStringList& keys)
	{
		auto* model = qobject_cast<WatchlistModel*>(watch.model());
		if (!model)
			return {UndoOutcome::Kind::Skipped, DynamicConfiguratorProvider::tr("the Watchlist is gone")};
		const auto pathOf = [model](int row) { return model->index(row, 0).data(WatchlistModel::NameRole).toString(); };
		QHash<QString, int> rowOf;
		for (int row = 0; row < model->count(); ++row)
			rowOf.insert(pathOf(row), row);
		QSet<WatchKey> out;
		QVector<DynamicWatchlist::PathRow> in;
		QHash<QString, QString> formats;
		QSet<QString> wasMissing;
		QStringList gone, already;
		for (const auto& key : keys) {
			const auto found = rowOf.constFind(key);
			if (!state.contains(key)) {
				if (found != rowOf.cend())
					out.insert(model->key(found.value()));
				else
					gone << key;
				continue;
			}
			if (found != rowOf.cend()) {
				already << key;
				continue;
			}
			const auto fragment = state.value(key).toMap();
			in.push_back({fragment.value(QStringLiteral("at")).toInt(), key});
			formats.insert(key, fragment.value(QStringLiteral("format")).toString());
			if (fragment.value(QStringLiteral("missing")).toBool())
				wasMissing.insert(key);
		}
		if (in.size() > WatchlistModel::maxRows - model->count() + out.size())
			return {UndoOutcome::Kind::Skipped,
			        DynamicConfiguratorProvider::tr("the Watchlist has no room for them")};
		{
			WatchRows::Changes held{rows};
			if (!out.isEmpty() && watch.removeMany(out).isEmpty())
				return {UndoOutcome::Kind::Blocked, {}};
			if (!in.isEmpty()) {
				if (!watch.putBack(in))
					return {UndoOutcome::Kind::Blocked, {}};
				// Each row's own format, as it was: before it is found on the
				// device, which keeps it.
				for (int row = 0; row < model->count(); ++row) {
					const auto format = formats.constFind(pathOf(row));
					if (format != formats.cend() && watch_key::isUnresolved(model->key(row)))
						model->setRowFormat(row, watch_format::parse(format.value()));
				}
				if (current())
					watch.rebindRows();
			}
		}
		// Rows this device has not: kept by their path, and said.
		QStringList missing;
		if (current())
			for (int row = 0; row < model->count(); ++row)
				if (watch_key::isUnresolved(model->key(row)) && formats.contains(pathOf(row)) &&
				    !wasMissing.contains(pathOf(row)))
					missing << pathOf(row);
		notify();
		const int applied = static_cast<int>(out.size() + in.size());
		QStringList notes;
		const auto said = [&notes](const QStringList& paths, const char* one, const char* many) {
			if (paths.size() == 1)
				notes << DynamicConfiguratorProvider::tr(one).arg(paths.first());
			else if (paths.size() > 1)
				notes << DynamicConfiguratorProvider::tr(many).arg(paths.size());
		};
		said(missing, "%1 is not on this device; it is back as a missing row",
		     "%L1 values are not on this device; they are back as missing rows");
		said(already, "%1 is already watched", "%L1 values are already watched");
		said(gone, "%1 is no longer in the Watchlist", "%L1 values are no longer in the Watchlist");
		if (applied == 0)
			return {UndoOutcome::Kind::Skipped, notes.join(QStringLiteral("; "))};
		return {notes.isEmpty() ? UndoOutcome::Kind::Done : UndoOutcome::Kind::Partial, notes.join(QStringLiteral("; "))};
	}

	const QSet<quint64>& held()
	{
		if (heldMembership != watch.membership()) {
			heldKeys.clear();
			const auto held = watch.held();
			for (const auto id : held)
				heldKeys.insert(id);
			heldMembership = watch.membership();
		}
		return heldKeys;
	}

	// Built on first use after the tree changed: the Fields' ids collected in
	// one walk, the Watchlist asked once which it can hold, then the tree
	// walked once more into the coverage. Not built while the Watchlist cannot
	// tell, so an empty answer is never kept.
	void ensureCoverage()
	{
		if (coverage.built() || !current() || endpoints.changing() || !watch.canTellHoldable())
			return;
		QSet<quint32> fields;
		QVector<QModelIndex> stack{QModelIndex{}};
		while (!stack.isEmpty()) {
			const auto parent = stack.takeLast();
			for (int row = 0, rows = endpoints.rowCount(parent); row < rows; ++row) {
				const auto child = endpoints.index(row, 0, parent);
				if (endpoints.data(child, EndpointModel::IsEndpointRole).toBool()) {
					if (endpoints.data(child, EndpointModel::CategoryRole).toInt() == 1 &&
					    endpoints.data(child, EndpointModel::ReadableRole).toBool())
						fields.insert(endpoints.data(child, EndpointModel::EndpointIdRole).toUInt());
				} else if (endpoints.rowCount(child) > 0) {
					stack.push_back(child);
				}
			}
		}
		const auto answer = watch.holdable(fields);
		if (!answer)
			return;
		const auto& holdable = *answer;
		// A struct or array Field counts its values from the schema, opened or
		// not, so the walk stops at every endpoint.
		coverage.build(
		    endpoints,
		    [this, &holdable](const QModelIndex& index) -> std::optional<WatchCoverage::Holdable> {
			    if (!endpoints.data(index, EndpointModel::IsEndpointRole).toBool() ||
			        endpoints.data(index, EndpointModel::CategoryRole).toInt() != 1 ||
			        !endpoints.data(index, EndpointModel::ReadableRole).toBool())
				    return std::nullopt;
			    const auto id = endpoints.data(index, EndpointModel::EndpointIdRole).toUInt();
			    const auto found = holdable.constFind(id);
			    if (found == holdable.cend())
				    return std::nullopt;
			    return WatchCoverage::Holdable{watch_key::whole(id), endpoints.pathOf(index), found->leaves,
			                                   found->aggregate};
		    },
		    [this](const QModelIndex& index) {
			    return !endpoints.data(index, EndpointModel::IsEndpointRole).toBool();
		    });
	}

	void treeChanged()
	{
		coverage.reset();
		++treeEpoch;
	}

	explicit Impl(DynamicConfiguratorProvider* owner) : q(owner), watch(owner), plotWatch(owner)
	{
		const auto gone = [this] { replaced.clear(); };
		QObject::connect(&values, &ValueModel::modelReset, &values, gone);
		QObject::connect(&values, &ValueModel::refreshing, &values, gone);
	}

	bool current() const
	{
		return binding && binding->current() && state && !state->retired && state->view.isCurrent();
	}
	// Over which connection a request would go now, for a question to be held to.
	QString connectionText() const { return current() ? QString::number(state->serial) : QString{}; }

	// The device polling was started on.
	DeviceSaid pollDevice;
	// The device's name in the "+" rows' words; empty says "this device".
	QString deviceName;
	// The Modbus map as the session holds it, and its rows joined to the
	// schema they were read with (rebuilt when either changes).
	QString modbusState = QStringLiteral("absent"), modbusProblem;
	QByteArray modbusBytes;
	ProviderModbusMap* modbusFacet = nullptr;
	// UX-4e: the Plot's and the Batch's facets.
	ProviderPlotFeed* plotFacet = nullptr;
	ProviderBatchList* batchFacet = nullptr;
	ProviderDeviceTree* treeFacet = nullptr;
	ProviderTreeDrops* dropsFacet = nullptr;
	ProviderValueDeclarations* declarationsFacet = nullptr;
	ProviderEndpointDetails* detailsFacet = nullptr;
	ProviderWatchValues* watchFacet = nullptr;
	// What the tables of an endpoint are laid out by (tableForm), walked once
	// per endpoint: Details' and the Batch's item have one each.
	mutable QHash<QString, QVariantMap> forms;
	void declareForm(QVariantMap& info, const QString& endpoint, const rt::RuntimeSchema& known) const;
	// What the header says of the picked endpoint; and its last moment on this
	// link (keep), told to the panels first.
	QVariantMap info() const { return info(shownSchema()); }
	QVariantMap info(const runtime::RuntimeSchema& schema) const;
	void close();
	mutable modbus_rows::Map modbusMap;
	mutable quint64 modbusBuiltFor = 0;
	mutable bool modbusBuilt = false;

	modbus_rows::Map readModbusMap(const runtime::RuntimeSchema& known) const
	{
		return modbus_rows::read(known, {reinterpret_cast<const std::byte*>(modbusBytes.constData()),
		                                 std::size_t(modbusBytes.size())});
	}
	const modbus_rows::Map& modbusRows() const
	{
		const auto current = schema();
		const quint64 fingerprint = current.valid() ? current.fingerprint() : 0;
		if (!modbusBuilt || modbusBuiltFor != fingerprint) {
			modbusMap = modbusState == QLatin1String("known") && current.valid()
			                ? readModbusMap(current)
			                : modbus_rows::Map{};
			modbusBuiltFor = fingerprint;
			modbusBuilt = true;
		}
		return modbusMap;
	}
	// Polling that only a lost link stopped begins again on the same device (WL-8);
	// another one forgets it, and one that does not say which it is leaves it to a person.
	void resumeWatch()
	{
		// Again once it has said (recognize).
		if (current() && who.reading)
			return;
		syncPlotRows();
		if (!watch.resumes() || watch.active() || !watch.attached() || !current())
			return;
		const auto known = same(pollDevice, who);
		if (known != SameDevice::Yes) {
			watch.forgetResume(known == SameDevice::NotSaid
			                       ? said("Polling stopped with the connection. This device does not say which one it is: Start polls it")
			                       : QString{});
			return;
		}
		// Not beside a read of Details that began first: with the next turn (pollWatch).
		if (busy() || batch.pending())
			return;
		watch.begin(true);
		if (plotWatch.count() > 0)
			plotWatch.begin(true);
	}

	void present(bool notify = true)
	{
		const auto fingerprint = current() ? binding->fingerprint() : QString{};
		endpoints.setPresentation(presentation, fingerprint, notify);
		// The device's range, unit and default for the values and the
		// request (VL-1); a response's unit and range, by its type (VL-3).
		values.setLimits([this] { return shownSchema(); }, shows() ? selection : QString{}, notify);
		endpoints.setLimits([this] { return schema(); });
		responses.setReplyLimits([this] { return shownSchema(); }, notify);
		// What was kept past the link's end keeps its names and units too.
		const auto shownOf = current() || !kept ? fingerprint : kept->device;
		values.setPresentation(presentation, shownOf, category,
		                       current() && state ? state->endpointId : kept ? kept->id : 0,
		                       category == 1 ? QStringLiteral("value") : QStringLiteral("request"),
		                       notify);
		responses.setPresentation(presentation, shownOf, 3, responseId,
		                          QStringLiteral("response"), notify);
	}

	bool busy() const
	{
		return state && state->action != DynamicViewState::Action::None;
	}

	// Everything the panel does stays available while its Watchlist polls:
	// selecting, reading into Details, editing, writing, Commands, Services
	// and Batch. The Watchlist reads through the session's one ordered FIFO,
	// skips its tick while any of these is pending, and holds no part of this
	// view (a read never replaces the snapshot, a draft or a response). Other
	// panels on the same session could always do this; now this one can too.
	bool selectable() const
	{
		return current() && !busy() && !batch.active() && !updating && !endpoints.changing() &&
		       !values.changing() && !responses.changing();
	}

	bool mutate() const
	{
		return selectable() && allowed && binding->mutationsAllowed() && !state->staleData;
	}

	// Whether a Command or Service takes input, from its bound endpoint.
	bool takesInput(const EndpointEntry& entry) const
	{
		if (entry.category == 1)
			return false;
		if (!current() || !state)
			return entry.requestBytes > 0;
		if (entry.category == 2) {
			const auto bound = state->view.bindCommand(entry.id);
			return bound ? bound.endpoint.requestBytes() != 0 : entry.requestBytes > 0;
		}
		const auto bound = state->view.bindService(entry.id);
		return bound ? bound.endpoint.requestBytes() != 0 : entry.requestBytes > 0;
	}

	// No draft and no selection is used, so a stale Details view does not
	// stop it (a write from the Watchlist marks that view stale).
	// A request of type at its initial values: zero, false, an enum's first
	// name (RequestEditor::initialize, the one builder Details uses too).
	// A request's initial values with the device's defaults over them (VL-1).
	QByteArray withDefaults(QByteArray request, TypeId type, const QString& path) const
	{
		const auto current = batch.schema();
		if (!request.isEmpty() && current.valid())
			value_limits::writeDefaults(current, path, type,
			                            std::span{reinterpret_cast<std::byte*>(request.data()), std::size_t(request.size())});
		return request;
	}
	QByteArray initialRequest(TypeId type, std::size_t bytes) const
	{
		QByteArray out(qsizetype(bytes), '\0');
		if (bytes && wb::RequestEditor::initialize(batch.schema(), type,
		                                           std::span{reinterpret_cast<std::byte*>(out.data()), bytes}) !=
		                 rt::Status::Ok)
			return {};
		return out;
	}

	// A Batch row for an endpoint found by name or path (BA-1): a Field
	// read, or a write of a write-only one (or of any writable one when
	// write is asked: "path = value", WL-10b); a Command or a Service. A
	// request starts at its initial values (BA-4b).
	std::optional<BatchRow> pathRow(const EndpointEntry& entry, bool write = false) const
	{
		if (!selectable() || !state)
			return {};
		BatchRow row;
		row.id = entry.id;
		row.session = state->view.session();
		row.name = entry.path;
		if (entry.category == 1 && entry.readable && !write) {
			const auto bound = state->view.bindField(row.id);
			if (!bound)
				return {};
			row.operation = cl::Operation::FieldRead;
			row.responseType = bound.endpoint.responseType();
			row.responseBytes = bound.endpoint.responseBytes();
		} else if (entry.category == 1 && entry.writable) {
			const auto bound = state->view.bindField(row.id);
			if (!bound)
				return {};
			row.operation = cl::Operation::FieldWrite;
			row.requestType = bound.endpoint.responseType();
			row.request = initialRequest(row.requestType, bound.endpoint.responseBytes());
			row.startsFrom = QStringLiteral("zero");
			row.start = row.request;
			if (std::size_t(row.request.size()) != bound.endpoint.responseBytes())
				return {};
		} else if (entry.category == 2) {
			const auto bound = state->view.bindCommand(row.id);
			const auto bytes = bound ? bound.endpoint.requestBytes() : 0;
			if (!bound)
				return {};
			row.operation = cl::Operation::Command;
			row.requestType = bound.endpoint.requestType();
			if (bytes)
				row.request = withDefaults(initialRequest(row.requestType, bytes), row.requestType, row.name);
			if (std::size_t(row.request.size()) != bytes)
				return {};
		} else if (entry.category == 3) {
			const auto bound = state->view.bindService(row.id);
			const auto bytes = bound ? bound.endpoint.requestBytes() : 0;
			if (!bound)
				return {};
			row.operation = cl::Operation::Service;
			row.requestType = bound.endpoint.requestType();
			if (bytes)
				row.request = withDefaults(initialRequest(row.requestType, bytes), row.requestType, row.name);
			if (std::size_t(row.request.size()) != bytes)
				return {};
			row.responseType = bound.endpoint.responseType();
			row.responseBytes = bound.endpoint.responseBytes();
		} else
			return {};
		return row;
	}

	// The facts of a Batch item's endpoint, as its pane says them.
	QVariantMap itemInfo(const BatchRow& row) const
	{
		const int of = row.operation == cl::Operation::Command ? 2 : row.operation == cl::Operation::Service ? 3 : 1;
		return endpoints.endpoint(endpoints.endpointIndex(of, row.id));
	}

	QString history(const QString& value, std::uint32_t origin) const
	{
		return !value.isEmpty() && (!current() || origin != state->view.session())
		           ? said("%1 · before the connection dropped").arg(value)
		           : value;
	}
	// The same for Details' own outcomes, in plain words. With no connection
	// the panel's line says that they are from before it dropped.
	QString earlier(const QString& value, std::uint32_t origin) const
	{
		return !value.isEmpty() && current() && origin != state->view.session()
		           ? said("%1 · from an earlier connection").arg(value)
		           : value;
	}

	bool releasePreviewLeases()
	{
		// Rebinding one presentation must not retire the shared cache or the
		// other panels' leases. Each release can synchronously delete/rebind us.
		const auto revision = ++previewRevision;
		const auto views = std::move(previewViews);
		const QPointer<EndpointPreviews> cache = previews;
		for (const auto& view : views) {
			if (view && cache)
				cache->clearDemand(view);
			if (!q || previewRevision != revision)
				return false;
		}
		return q && previewRevision == revision;
	}

	// A Field's cells take text while it may be edited: read, writable and
	// changes allowed. The first change opens the draft (setScalarText).
	bool editOffered() const
	{
		return current() && category == 1 && allowed && binding->mutationsAllowed() &&
		       !state->staleData && (state->view.editing() || state->view.canEdit() || typing.reads);
	}

	void notify()
	{
		values.setEditOffer(editOffered());
		definitions.setSelection(current() ? QModelIndex(selectedIndex) : QModelIndex{});
		const auto* itemRow = batch.selectedRow();
		itemDefinitions.setSelection(current() && itemRow && !itemRow->historical &&
		                                     (itemRow->operation == cl::Operation::FieldRead ||
		                                      itemRow->operation == cl::Operation::FieldWrite)
		                                 ? endpoints.endpointIndex(1, itemRow->id)
		                                 : QModelIndex{});
		const bool now = current() && !updating && !endpoints.changing() && watch.canTellHoldable();
		if (now != available) {
			available = now;
			++availability;
		}
		// Whether a step can be taken may have changed with the device.
		if (undoHistory)
			undoHistory->refresh();
		if (const bool map = kept && !current() && !kept->modbus.isEmpty(); q && map != mapKept) {
			mapKept = map;
			Q_EMIT q->modbusMapChanged();
		}
		if (q)
			Q_EMIT q->stateChanged();
	}

	void sync()
	{
		if (updating)
			return;
		// The host must first receive its durable completion record. A permission
		// notification between native progress and poll cannot consume that record.
		if (state && !state->eventReported &&
		    (state->read || state->applied || state->commanded || state->serviced))
			return;
		if (writer && !writer->eventReported && (writer->read || writer->applied))
			return;
		updating = true;
		std::optional<bool> readDone, applyDone, watchWriteDone;
		bool continueWatchWrite = false;
		// A refused Apply's one read (WL-9 C4): asked for after this turn, and
		// its draft put back over the values it brings.
		bool rereadNow = false, restoreDraft = false, restoreRefused = false;
		// The Log's outcomes whose words wait for the values this turn shows.
		std::vector<Deferred> deferred;
		if (writer && writer->read) {
			writer->read.reset();
			writer->action = DynamicViewState::Action::None;
			continueWatchWrite = true;
		}
		if (writer && writer->applied) {
			const auto result = *writer->applied;
			writer->applied.reset();
			writer->action = DynamicViewState::Action::None;
			const bool written = result.writeCompleted && result.write.succeeded();
			watchWriteDone = written && result.refreshCompleted && result.refresh.operation.succeeded() &&
			                 result.refresh.published;
			const auto back = *watchWriteDone ? readBack() : QString{};
			// The outcome in words with its time, the values in the row's
			// format (WL-9 C5); the row shows it too: its write state, and a
			// refused text held in it (C4).
			auto* model = watchModel();
			const int row = writeRow();
			const auto shown = [&](const QString& text) {
				return model && row >= 0 ? model->shownFor(row, text) : text;
			};
			const auto at = clockText();
			const auto intended = shown(writeIntended);
			watchWriteAt = double(QDateTime::currentMSecsSinceEpoch());
			watchWriteEndedNs = WatchTimestamp::now().monotonicNs;
			watchWriteHolds = false;
			OperationOutcome rowOutcome = OperationOutcome::None;
			bool held = false;
			// The Log's kind of outcome and its words (LG-1); and whether the write itself did not succeed.
			OperationOutcome logResult = OperationOutcome::None;
			QString logText;
			bool failed = false;
			if (written && !back.isEmpty()) {
				const bool same = back == writeIntended;
				watchWrite = (same ? said("Wrote %1 · %2 = %3 · read back %4")
				                   : said("Wrote %1 · %2 = %3 · the device reads back %4"))
				                 .arg(at, writeName, intended, shown(back));
				watchWriteKind = same ? QStringLiteral("confirmed") : QStringLiteral("differs");
				rowOutcome = same ? OperationOutcome::Done : OperationOutcome::Differs;
				logResult = same ? OperationOutcome::Done : OperationOutcome::Differs;
				logText = (same ? said("written · read back %1") : said("written · the device reads back %1"))
				              .arg(shown(back));
			} else if (written) {
				const auto why = !result.refreshCompleted                  ? status_words::why(cl::Status::Timeout)
				                 : !result.refresh.operation.succeeded() ? whyText(result.refresh.operation)
				                                                         : status_words::why(cl::Status::CodecError);
				watchWrite = said("Wrote %1 · %2 = %3 · not read back: %4").arg(at, writeName, intended, why);
				watchWriteKind = QStringLiteral("unconfirmed");
				rowOutcome = OperationOutcome::Unknown;
				logResult = OperationOutcome::Unknown;
				logText = said("written · not read back: %1").arg(why);
			} else if (writeLeaf && (result.write.status == cl::Status::PayloadFull ||
			                         result.write.status == cl::Status::BufferTooSmall)) {
				watchWrite = said("Not written · %1 is larger than one write, so a value in it can't be written on its own.")
				                 .arg(endpoints.fieldPath(writeId));
				watchWriteKind = QStringLiteral("refused");
				logResult = OperationOutcome::Refused;
				logText = said("not written · %1 is larger than one write").arg(endpoints.fieldPath(writeId));
			} else if (const auto end = unsuccessfulEnd(result.write); end.outcome == OperationOutcome::Unknown) {
				watchWrite = said("Write not confirmed %1 · %2 = %3 · %4").arg(at, writeName, intended, end.why);
				watchWriteKind = QStringLiteral("unconfirmed");
				rowOutcome = OperationOutcome::Unknown;
				watchWriteHolds = true;
				logResult = OperationOutcome::Unknown;
				logText = end.words;
				failed = true;
			} else {
				const auto why = whyText(result.write);
				watchWrite = said("Write refused %1 · %2 = %3 · %4").arg(at, writeName, intended, why);
				watchWriteKind = QStringLiteral("refused");
				watchWriteHolds = true;
				held = model && row >= 0 &&
				       model->setHeld(row, writeTyped, said("Refused: %1").arg(why), QStringLiteral("refused"),
				                      binding ? who : DeviceSaid{});
				logResult = end.outcome;
				logText = end.words;
			}
			if (model && row >= 0) {
				model->setWriteOutcome(row, rowOutcome);
				// A write that went out drops what the row held; a refusal
				// replaces it.
				if (!held && watchWriteKind != QStringLiteral("refused"))
					model->dropHeld(row);
			}
			if (watchAction.active()) {
				// The value as written, in the row's format.
				watchAction.values = QStringLiteral("= ") + intended;
				logged.push_back(failed ? endOf(watchAction, result.write) : outcomeOf(watchAction, logResult, timed(watchAction, logText)));
				watchAction = {};
			}
		}
		// What the writer view reported is consumed: its mark is cleared, so a
		// later progress pass with nothing new does not synchronise again.
		if (writer)
			writer->dirty = false;
		std::optional<std::pair<bool, bool>> commandDone, serviceDone;
		// The Watchlist, the Plot and the Batch hear which values may be others now.
		const auto tellChanged = [this] {
			const auto written = std::exchange(state->staleFields, {});
			const bool everything = std::exchange(state->staleAll, false) || written.empty();
			watch.dataChanged(written, everything);
			plotWatch.dataChanged(written, everything);
			batch.invalidateValues();
		};
		// A read under an open cell, which is put back over what it brings; and one more after it.
		bool typed = false, readOn = false;
		if (state) {
			if (state->read) {
				const auto result = *state->read;
				typed = std::exchange(typing.reads, false);
				// Changed once more while it was on its way: the next one brings that.
				if (typed && state->staleData && std::exchange(state->keepDraft, false)) {
					tellChanged();
					state->draftOutdated = state->staleData = false;
				}
				state->read.reset();
				state->action = DynamicViewState::Action::None;
				const auto snapshot = state->view.snapshotInfo();
				readDone = current() && !state->staleData && result.published && snapshot.ready &&
				           snapshot.revision == result.revision;
				status =
				    *readDone ? QStringLiteral("Read complete") : operationText(result.operation);
				// The read after a refused Apply: the status line keeps the
				// refusal. What was typed goes back over what any read brings;
				// a read that does not come leaves it waiting for the next.
				const bool quiet = std::exchange(rereadRefused, false);
				restoreDraft = *readDone && !waiting.isEmpty();
				restoreRefused = quiet && !typed && waiting.sentAt.isEmpty();
				if (*readDone) {
					valuesAt = clockText();
					valuesFailed = false;
					if (!quiet) {
						finished(said("Read %1 · took %L2 ms").arg(valuesAt).arg(took()), false);
						readValuesSaid();
					}
				} else if (!result.operation.succeeded()) {
					valuesFailed = true;
					if (!quiet)
						unsuccessful(result.operation);
				}
				// It did not come: the edit waits for the next one, and says so.
				if (typed && !*readDone)
					waiting.outdated = !waiting.isEmpty();
			}
			if (state->applied) {
				const auto result = *state->applied;
				state->applied.reset();
				state->action = DynamicViewState::Action::None;
				// Read back into a view the link's end took: nothing shows it.
				applyDone = result.writeCompleted && result.write.succeeded() &&
				            result.refreshCompleted && result.refresh.operation.succeeded() &&
				            result.refresh.published && current();
				writeAttention = !*applyDone;
				write = *applyDone ? QStringLiteral("Applied - confirmed by fresh Field read")
				        : result.writeCompleted && result.write.succeeded()
				            ? QStringLiteral("Applied - readback unconfirmed")
				            : operationText(result.write);
				status = write;
				if (*applyDone) {
					valuesAt = clockText();
					valuesFailed = false;
					finished(said("Applied %1 · read back").arg(valuesAt), false);
					readValuesSaid();
				} else if (result.writeCompleted && result.write.succeeded()) {
					finished(said("Applied %1 · not read back").arg(clockText()), false);
				} else if (result.writeCompleted && result.write.status == cl::Status::Ok && !answeredInDoubt(result.write)) {
					// The device refused the Field's write as a whole and does
					// not say which value it disliked (WL-9 C4): said once here,
					// no cell blamed; the draft stays and the Field is read once.
					const auto why = valuesWhyText(result.write);
					finished(said("Apply refused %1 · %2").arg(clockText(), why), true);
					rereadNow = !waiting.isEmpty();
				} else {
					// With no result of the write, its status says what became of it.
					unsuccessful(result.write);
					rereadNow = !waiting.isEmpty();
					if (lostAs(result.write) == Lost::Unknown)
						waiting.sentAt = sentAt;
				}
				if (!rereadNow)
					waiting = {};
				saidLate(*applyDone);
				if (action.active()) {
					auto operation = std::exchange(action, {});
					const bool one = operation.count == 1;
					const auto counted = one ? QString{} : QCoreApplication::translate("DynamicConfiguratorProvider", " · %n values", nullptr, operation.count);
					if (*applyDone) {
						if (one)
							deferred.push_back({operation, OperationOutcome::Done, {}, Deferred::Fill::ReadBack});
						else
							logged.push_back(outcomeOf(operation, OperationOutcome::Done,
							                           timed(operation, said("written%1 · read back").arg(counted))));
					} else if (result.writeCompleted && result.write.succeeded()) {
						logged.push_back(outcomeOf(operation, OperationOutcome::Unknown,
						                           timed(operation, said("written%1 · not read back").arg(counted))));
					} else if (result.writeCompleted && result.write.status == cl::Status::Ok && !answeredInDoubt(result.write)) {
						const auto why = one ? whyText(result.write) : valuesWhyText(result.write);
						operation.text = timed(operation, said("refused · %1").arg(why));
						logged.push_back(outcomeOf(operation, OperationOutcome::Refused, operation.text));
						// The read after it says what the device holds (WL-9 C4).
						if (one && rereadNow)
							refusedAction = operation;
					} else {
						logged.push_back(endOf(operation, result.write, waiting.typed));
					}
				}
			}
			if (state->commanded) {
				const auto result = *state->commanded;
				state->commanded.reset();
				state->action = DynamicViewState::Action::None;
				command = status = operationText(result);
				commandAttention = !result.executed();
				commandDone = {result.executed(), result.accepted()};
				if (result.executed())
					finished(said("Executed %1 · took %L2 ms").arg(clockText()).arg(took()), false);
				else if (result.accepted())
					finished(said("Executed %1 · accepted · took %L2 ms").arg(clockText()).arg(took()), false,
					         said("Accepted means the device took the Command, not that it finished."));
				else
					unsuccessful(result);
				saidLate(result.executed() || result.accepted());
				if (action.active()) {
					const auto operation = std::exchange(action, {});
					noteDoubt(operation, result, state->submittedSession);
					// Accepted is not confirmed finished: a doubt.
					logged.push_back(result.executed() ? outcomeOf(operation, OperationOutcome::Done,
					                                               timed(operation, said("executed")))
					                 : result.accepted()
					                     ? outcomeOf(operation, OperationOutcome::Accepted,
					                                 timed(operation, said("accepted · not confirmed finished")))
					                     : endOf(operation, result));
				}
			}
			if (state->serviced) {
				const auto result = *state->serviced;
				state->serviced.reset();
				state->action = DynamicViewState::Action::None;
				serviceDone = {result.operation.succeeded(), result.published};
				if (result.operation.succeeded()) {
					responseAt = clockText();
					responseFailed = responseOld = false;
					finished(said("Called %1 · took %L2 ms").arg(responseAt).arg(took()), false);
				} else {
					responseFailed = true;
					unsuccessful(result.operation);
				}
				saidLate(result.operation.succeeded());
				serviceAttention = !result.operation.succeeded() ||
				                   (!result.published &&
				                    (result.valueStatus != integration::dynamic::ValueStatus::NoValue ||
				                     result.modelStatus != ins::ModelStatus::Ok));
				service = status = result.operation.succeeded()
				                       ? result.published
				                             ? QStringLiteral("Completed - response published")
				                             : QStringLiteral("Completed - value status %1")
				                                   .arg(static_cast<unsigned>(result.valueStatus))
				                       : operationText(result.operation);
				if (action.active()) {
					const auto operation = std::exchange(action, {});
					const auto ms = operation.started.isValid() ? operation.started.elapsed() : 0;
					noteDoubt(operation, result.operation, state->submittedSession);
					// A Service always says how long it took: its answer is the point.
					if (result.operation.succeeded() && result.published)
						deferred.push_back({operation, OperationOutcome::Done, said("called · %1").arg(tookText(ms)),
						                    Deferred::Fill::Response});
					else if (result.operation.succeeded())
						logged.push_back(outcomeOf(operation, OperationOutcome::Unknown,
						                           said("called · %1 · the response could not be read").arg(tookText(ms))));
					else
						logged.push_back(endOf(operation, result.operation));
				}
			}
			if (!current()) {
				// Only a provider that is gone stops here: one rebound while
				// its leases were released still retires, and still announces
				// the outcomes it has already taken off the queue.
				if (!releasePreviewLeases() && !q) {
					updating = false;
					return;
				}
				watch.retire();
				plotWatch.retire();
				batch.retire();
				// A disconnect breaks every line on the Plot.
				traces.breakAll(WatchTraces::PauseReason::Disconnected);
				allowed = false;
				settleKept();
				forget();
				values.clear();
				responses.clear();
				endpoints.clear();
				showKept();
			} else if (state->dirty) {
				if (state->staleData) {
					// Polling goes on and reads again at once; a stopped list
					// shows its values as stale.
					// A write marks the Fields it wrote; a Command or a Service
					// may have changed anything.
					const bool kept = std::exchange(state->keepDraft, false);
					const bool outdated = std::exchange(state->draftOutdated, false);
					tellChanged();
					readOn = std::exchange(typing.next, false);
					if (kept) {
						// A draft and typed arguments stay as they are (a row's
						// write does not discard them); when the Field written
						// is the draft's, the status line says so.
						if (outdated)
							status = QStringLiteral(
							    "The device value changed since this draft was made - Apply writes over it");
						// The draft is the user's, not data gone stale: Apply and
						// Execute stay what they were.
						state->staleData = false;
						watchWroteLast = false;
					} else {
						// The structure stays: a Field's with what was read,
						// muted, a request's and a response's with "\u2013".
						changedSince = valuesKept;
						if (category == 1 && schema().type(valueType)) {
							shapeValues();
						} else {
							values.clear();
							if (category == 2 || category == 3) {
								const auto known = schema();
								if (known.type(valueType))
									values.resetShape(known, valueType, ValueModel::Section::Request);
							}
						}
						shapeResponse();
						invalid.clear();
						status = watchWroteLast
						             ? QStringLiteral("A Watchlist write changed device data - read again")
						             : QStringLiteral(
						                   "Data changed in another panel - read or prepare arguments again");
						watchWroteLast = false;
					}
				} else {
					// What showed before, for the cells that changed and for
					// a failed action's table, which keeps it.
					const auto responseBefore = responses.shownTexts();
					if ((readDone.value_or(false) && !restoreDraft) || applyDone.value_or(false))
						values.noteUpdate();
					if (serviceDone && serviceDone->first)
						responses.noteUpdate();
					// A refused Apply's draft stays in view, as sent, until
					// the read after it (WL-9 C4). The same Field read again
					// takes its new values in place: a reset made the table
					// delete its rows a turn later, and a frame drawn in
					// between showed them beside the new root (DT-2).
					if (!rereadNow && !(readDone.value_or(false) && (!restoreDraft || typed) && !applyDone &&
					                    values.refreshSnapshot(state->view)))
						showValues();
					if (category == 1 && !rereadNow && (readDone.value_or(false) || applyDone.value_or(false))) {
						valuesKept = values.rowCount() > 0 && !values.shape();
						heldValues.clear();
						changedSince = false;
						if (typedBefore)
							typedBefore->held = std::all_of(typedBefore->texts.keyValueBegin(), typedBefore->texts.keyValueEnd(), [this](const auto& text) {
								return values.data(values.indexOfPath(text.first), ValueModel::EditorTextRole).toString() == text.second;
							});
					}
					responses.resetServiceResponse(state->view);
					values.dropUpdate();
					responses.dropUpdate();
					if (typed)
						typing.put = waiting.typed;
					if (restoreDraft)
						restoreWaiting(restoreRefused);
					if (std::exchange(typing.again, false) && typed && readDone.value_or(false)) {
						holdTypedOn();
						readOn = true;
					}
					// A read that failed: the values from before, marked so.
					if (valuesFailed)
						markHeld();
					if (category == 3 && (responseId != state->endpointId || responses.rowCount() == 0))
						shapeResponse(responseFailed && responseId == state->endpointId ? responseBefore
						                                                                 : QHash<QString, QString>{});
					markSent();
				}
			}
			state->dirty = false;
		}
		for (auto& item : deferred) {
			if (item.fill == Deferred::Fill::ReadBack) {
				// The value the device read back, as Details now shows it.
				const auto back = values.shownTexts().value(item.operation.member);
				item.text = timed(item.operation, back.isEmpty() ? said("written · read back")
				                                                 : said("written · read back %1").arg(back));
			} else if (item.fill == Deferred::Fill::Response) {
				// "(2, 3) → 6": the request as sent, then what came back.
				const auto answer = responses.callLine(responses.shownTexts(), true);
				if (!answer.isEmpty())
					item.operation.values = item.operation.values.isEmpty()
					                            ? QStringLiteral("→ ") + answer
					                            : item.operation.values + QStringLiteral(" → ") + answer;
			}
			logged.push_back(outcomeOf(item.operation, item.result, item.text));
		}
		updating = false;
		// A write, Command or Service may have changed watched values: the
		// Watchlist reads them again now rather than on its next tick.
		if (applyDone && state) {
			watch.wake(state->endpointId);
			plotWatch.wake(state->endpointId);
		} else if (commandDone || serviceDone) {
			watch.wake();
			plotWatch.wake();
		}
		if (watchWriteDone.has_value())
			rereadWritten();
		if (continueWatchWrite)
			submitWatchWrite();
		if (rereadNow || readOn)
			readRefused();
		if (readOn) {
			typing.reads = state && state->action == DynamicViewState::Action::Read;
			waiting.outdated = !typing.reads && !waiting.isEmpty();
			if (typing.reads)
				values.setRereading();
		}
		QPointer<DynamicConfiguratorProvider> alive = q;
		notify();
		if (alive && readDone)
			Q_EMIT alive->readFinished(*readDone);
		if (alive && applyDone)
			Q_EMIT alive->applyFinished(*applyDone);
		if (alive && commandDone)
			Q_EMIT alive->commandFinished(commandDone->first, commandDone->second);
		if (alive && serviceDone)
			Q_EMIT alive->serviceFinished(serviceDone->first, serviceDone->second);
		if (alive && watchWriteDone)
			Q_EMIT alive->watchWriteFinished(*watchWriteDone);
		if (alive)
			publishLogged();
	}

	// The written value in the writer's current snapshot: the Field itself,
	// or the value the leaf's steps lead to.
	std::optional<ins::NodeHandle> nodeOf() const
	{
		if (!writer)
			return std::nullopt;
		const auto& view = writer->view;
		auto node = view.root();
		if (!node)
			return std::nullopt;
		auto handle = node.value;
		if (writeLeaf)
			for (std::size_t step = 0; step < writeLeaf->depth; ++step) {
				const auto next = view.child(handle, writeLeaf->steps[step].index);
				if (!next)
					return std::nullopt;
				handle = next.value;
			}
		return handle;
	}

	// The value read back after a write, as the editor writes numbers.
	QString readBack() const
	{
		const auto node = nodeOf();
		if (!node)
			return {};
		const auto scalar = writer->view.scalar(*node);
		return scalar ? std::visit([](const auto& number) { return detail::scalarEditorText(number); },
		                           scalar.value.value)
		              : QString{};
	}

	// The one read after a refused Apply (WL-9 C4): its values are what the
	// device holds; the draft goes back over them (restoreWaiting).
	void readRefused()
	{
		// The link ended with it: what was typed waits for the next read.
		if (!state || !current() || category != 1)
			return;
		auto target = state;
		const auto submitted = state->view.refresh([target](const ins::ReadResult& value) noexcept {
			target->read = value;
			target->dirty = true;
		});
		if (!submitted) {
			updating = true;
			draftFrozen = false;
			shapeValues();
			updating = false;
			return;
		}
		state->action = DynamicViewState::Action::Read;
		state->staleData = false;
		state->submittedSession = state->view.session();
		state->sequence = submitted.handle.sequence;
		state->eventReported = false;
		rereadRefused = true;
		if (binding)
			binding->requestSubmitted();
	}

	// What was typed back over the values just read: each edited value keeps
	// its text, live, with "Not applied · device holds 3" under it; the
	// unedited ones show what the device holds. The read answers what became
	// of a write no answer came to, and the status line says it.
	void restoreWaiting(bool turnedDown)
	{
		const auto from = std::exchange(waiting, {});
		const auto& draft = from.typed;
		const auto refused = std::exchange(refusedAction, {});
		if (draft.isEmpty() || category != 1 || !state || beginDraft() != rt::Status::Ok)
			return;
		const auto device = values.shownTexts();
		// The refused value's Log line says what the device holds instead,
		// in its place: "refused · the device does not take this value · it
		// holds 3" (LG-1).
		if (const auto held = device.value(refused.member); refused.active() && !held.isEmpty())
			logged.push_back(
			    outcomeOf(refused, OperationOutcome::Refused, refused.text + QStringLiteral(" · ") + said("it holds %1").arg(held)));
		QHash<QString, QString> notes;
		for (auto it = draft.cbegin(); it != draft.cend(); ++it) {
			const auto index = values.indexOfPath(it.key());
			const auto node = values.node(index);
			if (!index.isValid() || !node)
				continue;
			const auto info = state->view.info(node.value);
			if (!info)
				continue;
			bool parsed = false;
			if (detail::setScalarText(state->view, node.value, info.value.code, it.value(), parsed) != rt::Status::Ok ||
			    !parsed)
				continue;
			values.updateScalar(index);
			// The number with its unit, as a sentence says it (VL-3 U5).
			const auto held = value_limits::spoken(device.value(it.key()), values.data(index, ValueModel::UnitRole).toString());
			notes.insert(it.key(), held.isEmpty() ? said("Not applied")
			                                      : said("Not applied · device holds %1").arg(held));
		}
		const bool holds = !state->view.dirty();
		if (!from.sentAt.isEmpty())
			finished((holds ? said("No answer to the write sent %1. Read again %2: the device holds it")
			                : said("No answer to the write sent %1. Read again %2: the device holds other values"))
			             .arg(from.sentAt, valuesAt),
			         false, {}, !holds);
		// The device holds every value of the draft already: nothing to keep.
		if (holds) {
			state->view.cancelEdit();
			return;
		}
		values.setNotes(notes);
		applyRefused = turnedDown || !from.sentAt.isEmpty();
	}

	// "Writing device.Config.Gain = 345…", the value in the row's format.
	QString writingText() const
	{
		const auto* model = watchModel();
		const int row = writeRow();
		return said("Writing %1 = %2…").arg(writeName, model && row >= 0 ? model->shownFor(row, writeIntended) : writeIntended);
	}

	// A row write that stops before the device answers: why, in words ("the
	// Field could not be read first").
	void failWatchWrite(const QString& reason)
	{
		if (writer && writer->view.editing())
			writer->view.cancelEdit();
		watchWrite = writeName + QStringLiteral(" not written: ") + reason;
		watchWriteKind = QStringLiteral("refused");
		watchWriteAt = double(QDateTime::currentMSecsSinceEpoch());
		watchWriteHolds = false;
		if (auto* model = watchModel(); model && writeRow() >= 0)
			model->setWriteOutcome(writeRow(), OperationOutcome::None);
		if (watchAction.active())
			logged.push_back(outcomeOf(std::exchange(watchAction, {}), OperationOutcome::Refused,
			                           said("not written · %1").arg(reason)));
		QPointer<DynamicConfiguratorProvider> alive = q;
		notify();
		if (alive)
			Q_EMIT alive->watchWriteFinished(false);
		if (alive)
			publishLogged();
	}

	// The device holds the value already - another program wrote it, a slider
	// came back to its place: nothing is sent, and nothing was refused.
	void watchHoldsAlready()
	{
		writer->view.cancelEdit();
		auto* model = watchModel();
		const int row = writeRow();
		const auto shown = model && row >= 0 ? model->shownFor(row, writeIntended) : writeIntended;
		watchWrite = said("Nothing to write %1 · %2 is %3 already").arg(clockText(), writeName, shown);
		watchWriteKind = QStringLiteral("confirmed");
		watchWriteAt = double(QDateTime::currentMSecsSinceEpoch());
		watchWriteEndedNs = WatchTimestamp::now().monotonicNs;
		watchWriteHolds = false;
		if (model && row >= 0) {
			model->setWriteOutcome(row, OperationOutcome::Done);
			model->dropHeld(row);
		}
		if (watchAction.active()) {
			watchAction.values = QStringLiteral("= ") + shown;
			logged.push_back(outcomeOf(std::exchange(watchAction, {}), OperationOutcome::Done,
			                           said("the device holds it already · nothing was sent")));
		}
		// The row may still show what was there before.
		rereadWritten();
		QPointer<DynamicConfiguratorProvider> alive = q;
		notify();
		if (alive)
			Q_EMIT alive->watchWriteFinished(true);
		if (alive)
			publishLogged();
	}

	// After any finished write attempt (confirmed, refused or of unknown
	// outcome) the row shows the device's value: read it again at once
	// while a cycle runs, otherwise read the list once, quietly (WL-9
	// C4): the write left every value stale, and that read is not the
	// operator's, so it is not counted in the pace.
	void rereadWritten()
	{
		if (watch.active())
			watch.wake(writeId);
		else
			watch.readQuietly();
		if (plotWatch.active())
			plotWatch.wake(writeId);
	}

	// Second step of a row write: the writer view has read the Field; make an
	// exact draft of the new value and write it with a confirming read.
	void submitWatchWrite()
	{
		// The connection ending between the read and the write is not a
		// missing permission: the words say which.
		if (!writer || writer->retired || !current() || !binding || !binding->current()) {
			failWatchWrite(QStringLiteral("the connection ended"));
			return;
		}
		if (!allowed || !binding->mutationsAllowed()) {
			failWatchWrite(QStringLiteral("changes are not allowed now"));
			return;
		}
		auto& view = writer->view;
		const auto snapshot = view.snapshotInfo();
		if (!snapshot.ready || view.beginEdit() != rt::Status::Ok) {
			failWatchWrite(QStringLiteral("the Field could not be read first"));
			return;
		}
		bool parsed = false;
		auto set = rt::Status::TypeMismatch;
		const auto node = nodeOf();
		if (!node) {
			failWatchWrite(QStringLiteral("the Field changed since it was watched"));
			return;
		}
		if (const auto info = view.info(*node)) {
			set = detail::setScalarText(view, *node, info.value.code, writeText, parsed);
			writeIntended = detail::canonicalText(info.value.code, writeText).value_or(QString{});
		}
		if (!parsed || set != rt::Status::Ok) {
			// Why, in words: the type's range for a number past it (WL-3b).
			const auto why = writeType.valid() ? watch_format::encode(writeText, writeType, writeForm).error : QString{};
			failWatchWrite(why.isEmpty() ? QStringLiteral("\"") + writeText + QStringLiteral("\" is not a valid value") : why);
			return;
		}
		if (!view.dirty()) {
			watchHoldsAlready();
			return;
		}
		auto target = writer;
		// A row's write: the Field's own rows go stale; a draft and typed
		// arguments in other views stay.
		const DynamicConfiguratorBinding::WriteScope scope(binding, writeId, writer.get(), true);
		const auto submitted = view.apply([target](const wb::ApplyResult& value) noexcept {
			target->applied = value;
			target->dirty = true;
		});
		if (!submitted) {
			failWatchWrite(QStringLiteral("refused %1").arg(static_cast<unsigned>(submitted.status)));
			return;
		}
		writer->action = DynamicViewState::Action::Apply;
		writer->submittedSession = view.session();
		writer->sequence = submitted.handle.sequence;
		writer->eventReported = false;
		if (binding)
			binding->requestSubmitted();
		watchWrite = writingText();
		watchWriteKind = QStringLiteral("writing");
		watchWroteLast = true;
		if (binding)
			binding->mutationAccepted(writer);
		notify();
	}
};

DynamicConfiguratorProvider::DynamicConfiguratorProvider(DynamicConfiguratorBinding* binding,
                                                         QObject* parent)
    : PanelProvider(parent), d(std::make_shared<Impl>(this))
{
	d->item = new BatchItemDetails(this);
	d->modbusFacet = new ProviderModbusMap(this);
	d->plotFacet = new ProviderPlotFeed(this, &d->traces);
	d->batchFacet = new ProviderBatchList(this);
	d->treeFacet = new ProviderDeviceTree(this);
	d->dropsFacet = new ProviderTreeDrops(this, &d->traces);
	d->declarationsFacet = new ProviderValueDeclarations(this);
	d->detailsFacet = new ProviderEndpointDetails(this);
	d->watchFacet = new ProviderWatchValues(this);
	connect(this, &DynamicConfiguratorProvider::stateChanged, this, &PanelProvider::changed);
	d->definitions.setSourceModel(&d->endpoints);
	d->itemDefinitions.setSourceModel(&d->endpoints);
	// A Field's members for its definition where no previews are set: the
	// host's schema, through the binding (setSchemaSource).
	d->endpoints.setSchemaSource([weak = std::weak_ptr<Impl>(d)] {
		const auto p = weak.lock();
		return p && p->binding ? p->binding->schema() : runtime::RuntimeSchema{};
	});
	std::weak_ptr<Impl> weak = d;
	d->watchTarget = std::make_unique<UndoFunctions>(
	    [weak](const QString& kind, const QVariantMap& state, const QStringList& keys) {
		    const auto p = weak.lock();
		    return p ? p->applyWatch(kind, state, keys) : UndoOutcome{UndoOutcome::Kind::Skipped, {}};
	    },
	    [weak] {
		    const auto p = weak.lock();
		    return p ? p->watchBlocked() : QString{};
	    });
	d->watch.setNotify(
	    [weak] {
		    if (auto p = weak.lock())
			    p->notify();
	    },
	    [weak] {
		    const auto p = weak.lock();
		    // Only an operation in flight (or a model update) holds the
		    // Watchlist; an open draft, Field or request, does not: a watch
		    // read never touches it.
		    return !p || p->busy() || p->updating;
	    });
	// The device going unbinds the rows under new keys (WL-4c); the row a write is in flight for
	// must still be found when its outcome arrives, or it stays writing for ever.
	d->watch.setRowKeyObserver([weak](WatchKey from, WatchKey to) {
		if (const auto p = weak.lock(); p && p->writeKey == from)
			p->writeKey = to;
	});
	d->watch.setCompletionObserver([weak](const WatchFrame& frame) {
		if (const auto p = weak.lock(); p && p->q) {
			p->feedTraces(frame);
			Q_EMIT p->q->watchCompleted(frame);
		}
	});
	d->plotWatch.setNotify(
	    [weak] {
		    if (auto p = weak.lock())
			    p->notify();
	    },
	    [weak] {
		    const auto p = weak.lock();
		    return !p || p->busy() || p->updating;
	    });
	d->plotWatch.setPushAllowed(false);
	d->plotWatch.setCompletionObserver([weak](const WatchFrame& frame) {
		if (const auto p = weak.lock(); p && p->q) {
			p->feedTraces(frame);
			Q_EMIT p->q->plotReadCompleted(frame);
		}
	});
	connect(&d->traces, &WatchTraces::plottedChanged, this, [weak] {
		if (const auto p = weak.lock())
			p->syncPlotRows();
	});
	// A value inside a struct or array Field is written by writing its whole
	// Field, which one write must hold.
	d->watch.setWritable([weak](WatchKey key) {
		const auto p = weak.lock();
		const auto field = watch_key::field(key);
		return p && p->endpoints.fieldWritable(field) &&
		       (watch_key::isWhole(key) || p->endpoints.fieldWireBytes(field) <= workbenchPayloadBytes);
	});
	d->watch.setWriteRefusal([weak](WatchKey key) -> QString {
		const auto p = weak.lock();
		const auto field = watch_key::field(key);
		if (!p || watch_key::isWhole(key) || !p->endpoints.fieldWritable(field))
			return {};
		return tr("%1 is larger than one write, so a value in it can't be written on its own.")
		    .arg(p->endpoints.fieldPath(field));
	});
	d->batch.setNotify(
	    [weak] {
		    if (auto p = weak.lock())
			    p->notify();
	    },
	    [weak] {
		    const auto p = weak.lock();
		    return !p || p->busy() || p->updating;
	    },
	    [weak] {
		    const auto p = weak.lock();
		    return p && p->allowed && p->binding && p->binding->mutationsAllowed();
	    },
	    [weak] {
		    if (auto p = weak.lock(); p && p->q)
		    {
			    p->watch.wake();
			    p->plotWatch.wake();
			    if (p->tellBatch())
				    Q_EMIT p->q->batchFinished();
		    }
	    });
	// Any change of the tree's shape makes the watch boxes' coverage stale.
	const auto treeChanged = [weak] {
		if (auto p = weak.lock())
			p->treeChanged();
	};
	connect(&d->endpoints, &QAbstractItemModel::modelReset, this, treeChanged);
	// Opening a struct or an array adds its value rows; the boxes count values
	// from the schema, so nothing they cover changed.
	const auto rowsChanged = [treeChanged](const QModelIndex& parent) {
		if (parent.isValid() && (parent.data(EndpointModel::IsEndpointRole).toBool() ||
		                         parent.data(EndpointModel::PreviewChildRole).toBool()))
			return;
		treeChanged();
	};
	connect(&d->endpoints, &QAbstractItemModel::rowsInserted, this,
	        [rowsChanged](const QModelIndex& parent, int, int) { rowsChanged(parent); });
	connect(&d->endpoints, &QAbstractItemModel::rowsRemoved, this,
	        [rowsChanged](const QModelIndex& parent, int, int) { rowsChanged(parent); });
	connect(&d->endpoints, &QAbstractItemModel::rowsMoved, this, treeChanged);
	connect(&d->endpoints, &QAbstractItemModel::layoutChanged, this, treeChanged);
	setBinding(binding);
}

DynamicConfiguratorProvider::~DynamicConfiguratorProvider()
{
	d->q.clear();
	++d->previewRevision;
	QObject::disconnect(d->previewSourceChanged);
	const auto views = std::move(d->previewViews);
	const QPointer<EndpointPreviews> cache = d->previews;
	for (const auto& view : views)
		if (view && cache) cache->clearDemand(view);
	if (d->state)
		d->state->retire();
	if (d->writer)
		d->writer->retire();
	QObject::disconnect(d->changed);
	QObject::disconnect(d->destroyed);
}

void DynamicConfiguratorProvider::setBinding(DynamicConfiguratorBinding* binding)
{
	auto p = d;
	QPointer<DynamicConfiguratorProvider> alive(this);
	QPointer<DynamicConfiguratorBinding> target(binding);
	if (p->updating || (binding == p->binding && (!p->state || !p->state->retired)))
		return;
	if (binding && binding->thread() != thread())
		return;
	// Taken from a device still there: what Details shows is kept as when the
	// binding retires by itself.
	if (p->current()) {
		p->close();
		if (!alive)
			return;
	}
	if (!p->releasePreviewLeases())
		return;
	p->watch.retire();
	p->plotWatch.retire();
	p->batch.retire();
	// The time until another binding reads is a gap in every curve, however this one went.
	if (p->binding)
		p->traces.breakAll(WatchTraces::PauseReason::Disconnected);
	if (!alive)
		return;
	// Host replacement settles the old owner first. Never move accepted work to
	// a different binding. A caller may retry attachment after the old completion.
	if (p->busy() || (p->writer && p->writer->action != DynamicViewState::Action::None)) {
		p->desired = binding;
		if (p->state)
			p->state->retire();
		if (p->writer)
			p->writer->retire();
		return;
	}
	if (p->state)
		p->state->retire();
	if (p->writer)
		p->writer->retire();
	QObject::disconnect(p->changed);
	QObject::disconnect(p->destroyed);
	p->updating = true;
	p->settleKept();
	p->forget();
	p->values.clear();
	p->responses.clear();
	p->endpoints.clear();
	if (!alive)
		return;
	p->state.reset();
	p->writer.reset();
	p->binding = target;
	p->desired = target;
	p->allowed = false;
	// Kept until the same device is back; another one starts empty.
	if (target && target->current() && p->kept) {
		p->awaiting = std::exchange(p->kept, std::nullopt);
		p->awaiting->here = false;
	}
	if (target) {
		// A text typed while the one before had not said which one it is: it never will.
		if (auto* model = p->watchModel()) {
			auto gone = p->who;
			gone.reading = false;
			model->nameHeld(gone);
		}
		// Nothing told since the last binding: a device that does not say.
		p->whoTold = p->next.has_value();
		p->who = std::exchange(p->next, std::nullopt).value_or(DeviceSaid{});
		p->device = p->who.description = target->fingerprint();
		p->state = target->acquire();
		if (p->state) {
			p->state->losing = [weak = std::weak_ptr(p)] {
				const auto held = weak.lock();
				return held && held->outdate();
			};
			p->state->closing = [weak = std::weak_ptr(p)] {
				if (const auto held = weak.lock())
					held->close();
			};
		}
		p->writer = target->acquire();
		p->present(false);
		std::weak_ptr<Impl> weak = p;
		p->changed = connect(target, &DynamicConfiguratorBinding::changed, alive, [weak] {
			if (auto state = weak.lock()) {
				state->sync();
				if (state->q && !state->busy() &&
				    (state->desired != state->binding ||
				     (state->state && state->state->retired && state->binding &&
				      state->binding->current())))
					state->q->setBinding(state->desired);
			}
		});
		p->destroyed = connect(target, &QObject::destroyed, alive, [weak] {
			if (auto state = weak.lock())
				state->sync();
		});
		if (p->state)
			p->endpoints.rebuild(p->state->view);
		// A host's own schema (setSchemaSource, given before its providers
		// are made) where no previews give one: the endpoints' types and
		// sizes (the rebuild took them), and the values' enum choices.
		if (p->state && !p->previews) {
			const auto given = target->schema();
			if (given.valid()) {
				p->values.setSchemaMetadata(given);
				p->responses.setSchemaMetadata(given);
			}
		}
	}
	// Connected and idle, the status says nothing: the panels say what to do.
	p->status = p->current() ? QString() : QStringLiteral("Not connected");
	p->present();
	if (!p->current())
		p->showKept();
	p->updating = false;
	p->recognize();
	if (p->publishLogged())
		p->notify();
}

void DynamicConfiguratorProvider::setDeviceIdentity(const QString& id, const QString& name, bool reading)
{
	setDeviceIdentity(DeviceSaid{.id = id, .name = name, .reading = reading, .keeps = !name.isEmpty()});
}

void DynamicConfiguratorProvider::setDeviceIdentity(const DeviceSaid& told)
{
	const auto& [id, name, description, reading, keeps] = told;
	Q_UNUSED(description)
	auto p = d;
	auto& who = p->who;
	// The device that is here says once which one it is, and may change its name after that.
	// All else is of the next one: what is kept of this one stays under its own ID.
	if (!p->current() || (p->whoTold && !who.reading && who.id != id)) {
		p->next = told;
		return;
	}
	p->next.reset();
	const bool said = (!std::exchange(p->whoTold, true) || who.reading) && !reading;
	who.reading = reading;
	who.id = id;
	who.keeps = keeps;
	if (!name.isEmpty())
		who.name = name;
	if (!said)
		return;
	// Started, or typed in a row, before it had said which one it is.
	if (p->watch.active())
		p->pollDevice = who;
	if (auto* model = p->watchModel())
		model->nameHeld(who);
	p->recognize();
	(void)p->publishLogged();
}

bool DynamicConfiguratorProvider::setPresentation(const QByteArray& json)
{
	auto p = d;
	if (!canSetPresentation())
		return false;
	auto overlay = p->presentation;
	if (!overlay.replace(json, p->presentationProblem)) {
		p->notify();
		return false;
	}
	setPresentationOverlay(overlay);
	return true;
}

bool DynamicConfiguratorProvider::canSetPresentation() const
{
	return !d->updating && !d->endpoints.changing() && !d->values.changing() &&
	       !d->responses.changing();
}

void DynamicConfiguratorProvider::setPresentationOverlay(const PresentationOverlay& overlay)
{
	auto p = d;
	if (p->updating)
		return;
	p->updating = true;
	p->presentation = overlay;
	p->forms.clear(); // a presentation renames rows
	p->presentationProblem.clear();
	p->present();
	p->updating = false;
	p->notify();
}

QString DynamicConfiguratorProvider::presentationProblem() const
{
	return d->presentationProblem;
}

QAbstractItemModel* DynamicConfiguratorProvider::endpoints() const
{
	return &d->endpoints;
}

// A type with no array anywhere in it: its table is laid out from the left and
// may have the endpoint's facts beside it (DE-3). A void has no rows.
static bool compactType(const runtime::RuntimeSchema& schema, TypeId id, int depth = 0)
{
	const auto* type = schema.type(id);
	if (!type || depth > 32)
		return false;
	switch (type->kind) {
		case TypeKind::Void:
		case TypeKind::Scalar:
		case TypeKind::Enum:
			return true;
		case TypeKind::Struct:
			for (const auto& part : schema.members(id))
				if (!compactType(schema, part.typeId, depth + 1))
					return false;
			return true;
		default:
			return false;
	}
}

// The widest a table of these types gets (DE-3): every row of it, folded or
// not, and the longest text a value of its type has. Taken from the types, so
// no read, edit, fold or drag moves what stands beside the table.
class WidestTexts {
public:
	WidestTexts(const runtime::RuntimeSchema& schema, const PresentationOverlay& overlay, const QVariantMap& info)
	    : schema_(schema), overlay_(overlay), fingerprint_(info.value(QStringLiteral("fingerprint")).toString()),
	      category_(info.value(QStringLiteral("category")).toInt()), id_(info.value(QStringLiteral("id")).toUInt())
	{
	}

	// A table whose first row is the type itself (a Field's, a value that is
	// no structure), or, headed, whose rows are its members. path names a
	// request's or a Field's values, reply a response's.
	void table(TypeId type, const QString& name, bool headed, const std::string& path, bool reply)
	{
		reply_ = reply;
		replyType_ = type;
		role_ = reply ? QStringLiteral("response") : category_ == 1 ? QStringLiteral("value") : QStringLiteral("request");
		const auto* shown = schema_.type(type);
		if (!shown || shown->kind == TypeKind::Void)
			return;
		row(type, name, {}, path, headed && shown->kind == TypeKind::Struct ? -1 : 0);
	}

	// Nothing for a structure too large to walk: its facts stand above it.
	void into(QVariantMap& out) const
	{
		if (budget_ == 0)
			return;
		QVariantList names;
		for (auto level : names_) {
			// A name far shorter than the longest cannot be the widest.
			std::sort(level.begin(), level.end(), [](const QString& a, const QString& b) { return a.size() > b.size(); });
			QStringList most;
			for (const auto& name : std::as_const(level)) {
				if (name.size() * 4 < level.front().size() || most.size() == 32)
					break;
				if (!most.contains(name))
					most << name;
			}
			names << QVariant(most);
		}
		out.insert(QStringLiteral("widestNames"), names);
		out.insert(QStringLiteral("widestValue"), value_);
		out.insert(QStringLiteral("widestUnit"), unit_);
		out.insert(QStringLiteral("widestType"), type_);
	}

private:
	static void longer(QString& of, const QString& text)
	{
		if (text.size() > of.size())
			of = text;
	}

	void row(TypeId id, const QString& name, const QVariantList& steps, const std::string& path, int depth)
	{
		const auto* type = schema_.type(id);
		if (!type || budget_ == 0)
			return;
		--budget_;
		const auto hints = overlay_.hints(fingerprint_, category_, id_, role_, steps);
		if (depth >= 0) {
			while (names_.size() <= depth)
				names_.append(QStringList{});
			names_[depth] << hints.displayName(name);
			longer(type_, schema_text::typeText(schema_, id));
		}
		if (type->kind == TypeKind::Struct) {
			for (const auto& member : schema_.members(id)) {
				const auto text = schema_text::text(member.name);
				auto under = steps;
				under.append(text);
				const auto bytes = text.toUtf8().toStdString();
				row(member.typeId, text, under, path.empty() ? bytes : path + "." + bytes, depth + 1);
			}
			return;
		}
		const auto facts = reply_ ? value_limits::replyFacts(schema_, replyType_, path) : value_limits::facts(schema_, path);
		longer(unit_, facts.unit);
		const auto say = [&](const QString& text) { return facts.unit.isEmpty() ? hints.displayValue(text) : text; };
		const auto* number = type->kind == TypeKind::Enum ? schema_.type(type->relatedTypeId) : type;
		const QString digits(digitsOf(number ? number->scalarCode : ScalarCode::Bool), QLatin1Char('0'));
		if (type->kind != TypeKind::Enum) {
			longer(value_, say(digits));
			return;
		}
		// "Idle (0)"; and a code the device has no name for, "255 (unknown)".
		for (const auto& entry : schema_.enumEntries(id)) {
			const auto code = number ? detail::scalarEditorBits(entry.codeBits, number->scalarCode) : QString{};
			longer(value_, say(schema_text::text(entry.name) + QStringLiteral(" (") + code + QLatin1Char(')')));
		}
		longer(value_, say(digits + QStringLiteral(" (unknown)")));
	}

	// How many characters a number takes at most: "-1.17549435e-38" for f32.
	static int digitsOf(ScalarCode code)
	{
		using Code = ScalarCode;
		switch (code) {
			case Code::Bool: return 5;
			case Code::U8: return 3;
			case Code::S8: return 4;
			case Code::U16: return 5;
			case Code::S16: return 6;
			case Code::U32: return 10;
			case Code::S32: return 11;
			case Code::F32: return 15;
			case Code::F64: return 24;
			default: return 20;
		}
	}

	static constexpr int rowsAtMost = 4096;
	const runtime::RuntimeSchema& schema_;
	const PresentationOverlay& overlay_;
	QString fingerprint_, role_;
	int category_;
	quint32 id_;
	bool reply_ = false;
	TypeId replyType_{};
	int budget_ = rowsAtMost;
	QVector<QStringList> names_;
	QString value_, unit_, type_;
};

// The longest text the Range column can hold for an endpoint, from its types
// alone: the request's and the reply's values at any depth, an array by one
// element. Empty when no value declares a range; the panel's column then is not.
static QString widestRange(const runtime::RuntimeSchema& schema, const QVariantMap& info,
                           const QString& endpoint)
{
	QString widest;
	const auto note = [&widest](const value_limits::Facts& facts) {
		if (const auto text = value_limits::rangeShort(facts); text.size() > widest.size())
			widest = text;
	};
	// reply 0: a request's value, named by its path; else a member of the
	// reply's type, which no path names.
	const auto walk = [&](const auto& self, TypeId type, const std::string& at, TypeId reply,
	                      int depth) -> void {
		const auto* shown = schema.type(type);
		if (!shown || depth > 32)
			return;
		if (!at.empty())
			note(reply ? value_limits::replyFacts(schema, reply, at)
			           : value_limits::facts(schema, at));
		if (shown->kind == TypeKind::Struct) {
			for (const auto& member : schema.members(type)) {
				const auto name = std::string(schema_text::text(member.name).toUtf8().constData());
				self(self, member.typeId, at.empty() ? name : at + "." + name, reply, depth + 1);
			}
		} else if (shown->kind == TypeKind::Array && shown->elementCount > 0) {
			self(self, shown->relatedTypeId, at + "[0]", reply, depth + 1);
		}
	};
	const auto category = info.value(QStringLiteral("category")).toInt();
	walk(walk, TypeId(info.value(QStringLiteral("typeId")).toUInt()), endpoint.toStdString(), 0, 0);
	if (category == 3) {
		const auto response = TypeId(info.value(QStringLiteral("responseTypeId")).toUInt());
		walk(walk, response, {}, response, 0);
	}
	return widest;
}

// What the tables of an endpoint are laid out by, from its types alone, so no
// value that arrives moves them.
static QVariantMap tableForm(const runtime::RuntimeSchema& schema, const QVariantMap& info, const QString& endpoint,
                             const PresentationOverlay& overlay)
{
	QVariantMap out;
	const int category = info.value(QStringLiteral("category")).toInt();
	const auto type = TypeId(info.value(QStringLiteral("typeId")).toUInt());
	const auto response = TypeId(info.value(QStringLiteral("responseTypeId")).toUInt());
	const bool compact = compactType(schema, type) && (category != 3 || compactType(schema, response));
	out.insert(QStringLiteral("compactForm"), compact);
	if (const auto range = widestRange(schema, info, endpoint); !range.isEmpty())
		out.insert(QStringLiteral("widestRange"), range);
	if (!compact)
		return out;
	WidestTexts widest{schema, overlay, info};
	widest.table(type, category == 1 ? info.value(QStringLiteral("name")).toString() : QStringLiteral("Request"), category != 1,
	             endpoint.toStdString(), false);
	if (category == 3)
		widest.table(response, QStringLiteral("Response"), true, {}, true);
	widest.into(out);
	return out;
}

void DynamicConfiguratorProvider::Impl::declareForm(QVariantMap& info, const QString& endpoint,
                                                    const rt::RuntimeSchema& known) const
{
	if (!known.valid() || endpoint.isEmpty() || !info.contains(QStringLiteral("typeId")))
		return;
	const auto key = QString::number(known.fingerprint()) + QLatin1Char('|') +
	                 info.value(QStringLiteral("category")).toString() + QLatin1Char('|') +
	                 endpoint;
	auto found = forms.constFind(key);
	if (found == forms.cend()) {
		if (forms.size() >= 16)
			forms.clear();
		found = forms.insert(key, tableForm(known, info, endpoint, presentation));
	}
	info.insert(*found);
}

QVariantMap DynamicConfiguratorProvider::selectionInfo() const
{
	return d->current() ? d->info() : d->kept ? d->kept->info : QVariantMap{};
}

QVariantMap DynamicConfiguratorProvider::Impl::info(const runtime::RuntimeSchema& schema) const
{
	auto info = endpoints.endpoint(selectedIndex);
	declareForm(info, selection, schema);
	// A Field's range, unit and default as Details' header says them (VL-1).
	if (category == 1 && !selection.isEmpty() && schema.valid()) {
		const auto path = selection.toUtf8();
		const auto segments = value_limits::headerSegments(
		    value_limits::facts(schema, std::string_view(path.constData(), std::size_t(path.size()))));
		if (!segments.isEmpty())
			info.insert(QStringLiteral("limits"), segments);
	}
	return info;
}

void DynamicConfiguratorProvider::Impl::close()
{
	watch.setNamed(!who.id.isEmpty());
	// A cell's open editor is closed by its panel first: what is no value of
	// the type goes back to what stood there.
	const auto guard = q;
	if (guard && category != 0)
		Q_EMIT guard->detailsClosing();
	if (guard)
		keep();
}
QAbstractItemModel* DynamicConfiguratorProvider::definitions() const { return &d->definitions; }
QModelIndex DynamicConfiguratorProvider::definitionRootIndex() const { return d->definitions.rootIndex(); }

bool DynamicConfiguratorProvider::previewsSupported() const
{
	return d->previews && d->previews->current();
}

int DynamicConfiguratorProvider::previewIntervalMs() const
{
	return d->previews ? d->previews->interval() : EndpointPreviews::intervalDefaultMs;
}

void DynamicConfiguratorProvider::setPreviewIntervalMs(int ms)
{
	if (!d->previews || d->previews->interval() == std::clamp(ms, int(EndpointPreviews::intervalMinimumMs),
	                                                           int(EndpointPreviews::intervalMaximumMs)))
		return;
	d->previews->setInterval(ms);
	d->notify();
}

void DynamicConfiguratorProvider::readPreviewsNow()
{
	if (d->previews)
		d->previews->readNow();
}

void DynamicConfiguratorProvider::setEndpointPreviews(EndpointPreviews* previews)
{
	auto p = d;
	const auto revision = ++p->previewRevision;
	const QPointer<DynamicConfiguratorProvider> alive(this);
	const QPointer<EndpointPreviews> target(previews);
	QObject::disconnect(p->previewSourceChanged);
	const auto views = std::move(p->previewViews);
	const QPointer<EndpointPreviews> previous = p->previews;
	for (const auto& view : views) {
		if (view && previous) previous->clearDemand(view);
		if (!alive || p->previewRevision != revision) return;
	}
	p->previews = target;
	p->endpoints.setPreviews(target);
	if (!alive || p->previewRevision != revision) return;
	if (target) {
		const auto sourceChanged = [weak = std::weak_ptr<Impl>(p)] {
			if (auto state = weak.lock(); state && state->q) {
				const auto schema = state->previews ? state->previews->schema() : runtime::RuntimeSchema{};
				state->values.setSchemaMetadata(schema);
				if (state->q) state->responses.setSchemaMetadata(schema);
				if (state->q) state->notify();
			}
		};
		p->previewSourceChanged = connect(target, &EndpointPreviews::sourceChanged, this, sourceChanged);
		sourceChanged();
	}
}

bool DynamicConfiguratorProvider::setPreviewDemand(QObject* view, const QVariantList& indexes)
{
	auto p = d;
	if (!p->previews || !p->current() || !view || indexes.size() > EndpointPreviews::demandLimit)
		return false;
	QList<quint32> ids;
	for (const auto& item : indexes) {
		if (!item.canConvert<QModelIndex>()) continue;
		const auto id = p->endpoints.previewDemandField(item.value<QModelIndex>());
		if (id.isValid() && !ids.contains(id.toUInt())) ids.append(id.toUInt());
	}
	p->previewViews.removeIf([](const auto& item) { return item.isNull(); });
	if (!p->previewViews.contains(view)) p->previewViews.append(view);
	return p->previews->setDemand(view, ids);
}

void DynamicConfiguratorProvider::clearPreviewDemand(QObject* view)
{
	auto p = d;
	if (p->previews) p->previews->clearDemand(view);
	p->previewViews.removeIf([view](const auto& item) { return !item || item == view; });
}

QAbstractItemModel* DynamicConfiguratorProvider::values() const
{
	return &d->values;
}

QAbstractItemModel* DynamicConfiguratorProvider::responses() const
{
	return &d->responses;
}

QAbstractItemModel* DynamicConfiguratorProvider::batchItems() const
{
	return d->batch.model();
}

QObject* DynamicConfiguratorProvider::batchItem() const
{
	return d->item;
}

bool DynamicConfiguratorProvider::batchSupported() const
{
	return d->batch.supported();
}

bool DynamicConfiguratorProvider::batchPending() const
{
	return d->batch.pending();
}

bool DynamicConfiguratorProvider::canExecuteBatch() const
{
	return d->batch.canExecute();
}

int DynamicConfiguratorProvider::batchCount() const
{
	return d->batch.count();
}

int DynamicConfiguratorProvider::batchSelection() const
{
	return d->batch.selection();
}

QString DynamicConfiguratorProvider::batchStatus() const
{
	return d->batch.status();
}

bool DynamicConfiguratorProvider::batchAttention() const
{
	return d->batch.attention();
}

QVariantList DynamicConfiguratorProvider::batchTransfers() const
{
	const auto transfers = d->batch.transfers();
	const auto limits = d->batch.transferLimits();
	QVariantList out;
	const int total = int(transfers.size());
	for (int at = 0; at < total; ++at) {
		const auto& transfer = transfers[std::size_t(at)];
		const int last = transfer.first + transfer.count;
		const auto time = transfer.at > 0 ? QDateTime::fromMSecsSinceEpoch(transfer.at).toString(QStringLiteral("HH:mm:ss.zzz"))
		                                  : QString{};
		QString state, stateText;
		switch (transfer.state) {
			case BatchTransfer::State::Draft:
				state = QStringLiteral("draft");
				stateText = QString(QChar(0x2013));
				break;
			case BatchTransfer::State::Waiting:
				state = QStringLiteral("waiting");
				stateText = QString(QChar(0x2013));
				break;
			case BatchTransfer::State::Sending:
				state = QStringLiteral("sending");
				stateText = tr("sending…");
				break;
			case BatchTransfer::State::Done:
				state = QStringLiteral("done");
				stateText = tr("done %1").arg(time);
				break;
			case BatchTransfer::State::Stopped:
				state = QStringLiteral("stopped");
				stateText = tr("stopped");
				break;
			case BatchTransfer::State::NotSent:
				state = QStringLiteral("notSent");
				stateText = tr("not sent");
				break;
		}
		// Why it ends there, for the header's tooltip.
		QString why;
		switch (transfer.end) {
			case BatchTransfer::End::Last:
				why = tr("Transfer %L1 ends with the last item.").arg(at + 1);
				break;
			case BatchTransfer::End::Items:
				why = tr("Transfer %L1 ends at item %L2: the device takes %L3 items in one transfer.")
				          .arg(at + 1)
				          .arg(last)
				          .arg(limits ? limits->items : 0);
				break;
			case BatchTransfer::End::Request:
				why = tr("Transfer %L1 ends at item %L2: its request would pass the device's %L3 bytes.")
				          .arg(at + 1)
				          .arg(last)
				          .arg(limits ? limits->requestBytes : 0);
				break;
			case BatchTransfer::End::Reply:
				why = tr("Transfer %L1 ends at item %L2: its reply would pass the device's %L3 bytes.")
				          .arg(at + 1)
				          .arg(last)
				          .arg(limits ? limits->replyBytes : 0);
				break;
			case BatchTransfer::End::Resume:
				why = tr("Transfer %L1 ends at item %L2: the run after it was executed from item %L3.")
				          .arg(at + 1)
				          .arg(last)
				          .arg(last + 1);
				break;
		}
		out.push_back(QVariantMap{{QStringLiteral("index"), at + 1},
		                          {QStringLiteral("first"), transfer.first + 1},
		                          {QStringLiteral("last"), last},
		                          {QStringLiteral("count"), transfer.count},
		                          {QStringLiteral("state"), state},
		                          {QStringLiteral("stateText"), stateText},
		                          {QStringLiteral("at"), time},
		                          {QStringLiteral("why"), why}});
	}
	return out;
}

QVariantMap DynamicConfiguratorProvider::batchLimits() const
{
	const auto limits = d->batch.transferLimits();
	if (!limits)
		return {};
	return {{QStringLiteral("items"), limits->items},
	        {QStringLiteral("requestBytes"), limits->requestBytes},
	        {QStringLiteral("replyBytes"), limits->replyBytes},
	        {QStringLiteral("most"), DynamicBatch::mostItems}};
}

int DynamicConfiguratorProvider::batchResumeFrom() const
{
	return d->batch.resumeFrom() + 1;
}

namespace {
QString batchWords(const char* text)
{
	return QCoreApplication::translate("DynamicConfiguratorProvider", text);
}

// A Field that can only be written is added as a write (BA-4b).
bool writeOnly(const EndpointEntry& entry)
{
	return entry.category == 1 && !entry.readable && entry.writable;
}

QString operationWord(const EndpointEntry& entry)
{
	return writeOnly(entry) ? QStringLiteral("write") : entry.category == 1 ? QStringLiteral("read")
	       : entry.category == 2 ? QStringLiteral("command") : QStringLiteral("service");
}

// What adding an endpoint does, in words: "a read of x", "a write of x",
// "Command x", "a call of Service x".
QString addedWhat(const EndpointEntry& entry)
{
	return writeOnly(entry)         ? batchWords("a write of %1").arg(entry.path)
	       : entry.category == 1   ? batchWords("a read of %1").arg(entry.path)
	       : entry.category == 2   ? batchWords("Command %1").arg(entry.path)
	                               : batchWords("a call of Service %1").arg(entry.path);
}

// "with value 0 and factor 0": the initial values a request starts at, to
// be set on the item; the first three and how many more.
QString startingValues(const DynamicBatch& batch, const BatchRow& row)
{
	if (row.request.isEmpty())
		return {};
	QStringList said;
	const auto parts = DynamicBatch::lineOf(batch.schema(), row.requestType, row.request)
	                            .split(QLatin1Char(' '), Qt::SkipEmptyParts);
	for (const auto& part : parts)
		said << QString(part).replace(QLatin1Char('='), QLatin1Char(' '));
	if (said.size() > 3)
		return batchWords(", with %1 and %L2 more").arg(said.mid(0, 3).join(QStringLiteral(", "))).arg(said.size() - 3);
	if (said.isEmpty())
		return {};
	return batchWords(", with %1").arg(said.size() == 1 ? said.first()
	                                                     : said.mid(0, said.size() - 1).join(QStringLiteral(", ")) +
	                                                           batchWords(" and ") + said.last());
}

// The status a refusal is said with, and the words.
QString refusalStatus(DynamicBatch::Refusal refusal)
{
	switch (refusal) {
		case DynamicBatch::Refusal::Items:
		case DynamicBatch::Refusal::Bytes:
			return QStringLiteral("full");
		case DynamicBatch::Refusal::Permission:
			return QStringLiteral("permission");
		case DynamicBatch::Refusal::Previous:
			return QStringLiteral("previous");
		default:
			return QStringLiteral("busy");
	}
}

QString refusalText(DynamicBatch::Refusal refusal, int count, int limit)
{
	limit = limit > 0 ? limit : DynamicBatch::mostItems;
	switch (refusal) {
		case DynamicBatch::Refusal::Busy:
			return batchWords("The Batch is running. Add when its reply is in.");
		case DynamicBatch::Refusal::Session:
			return batchWords("The device is changing; try again in a moment.");
		case DynamicBatch::Refusal::Previous:
			return batchWords("The Batch holds items from before the connection dropped. Clear them to start a new one.");
		case DynamicBatch::Refusal::Permission:
			return batchWords("Changes are off. Allow changes to add a Command or a Service.");
		// The Batch runs as transfers (BA-5): its one ceiling is its length.
		case DynamicBatch::Refusal::Items:
			return count >= limit ? batchWords("The Batch holds %L1 items at most. Remove one first.").arg(limit)
			                      : batchWords("The Batch takes %L1 more: the Batch holds %L2 items at most.").arg(limit - count).arg(limit);
		case DynamicBatch::Refusal::Bytes:
			return batchWords("That item is larger than one transfer of this device carries.");
		case DynamicBatch::Refusal::None:
			break;
	}
	return {};
}

// "value and factor", "a, b and c".
QString joinAnd(const QStringList& parts)
{
	if (parts.size() <= 1)
		return parts.join(QString{});
	return parts.mid(0, parts.size() - 1).join(QStringLiteral(", ")) + batchWords(" and ") + parts.last();
}

// "23 reads · 1 write · 3 Commands · 1 Service": what joins the Batch, by kind.
QString kindParts(int reads, int writes, int commands, int services)
{
	QStringList parts;
	if (reads)
		parts << (reads == 1 ? batchWords("1 read") : batchWords("%L1 reads").arg(reads));
	if (writes)
		parts << (writes == 1 ? batchWords("1 write") : batchWords("%L1 writes").arg(writes));
	if (commands)
		parts << (commands == 1 ? batchWords("1 Command") : batchWords("%L1 Commands").arg(commands));
	if (services)
		parts << (services == 1 ? batchWords("1 Service") : batchWords("%L1 Services").arg(services));
	return parts.join(QStringLiteral(" · "));
}

// "1 write, 3 Commands and 1 Service": what changes off left out.
QString actsWords(int writes, int commands, int services)
{
	QStringList parts;
	if (writes)
		parts << (writes == 1 ? batchWords("1 write") : batchWords("%L1 writes").arg(writes));
	if (commands)
		parts << (commands == 1 ? batchWords("1 Command") : batchWords("%L1 Commands").arg(commands));
	if (services)
		parts << (services == 1 ? batchWords("1 Service") : batchWords("%L1 Services").arg(services));
	return joinAnd(parts);
}

// The group a typed text names whole, "power" or "power/", as the tree
// writes it; empty when it names none (WL-10b).
QString groupNamed(const QString& text, const QVector<EndpointEntry>& list)
{
	auto typed = text.trimmed();
	if (typed.endsWith(QLatin1Char('/')) && !typed.endsWith(QStringLiteral("\\/")))
		typed.chop(1);
	if (typed.isEmpty())
		return {};
	QString found;
	for (const auto& entry : list) {
		const auto& path = entry.path;
		if (path.size() <= typed.size() || path.at(typed.size()) != QLatin1Char('/'))
			continue;
		if (path.startsWith(typed))
			return typed;
		if (found.isEmpty() && path.startsWith(typed, Qt::CaseInsensitive))
			found = path.left(typed.size());
	}
	return found;
}

// Every endpoint under a group at any depth, in tree order.
QVector<EndpointEntry> underGroup(const QString& group, const QVector<EndpointEntry>& list)
{
	QVector<EndpointEntry> out;
	const auto prefix = group + QLatin1Char('/');
	for (const auto& entry : list)
		if (entry.path.startsWith(prefix))
			out.push_back(entry);
	return out;
}

// A group's own name: "phaseA" of "power/metrology/phaseA".
QString leafName(const QString& group)
{
	return path_grammar::unescaped(QStringView(group).mid(path_grammar::lastSeparator(group, QLatin1Char('/')) + 1));
}

// An enum's value as a line has it, turned into the code to encode: a name
// ("Idle"), a code, or both as a copied line writes them, "Idle (0)" and
// "7 (no name)" (BA-9). A name with another's code is refused in `why`; what is
// none of them stays as typed, for the type to refuse.
QString enumCode(const request_arguments::Argument& argument, const QString& typed, QString& why)
{
	const auto encoded = [&argument](const QString& text) { return watch_format::encode(text, argument.value); };
	const auto codeAt = [&argument](qsizetype at) {
		const auto code = argument.codes.at(at);
		return argument.value.scalar == WatchScalar::U64 ? QString::number(quint64(code)) : QString::number(code);
	};
	const auto named = [&argument](const QString& name) {
		const auto known = std::min(argument.choices.size(), argument.codes.size());
		for (const auto match : {Qt::CaseSensitive, Qt::CaseInsensitive})
			for (qsizetype at = 0; at < known; ++at)
				if (argument.choices.at(at).compare(name, match) == 0)
					return at;
		return qsizetype(-1);
	};
	if (const auto at = named(typed); at >= 0)
		return codeAt(at);
	static const QRegularExpression both(QStringLiteral("^([^\\s(]+)\\s*\\(\\s*([^)]*?)\\s*\\)$"));
	const auto parts = both.match(typed);
	if (!parts.hasMatch())
		return typed;
	const auto word = parts.captured(1);
	if (typed.simplified() == schema_text::unnamedText(word))
		return word;
	const auto at = named(word);
	if (at < 0)
		return typed;
	const auto meant = encoded(codeAt(at)), given = encoded(parts.captured(2));
	if (!given.error.isEmpty() || given.value.size != meant.value.size || given.value.bytes != meant.value.bytes)
		why = batchWords("%1 is %2, not %3.").arg(argument.choices.at(at), codeAt(at), parts.captured(2));
	return codeAt(at);
}

// Values typed with an item in its own line form, "value=2 factor=3" (a
// request of one value takes the value alone), set into its request at
// their places; why not, in words (WL-10b). Missing ones keep their initial
// values.
QString setValues(const rt::RuntimeSchema& schema, TypeId type, QByteArray& bytes, const QString& path, const QString& tail,
                  QSet<QString>* given = nullptr)
{
	const auto arguments = request_arguments::arguments(schema, type);
	QStringList names;
	for (const auto& argument : arguments)
		if (!argument.name.isEmpty())
			names << argument.name;
	static const QRegularExpression space(QStringLiteral("\\s+"));
	// The unit of the value just set: typed alone after it, "factor=2 V/V",
	// it is that value's (Q2).
	QString unitBefore;
	const auto parts = tail.split(space, Qt::SkipEmptyParts);
	for (qsizetype next = 0; next < parts.size(); ++next) {
		const auto& token = parts.at(next);
		if (!unitBefore.isEmpty() && token == unitBefore) {
			unitBefore.clear();
			continue;
		}
		unitBefore.clear();
		const auto equals = token.indexOf(QLatin1Char('='));
		const auto name = equals < 0 ? QString{} : token.left(equals).trimmed();
		auto value = equals < 0 ? token : token.mid(equals + 1).trimmed();
		const request_arguments::Argument* argument = nullptr;
		for (const auto& candidate : arguments)
			if ((!name.isEmpty() && candidate.name.compare(name, Qt::CaseInsensitive) == 0) ||
			    (name.isEmpty() && arguments.size() == 1))
				argument = &candidate;
		if (!argument)
			return names.isEmpty() ? batchWords("%1 takes no named values, not %2.").arg(path, name.isEmpty() ? token : name)
			                       : batchWords("%1 takes %2, not %3.").arg(path, joinAnd(names), name.isEmpty() ? token : name);
		if (!argument->scalar)
			return batchWords("%1 of %2 is %3: set it on the item.").arg(argument->name, path, argument->typeText);
		auto text = value;
		if (argument->value.enumeration) {
			// The code after a name is this value's: "mode=Idle (0)".
			if (next + 1 < parts.size() && parts.at(next + 1).startsWith(QLatin1Char('(')))
				do
					value += QLatin1Char(' ') + parts.at(++next);
				while (!parts.at(next).endsWith(QLatin1Char(')')) && next + 1 < parts.size());
			QString why;
			text = enumCode(*argument, value, why);
			if (!why.isEmpty())
				return batchWords("%1: %2").arg(argument->name.isEmpty() ? path : argument->name, why);
		}
		const QString member = argument->name.isEmpty() ? path : path + QLatin1Char('.') + argument->name;
		const auto utf8 = member.toUtf8();
		const auto declared = argument->value.enumeration
		                          ? value_limits::Facts{}
		                          : value_limits::facts(schema, std::string_view(utf8.constData(), std::size_t(utf8.size())));
		auto encoded = watch_format::encode(text, argument->value);
		// No value as typed: the number before its declared unit, "2V/V" (Q2).
		if (!encoded.error.isEmpty()) {
			const auto bare = value_limits::withoutUnit(value, declared.unit);
			if (const auto again = bare.isEmpty() ? encoded : watch_format::encode(bare, argument->value);
			    !bare.isEmpty() && again.error.isEmpty()) {
				encoded = again;
				value = bare;
			}
		}
		if (!encoded.error.isEmpty())
			return batchWords("%1: %2").arg(argument->name.isEmpty() ? path : argument->name, encoded.error);
		unitBefore = declared.unit;
		// The device's range, before anything is added (VL-3b B1).
		if (!argument->value.enumeration) {
			if (declared.range &&
			    !value_limits::checkText(declared, watch_format::text(encoded.value, WatchNumberFormat::Dec),
			                             static_cast<ScalarCode>(argument->value.scalar))
			         .isEmpty())
				return batchWords("%1 takes %2, not %3.")
				    .arg(argument->name.isEmpty() ? path : argument->name, value_limits::rangeWords(declared), value);
		}
		if (encoded.value.size == 0 || qsizetype(argument->offset) + encoded.value.size > bytes.size())
			return batchWords("%1 of %2 does not take %3.").arg(argument->name, path, value);
		std::memcpy(bytes.data() + argument->offset, encoded.value.bytes.data(), encoded.value.size);
		if (given)
			given->insert(argument->name);
	}
	return {};
}

// One typed line as the item it adds, or why not, in the "+" row's words
// (checkBatchPath and addBatchPaths read a line alike).
template<class P>
QVariantMap batchLine(const P& p, const QString& device, const QString& text, std::optional<BatchRow>* made)
{
	QVariantMap out{{QStringLiteral("status"), QStringLiteral("empty")}, {QStringLiteral("message"), QString{}},
	                {QStringLiteral("words"), QString{}}, {QStringLiteral("path"), QString{}},
	                {QStringLiteral("operation"), QString{}}, {QStringLiteral("item"), 0}, {QStringLiteral("also"), 0},
	                {QStringLiteral("allow"), false}};
	if (text.trimmed().isEmpty())
		return out;
	const auto say = [&out](const QString& status, const QString& message) {
		out[QStringLiteral("status")] = status;
		out[QStringLiteral("message")] = message;
		out[QStringLiteral("words")] = message;
		return out;
	};
	if (p.batch.pending())
		return say(QStringLiteral("busy"), batchWords("The Batch is running. Add when its reply is in."));
	const auto list = p.endpoints.endpointList();
	if (list.isEmpty())
		return say(QStringLiteral("busy"), p.current() ? batchWords("The device is changing; try again in a moment.")
		                                               : batchWords("Connect to a device to add to the Batch."));
	auto pick = endpoint_paths::resolve(text, list);
	out[QStringLiteral("path")] = pick.path;
	const auto nothing = [&] {
		return say(QStringLiteral("missing"), batchWords("Nothing on %1 matches \"%2\".").arg(device, pick.path));
	};
	if (pick.status == QStringLiteral("missing"))
		return nothing();
	if (pick.status == QStringLiteral("adds") && pick.member) {
		// A value inside the Field must be one.
		const auto values = p.watch.resolvePath(pick.path, false);
		if (values.missing)
			return nothing();
		if (!values.error.isEmpty())
			return say(QStringLiteral("error"), values.error);
	}
	if (pick.status != QStringLiteral("adds"))
		return say(pick.status, pick.message);
	const auto& entry = pick.matches.first();
	out[QStringLiteral("path")] = entry.path;
	out[QStringLiteral("operation")] = operationWord(entry);
	const bool write = entry.category == 1 && (pick.hasValue || pick.hasTail);
	if (write)
		out[QStringLiteral("operation")] = QStringLiteral("write");
	if (write && !entry.writable)
		return say(QStringLiteral("error"), batchWords("%1 is read-only: the Batch can't write it.").arg(entry.path));
	if (!p.batch.supported())
		return say(QStringLiteral("unsupported"), batchWords("This device has no Batch."));
	auto row = p.pathRow(entry, write);
	if (!row)
		return say(QStringLiteral("busy"), batchWords("Wait for the current read or write to finish, then add."));
	// The values typed with it, in the item's own form.
	if (pick.hasValue || pick.hasTail) {
		auto values = pick.tail;
		if (pick.hasValue) {
			auto member = pick.member ? pick.path.mid(entry.path.size()) : QString{};
			if (member.startsWith(QLatin1Char('.')))
				member.remove(0, 1);
			if (member.contains(QLatin1Char('.')) || member.contains(QLatin1Char('[')))
				return say(QStringLiteral("error"), batchWords("Set %1 on the item: here a write sets the Field's own values.").arg(pick.path));
			values = member.isEmpty() ? pick.value : member + QLatin1Char('=') + pick.value;
		}
		QSet<QString> given;
		const auto why = setValues(p.batch.schema(), row->requestType, row->request, entry.path, values, &given);
		if (!why.isEmpty())
			return say(QStringLiteral("error"), why);
		// A Field is written whole, and a Batch cannot keep the values that
		// were not given as the device has them: the rest would go as zero.
		if (write) {
			const auto arguments = request_arguments::arguments(p.batch.schema(), row->requestType);
			QStringList left;
			bool unsettable = false;
			for (const auto& argument : arguments)
				if (!given.contains(argument.name)) {
					left << (argument.name.isEmpty() ? entry.path : argument.name);
					unsettable = unsettable || !argument.scalar;
				}
			if (!left.isEmpty()) {
				QStringList names, example;
				for (const auto& argument : arguments) {
					names << (argument.name.isEmpty() ? entry.path : argument.name);
					example << names.last() + QStringLiteral("=\u2026");
				}
				return say(QStringLiteral("error"),
				           unsettable
				               ? batchWords("%1 is written whole, and a Batch cannot keep what you did not give as the device "
				                            "has it: %2 cannot be set on a line. Write it from its row in the Watchlist.")
				                     .arg(entry.path, joinAnd(left))
				               : batchWords("%1 is written whole, and a Batch cannot keep what you did not give as the device "
				                            "has it: give all of %2 on one line, %1 %3.")
				                     .arg(entry.path, joinAnd(names), example.join(QLatin1Char(' '))));
			}
		}
	}
	const auto refusal = p.batch.refusal({&*row, 1});
	if (refusal != DynamicBatch::Refusal::None) {
		auto refused = say(refusalStatus(refusal), refusal == DynamicBatch::Refusal::Permission && write
		                                               ? batchWords("Changes are off. Allow changes to add a write.")
		                                               : refusalText(refusal, p.batch.count(), p.batch.itemLimit()));
		refused[QStringLiteral("allow")] = refusal == DynamicBatch::Refusal::Permission;
		return refused;
	}
	const int item = p.batch.count() + 1;
	int also = 0;
	if (const auto* items = p.batch.model())
		for (std::size_t at = 0; at < items->rows().size() && !also; ++at) {
			const auto& held = items->rows()[at];
			if (held.id == row->id && held.operation == row->operation && held.session == row->session &&
			    held.request == row->request)
				also = int(at) + 1;
		}
	out[QStringLiteral("item")] = item;
	out[QStringLiteral("also")] = also;
	const bool command = entry.category == 2, service = entry.category == 3;
	out[QStringLiteral("adds")] = QVariantMap{{QStringLiteral("reads"), int(entry.category == 1 && !write && !writeOnly(entry))},
	                                          {QStringLiteral("writes"), int(entry.category == 1 && (write || writeOnly(entry)))},
	                                          {QStringLiteral("commands"), int(command)},
	                                          {QStringLiteral("services"), int(service)}};
	const auto what = write ? batchWords("a write of %1").arg(entry.path) : addedWhat(entry);
	auto message = pick.member && !write
	                   ? batchWords("Enter adds a read of %1 as item %L2: a Batch reads whole Fields").arg(entry.path).arg(item)
	                   : batchWords("Enter adds %1 as item %L2").arg(what).arg(item);
	message += startingValues(p.batch, *row);
	if (command || service)
		message += command ? batchWords("; it runs when the Batch is executed")
		                   : batchWords("; it is called when the Batch is executed");
	if (also)
		message += batchWords("; it is item %L1 too").arg(also);
	if (made)
		*made = row;
	return say(QStringLiteral("adds"), message);
}

// A group named whole: every Field, Command and Service under it, in tree
// order, all of them (DD-2); with changes off its reads come and what acts
// - writes, Commands, Services - is left out, in words.
template<class P>
QVariantMap batchGroup(const P& p, bool allowed, const QString& group, const QVector<EndpointEntry>& list,
                       std::vector<BatchRow>* made)
{
	QVariantMap out{{QStringLiteral("status"), QStringLiteral("adds")}, {QStringLiteral("path"), group},
	                {QStringLiteral("operation"), QStringLiteral("group")}, {QStringLiteral("allow"), false},
	                {QStringLiteral("from"), leafName(group)}, {QStringLiteral("item"), 0}, {QStringLiteral("also"), 0}};
	const auto say = [&out](const QString& status, const QString& message) {
		out[QStringLiteral("status")] = status;
		out[QStringLiteral("message")] = message;
		out[QStringLiteral("words")] = message;
		return out;
	};
	if (!p.batch.supported())
		return say(QStringLiteral("unsupported"), batchWords("This device has no Batch."));
	int reads = 0, writes = 0, commands = 0, services = 0, outWrites = 0, outCommands = 0, outServices = 0;
	std::vector<BatchRow> rows;
	const auto entries = underGroup(group, list);
	for (const auto& entry : entries) {
		const bool acts = entry.category != 1 || writeOnly(entry);
		if (acts && !allowed) {
			outWrites += entry.category == 1;
			outCommands += entry.category == 2;
			outServices += entry.category == 3;
			continue;
		}
		auto row = p.pathRow(entry);
		if (!row)
			return say(QStringLiteral("busy"), batchWords("Wait for the current read or write to finish, then add."));
		rows.push_back(*row);
		reads += entry.category == 1 && !writeOnly(entry);
		writes += entry.category == 1 && writeOnly(entry);
		commands += entry.category == 2;
		services += entry.category == 3;
	}
	const auto from = leafName(group);
	const auto leftOut = actsWords(outWrites, outCommands, outServices);
	out[QStringLiteral("adds")] = QVariantMap{{QStringLiteral("reads"), reads}, {QStringLiteral("writes"), writes},
	                                          {QStringLiteral("commands"), commands}, {QStringLiteral("services"), services}};
	out[QStringLiteral("leftOut")] = leftOut;
	if (rows.empty()) {
		if (!leftOut.isEmpty()) {
			auto refused = say(QStringLiteral("permission"), batchWords("Changes are off. Allow changes to add a Command or a Service."));
			refused[QStringLiteral("allow")] = true;
			return refused;
		}
		return say(QStringLiteral("error"), batchWords("Nothing in %1 can be added to the Batch.").arg(from));
	}
	const auto refusal = p.batch.refusal(rows);
	if (refusal != DynamicBatch::Refusal::None)
		return say(refusalStatus(refusal), refusalText(refusal, p.batch.count(), p.batch.itemLimit()));
	out[QStringLiteral("item")] = p.batch.count() + 1;
	const int total = int(rows.size());
	QString message;
	if (leftOut.isEmpty())
		message = (total == 1 ? batchWords("Enter adds 1 item from %2: %3") : batchWords("Enter adds %L1 items from %2: %3"))
		              .arg(total)
		              .arg(from, kindParts(reads, writes, commands, services));
	else {
		message = reads == 1 ? batchWords("Changes are off: Enter adds the read; %1 left out.").arg(leftOut)
		                     : batchWords("Changes are off: Enter adds the %L1 reads; %2 left out.").arg(reads).arg(leftOut);
		out[QStringLiteral("allow")] = true;
	}
	if (made)
		*made = std::move(rows);
	return say(QStringLiteral("adds"), message);
}
} // namespace

QString DynamicConfiguratorProvider::deviceName() const
{
	return d->deviceName;
}

void DynamicConfiguratorProvider::setDeviceName(const QString& name)
{
	if (d->deviceName == name)
		return;
	d->deviceName = name;
	Q_EMIT stateChanged();
}

QVariantMap DynamicConfiguratorProvider::checkBatchPath(const QString& text) const
{
	auto p = d;
	const auto device = p->deviceName.isEmpty() ? batchWords("this device") : p->deviceName;
	if (!p->batch.pending() && !text.trimmed().isEmpty()) {
		const auto list = p->endpoints.endpointList();
		if (const auto group = groupNamed(text, list); !group.isEmpty())
			return batchGroup(*p, allowMutations(), group, list, nullptr);
	}
	return batchLine(*p, device, text, nullptr);
}

QVariantMap DynamicConfiguratorProvider::addBatchPaths(const QStringList& lines)
{
	auto p = d;
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("added"), 0},
	                   {QStringLiteral("refused"), QVariantList{}}, {QStringLiteral("message"), QString{}},
	                   {QStringLiteral("items"), QVariantList{}}, {QStringLiteral("first"), 0},
	                   {QStringLiteral("calls"), QVariantList{}}, {QStringLiteral("leftOut"), QString{}}};
	const auto device = p->deviceName.isEmpty() ? batchWords("this device") : p->deviceName;
	const auto list = p->endpoints.endpointList();
	const bool allowed = allowMutations();
	std::vector<BatchRow> rows;
	QVariantList refused, items;
	int total = 0, firstRefused = 0, groups = 0;
	int outWrites = 0, outCommands = 0, outServices = 0;
	QString firstPath, firstReason, from;
	// A Field is read once, however many of its members a paste names.
	QSet<QString> reads;
	const auto refuse = [&](int line, const QString& text, const QString& reason) {
		refused.append(QVariantMap{{QStringLiteral("line"), line}, {QStringLiteral("path"), text.trimmed()},
		                           {QStringLiteral("reason"), reason}});
		if (!firstRefused) {
			firstRefused = line;
			firstPath = text.trimmed();
			firstReason = reason;
		}
	};
	const auto take = [&](BatchRow row, const QString& what) {
		if (row.operation == cl::Operation::FieldRead) {
			if (reads.contains(row.name))
				return;
			reads.insert(row.name);
		}
		items.append(QVariantMap{{QStringLiteral("path"), row.name},
		                         {QStringLiteral("operation"), row.operation == cl::Operation::FieldRead ? QStringLiteral("read")
		                                                       : row.operation == cl::Operation::FieldWrite ? QStringLiteral("write")
		                                                       : row.operation == cl::Operation::Command ? QStringLiteral("command")
		                                                                                                 : QStringLiteral("service")},
		                         {QStringLiteral("what"), what}});
		rows.push_back(std::move(row));
	};
	for (const auto& text : lines) {
		if (text.trimmed().isEmpty())
			continue;
		++total;
		const auto group = p->batch.pending() ? QString{} : groupNamed(text, list);
		if (!group.isEmpty()) {
			++groups;
			from = leafName(group);
			std::vector<BatchRow> made;
			const auto check = batchGroup(*p, allowed, group, list, &made);
			if (check.value(QStringLiteral("status")).toString() != QLatin1String("adds")) {
				refuse(total, text, check.value(QStringLiteral("message")).toString());
				continue;
			}
			if (!allowed) {
				const auto entries = underGroup(group, list);
				for (const auto& entry : entries) {
					outWrites += entry.category == 1 && writeOnly(entry);
					outCommands += entry.category == 2;
					outServices += entry.category == 3;
				}
			}
			for (auto& row : made) {
				const auto what = row.name;
				take(std::move(row), what);
			}
			continue;
		}
		std::optional<BatchRow> row;
		const auto check = batchLine(*p, device, text, &row);
		if (!row) {
			refuse(total, text, check.value(QStringLiteral("message")).toString());
			continue;
		}
		take(*row, row->name + startingValues(p->batch, *row));
	}
	result[QStringLiteral("refused")] = refused;
	// Every line or none: a Batch is a recipe, and one step left out changes it.
	if (!refused.isEmpty()) {
		auto message = total == 1 ? firstReason
		                          : batchWords("Not added: line %L1, %2 - %3").arg(firstRefused).arg(firstPath, firstReason);
		if (total > 1)
			message += refused.size() == 1 ? batchWords(" · 1 of %L1 lines refused").arg(total)
			                               : batchWords(" · %L1 of %L2 lines refused").arg(refused.size()).arg(total);
		result[QStringLiteral("message")] = message;
		return result;
	}
	if (rows.empty()) {
		result[QStringLiteral("status")] = QStringLiteral("ok");
		return result;
	}
	const auto refusal = p->batch.refusal(rows);
	if (refusal != DynamicBatch::Refusal::None) {
		result[QStringLiteral("status")] = refusalStatus(refusal);
		result[QStringLiteral("message")] = refusalText(refusal, p->batch.count(), p->batch.itemLimit());
		result[QStringLiteral("allow")] = refusal == DynamicBatch::Refusal::Permission;
		return result;
	}
	int counts[4] = {0, 0, 0, 0};  // reads, writes, Commands, Services
	for (const auto& row : rows)
		++counts[row.operation == cl::Operation::FieldRead ? 0 : row.operation == cl::Operation::FieldWrite ? 1
		         : row.operation == cl::Operation::Command ? 2 : 3];
	const int first = p->batch.count() + 1;
	const auto count = int(rows.size());
	const auto single = count == 1 && total == 1 && groups == 0
	                        ? items.first().toMap().value(QStringLiteral("what")).toString() : QString{};
	for (auto& row : rows)
		row.info = p->itemInfo(row);
	if (!p->batch.add(std::move(rows)))
		return result;
	QVariantList calls;
	if (const auto* model = p->batch.model())
		for (std::size_t at = std::size_t(first - 1); at < model->rows().size(); ++at)
			if (model->rows()[at].operation == cl::Operation::Command || model->rows()[at].operation == cl::Operation::Service)
				calls.append(model->rows()[at].uid);
	const auto parts = kindParts(counts[0], counts[1], counts[2], counts[3]);
	const auto leftOut = actsWords(outWrites, outCommands, outServices);
	QString message;
	if (!single.isEmpty()) {
		const auto& one = items.first().toMap();
		const auto op = one.value(QStringLiteral("operation")).toString();
		const auto what = op == QLatin1String("read") ? batchWords("a read of %1") : op == QLatin1String("write") ? batchWords("a write of %1")
		                  : op == QLatin1String("command") ? batchWords("Command %1") : batchWords("a call of Service %1");
		message = batchWords("Added %1 as item %L2").arg(what.arg(single)).arg(first);
	} else if (groups == 1 && total == 1)
		message = (count == 1 ? batchWords("Added 1 item from %2: %3") : batchWords("Added %L1 items from %2: %3"))
		              .arg(count)
		              .arg(from, parts);
	else
		message = batchWords("Added %L1 items as items %L2-%L3: %4").arg(count).arg(first).arg(first + count - 1).arg(parts);
	if (!leftOut.isEmpty())
		message += batchWords(" · %1 left out: changes are off").arg(leftOut);
	result[QStringLiteral("status")] = QStringLiteral("ok");
	result[QStringLiteral("added")] = count;
	result[QStringLiteral("items")] = items;
	result[QStringLiteral("first")] = first;
	result[QStringLiteral("reads")] = counts[0];
	result[QStringLiteral("writes")] = counts[1];
	result[QStringLiteral("commands")] = counts[2];
	result[QStringLiteral("services")] = counts[3];
	result[QStringLiteral("calls")] = calls;
	result[QStringLiteral("leftOut")] = leftOut;
	result[QStringLiteral("allow")] = !leftOut.isEmpty();
	result[QStringLiteral("message")] = message;
	result[QStringLiteral("serial")] = p->batch.lastSerial();
	return result;
}

int DynamicConfiguratorProvider::batchItemCount(const QStringList& lines) const
{
	auto p = d;
	const auto list = p->endpoints.endpointList();
	const bool allowed = allowMutations();
	QSet<QString> reads;
	int count = 0;
	const auto read = [&](const QString& path) {
		if (!reads.contains(path)) {
			reads.insert(path);
			++count;
		}
	};
	for (const auto& text : lines) {
		if (text.trimmed().isEmpty())
			continue;
		if (const auto group = groupNamed(text, list); !group.isEmpty()) {
			const auto entries = underGroup(group, list);
			for (const auto& entry : entries) {
				if (entry.category == 1 && !writeOnly(entry))
					read(entry.path);
				else if (allowed)
					++count;
			}
			continue;
		}
		const auto pick = endpoint_paths::resolve(text, list);
		if (pick.status == QStringLiteral("adds") && pick.matches.size() == 1 && pick.matches.first().category == 1 &&
		    !pick.hasValue && !pick.hasTail && !writeOnly(pick.matches.first()))
			read(pick.matches.first().path);
		else
			++count;
	}
	return count;
}

QVariantMap DynamicConfiguratorProvider::removeBatchItems(const QVariantList& uids, const QString& words)
{
	auto p = d;
	QList<quint64> wanted;
	for (const auto& uid : uids)
		wanted << uid.toULongLong();
	int commands = 0, services = 0, writes = 0, reads = 0;
	if (const auto* model = p->batch.model())
		for (const auto& row : model->rows())
			if (wanted.contains(row.uid)) {
				commands += row.operation == cl::Operation::Command;
				services += row.operation == cl::Operation::Service;
				writes += row.operation == cl::Operation::FieldWrite;
				reads += row.operation == cl::Operation::FieldRead;
			}
	const int removed = commands + services + writes + reads;
	const auto said = !words.isEmpty() ? words
	                  : batchWords("Remove %1 from the Batch").arg(reads ? kindParts(reads, writes, commands, services)
	                                                                     : actsWords(writes, commands, services));
	if (removed == 0 || !p->batch.removeMany(wanted, said))
		return {{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("removed"), 0}, {QStringLiteral("serial"), 0}};
	return {{QStringLiteral("status"), QStringLiteral("ok")}, {QStringLiteral("removed"), removed},
	        {QStringLiteral("serial"), p->batch.lastSerial()}};
}

QStringList DynamicConfiguratorProvider::batchLines() const
{
	QStringList out;
	if (const auto* model = d->batch.model())
		for (const auto& row : model->rows()) {
			// Only what the row's form can carry: a struct's or array's
			// members inside a request start at zero again when pasted.
			const auto line = row.operation == cl::Operation::FieldRead
			                      ? QString{}
			                      : DynamicBatch::lineOf(d->batch.schema(), row.requestType, row.request, true);
			if (line.isEmpty())
				out << row.name;
			else if (row.operation == cl::Operation::FieldWrite && !line.contains(QLatin1Char('=')))
				out << row.name + QStringLiteral(" = ") + line;
			else
				out << row.name + QLatin1Char(' ') + line;
		}
	return out;
}

QVariantMap DynamicConfiguratorProvider::batchKinds() const
{
	int counts[4] = {0, 0, 0, 0};
	int items = 0;
	if (const auto* model = d->batch.model())
		for (const auto& row : model->rows()) {
			++items;
			++counts[row.operation == cl::Operation::FieldRead ? 0 : row.operation == cl::Operation::FieldWrite ? 1
			         : row.operation == cl::Operation::Command ? 2 : 3];
		}
	return {{QStringLiteral("items"), items}, {QStringLiteral("reads"), counts[0]}, {QStringLiteral("writes"), counts[1]},
	        {QStringLiteral("commands"), counts[2]}, {QStringLiteral("services"), counts[3]}};
}


bool DynamicConfiguratorProvider::removeBatch(int row)
{
	auto p = d;
	return p->batch.remove(row);
}

bool DynamicConfiguratorProvider::moveBatch(int row, int delta)
{
	auto p = d;
	return p->batch.move(row, delta);
}

bool DynamicConfiguratorProvider::moveBatchTo(int row, int to)
{
	auto p = d;
	return p->batch.moveTo(row, to);
}

QVariantMap DynamicConfiguratorProvider::checkDuplicateBatch(int row) const
{
	const auto refusal = d->batch.duplicateRefusal(row);
	if (refusal == DynamicBatch::Refusal::None)
		return {{QStringLiteral("status"), QStringLiteral("ok")}, {QStringLiteral("message"), QString{}}};
	return {{QStringLiteral("status"), refusalStatus(refusal)},
	        {QStringLiteral("message"), refusalText(refusal, d->batch.count(), d->batch.itemLimit())}};
}

QVariantMap DynamicConfiguratorProvider::duplicateBatch(int row)
{
	auto p = d;
	auto out = checkDuplicateBatch(row);
	out[QStringLiteral("serial")] = 0;
	if (out.value(QStringLiteral("status")).toString() != QLatin1String("ok"))
		return out;
	const auto* model = p->batch.model();
	const auto name = model && row >= 0 && row < int(model->rows().size()) ? model->rows()[std::size_t(row)].name : QString{};
	if (!p->batch.duplicate(row))
		return {{QStringLiteral("status"), QStringLiteral("busy")},
		        {QStringLiteral("message"), batchWords("The Batch is running. Add when its reply is in.")},
		        {QStringLiteral("serial"), 0}};
	out[QStringLiteral("message")] = batchWords("Duplicated %1 as item %L2").arg(name).arg(row + 2);
	out[QStringLiteral("serial")] = p->batch.lastSerial();
	return out;
}

bool DynamicConfiguratorProvider::clearBatch()
{
	auto p = d;
	return p->batch.clear();
}

bool DynamicConfiguratorProvider::selectBatch(int row)
{
	auto p = d;
	return p->batch.select(row);
}

bool DynamicConfiguratorProvider::executeBatch()
{
	return executeBatchFrom(0);
}

bool DynamicConfiguratorProvider::executeBatchFrom(int row)
{
	auto p = d;
	if (!p->batch.execute(row))
		return false;
	// Never a step: the first Ctrl+Z says so instead (UR-1).
	if (p->undoHistory)
		p->undoHistory->noteIrreversible(tr("The Batch was run on the device; Undo does not take back what it sent."));
	(void)p->tellBatch();
	return true;
}

bool DynamicConfiguratorProvider::canExecuteBatchFrom(int row) const
{
	return d->batch.canExecute(row);
}

QString DynamicConfiguratorProvider::batchRepeatWords(int row) const
{
	// What this Batch has sent already, and what was lost of it elsewhere: nothing goes twice that is not named.
	const auto own = d->batch.repeatWords(row);
	const auto lost = asked(d->unanswered ? d->unanswered(d->batch.changesFrom(row, !own.isEmpty())) : QString{});
	return own.isEmpty() || lost.isEmpty() ? own + lost : own + QLatin1Char('\n') + lost;
}

QVariantMap DynamicConfiguratorProvider::batchQuestion(int row) const
{
	if (d->batch.count() == 0)
		return {};
	QStringList calls;
	const auto changes = d->batch.changesFrom(row, false);
	for (const auto& [category, path] : changes)
		if (category != 1)
			calls << path;
	const auto own = d->batch.repeatWords(row, false);
	const auto lost = d->unanswered ? d->unanswered(d->batch.changesFrom(row, !own.isEmpty())) : QString{};
	QList<Going> goes;
	const auto& rows = d->batch.model()->rows();
	for (auto at = std::size_t(std::max(row, 0)); at < rows.size(); ++at)
		goes << Going{int(rows[at].operation), rows[at].name, rows[at].request};
	return heldTo(telemetry::ux::batchQuestion(d->schema(), calls, row < 0 ? 0 : row + 1, d->who, own.isEmpty() || lost.isEmpty() ? own + lost : own + QLatin1Char('\n') + lost),
	              d->connectionText(), goes);
}

QString DynamicConfiguratorProvider::callRepeatWords() const
{
	return asked(d->callRepeated());
}

QVariantMap DynamicConfiguratorProvider::callQuestion() const
{
	if ((d->category != 2 && d->category != 3) || d->selection.isEmpty())
		return {};
	// The values that go with it, each whole as its cell takes it.
	const auto texts = d->values.texts();
	auto paths = texts.keys();
	paths.sort();
	QByteArray request;
	for (const auto& path : std::as_const(paths))
		request += path.toUtf8() + '\0' + texts.value(path).toUtf8() + '\0';
	return heldTo(runQuestion(d->schema(), d->selection, d->who, d->callRepeated()), d->connectionText(), {{d->category, d->selection, request}});
}

void DynamicConfiguratorProvider::setUnanswered(std::function<QString(const QList<std::pair<int, QString>>& changes)> words)
{
	d->unanswered = std::move(words);
}

void DynamicConfiguratorProvider::setBatchSource(BatchSource source)
{
	auto p = d;
	p->batch.setSource(std::move(source));
}

void DynamicConfiguratorProvider::pollBatch()
{
	auto p = d;
	p->batch.poll();
}

void DynamicConfiguratorProvider::setWatchSource(WatchlistSource source)
{
	auto p = d;
	// Which Fields can be held may differ with the new source.
	p->treeChanged();
	const bool first = !p->plotWatch.model();
	p->plotWatch.setSource(source);
	{
		WatchRows::Changes held{p->rows};
		p->watch.setSource(std::move(source));
	}
	// The Watchlist's model exists from its first source on.
	p->rows.setSource(p->watch.model());
	if (first && p->watch.model()) {
		std::weak_ptr<Impl> weak = p;
		const auto sync = [weak] {
			if (const auto locked = weak.lock())
				locked->syncPlotRows();
		};
		connect(p->watch.model(), &QAbstractItemModel::rowsInserted, this, sync);
		connect(p->watch.model(), &QAbstractItemModel::rowsRemoved, this, sync);
		connect(p->watch.model(), &QAbstractItemModel::modelReset, this, sync);
	}
	if (auto* model = qobject_cast<WatchlistModel*>(p->watch.model())) {
		model->setFormat(p->watchFormat);
		if (!p->rowFormats.isEmpty())
			model->setPathFormats(std::exchange(p->rowFormats, {}));
	}
	p->resumeWatch();
	if (p->publishLogged())
		p->notify();
}

void DynamicConfiguratorProvider::pollWatch()
{
	auto p = d;
	if (p->watch.resumes() && !p->watch.active())
		p->resumeWatch();
	p->watch.poll();
	p->plotWatch.poll();
}

QAbstractItemModel* DynamicConfiguratorProvider::watchlist() const
{
	return d->watch.model();
}

QAbstractItemModel* DynamicConfiguratorProvider::plotReads() const
{
	return d->plotWatch.model();
}

QStringList DynamicConfiguratorProvider::watchPaths() const
{
	QStringList paths;
	if (const auto* model = d->watch.model()) {
		paths.reserve(model->rowCount());
		for (int row = 0; row < model->rowCount(); ++row)
			paths << model->index(row, 0).data(WatchlistModel::NameRole).toString();
	}
	return paths;
}

QObject* DynamicConfiguratorProvider::watchRows() const
{
	return &d->rows;
}

QObject* DynamicConfiguratorProvider::watchTraces() const
{
	return &d->traces;
}

bool DynamicConfiguratorProvider::watchReadManySupported() const
{
	return d->watch.supported();
}

// Reading runs while either the Watchlist or the Plot's own rows (RD-1a) do.
bool DynamicConfiguratorProvider::watchActive() const
{
	return d->watch.active() || d->plotWatch.active();
}

bool DynamicConfiguratorProvider::watchPending() const
{
	return d->watch.pending() || d->plotWatch.pending();
}

bool DynamicConfiguratorProvider::watchlistActive() const
{
	return d->watch.active();
}

bool DynamicConfiguratorProvider::watchlistPending() const
{
	return d->watch.pending();
}

bool DynamicConfiguratorProvider::watchlistStopped() const
{
	return d->watch.stopped();
}

bool DynamicConfiguratorProvider::canAddWatch() const
{
	return d->current() && !d->busy() && !d->updating && d->category == 1 &&
	       d->watch.canAdd(d->state->endpointId);
}

int DynamicConfiguratorProvider::watchCount() const
{
	return d->watch.count();
}

int DynamicConfiguratorProvider::plotReadCount() const
{
	return d->plotWatch.count();
}

bool DynamicConfiguratorProvider::watchReadable() const
{
	return d->watch.readable() || d->plotWatch.readable();
}

QString DynamicConfiguratorProvider::watchStatus() const
{
	return d->watch.status();
}

QVariantMap DynamicConfiguratorProvider::watchPace() const
{
	const auto pace = d->watch.pace();
	if (pace.cycles == 0)
		return {};
	return {{QStringLiteral("cycles"), pace.cycles},
	        {QStringLiteral("polling"), pace.polling},
	        {QStringLiteral("routine"), pace.routine},
	        {QStringLiteral("values"), pace.values},
	        {QStringLiteral("readMany"), pace.readMany},
	        {QStringLiteral("batch"), pace.batch},
	        {QStringLiteral("fieldRead"), pace.fieldRead},
	        {QStringLiteral("again"), pace.again},
	        {QStringLiteral("lastCycleMs"), pace.lastCycleMs},
	        {QStringLiteral("medianCycleMs"), pace.medianCycleMs},
	        {QStringLiteral("medianPeriodMs"), pace.medianPeriodMs},
	        {QStringLiteral("achievedPeriodMs"), pace.achievedPeriodMs},
	        {QStringLiteral("intervalMs"), pace.intervalMs},
	        {QStringLiteral("skippedTicks"), qulonglong(pace.skippedTicks)},
	        {QStringLiteral("behind"), pace.behind},
	        {QStringLiteral("pushed"), pace.pushed},
	        {QStringLiteral("pushPeriodMs"), pace.pushPeriodMs},
	        {QStringLiteral("pushLimit"), pace.pushLimit},
	        {QStringLiteral("pushesMissed"), qulonglong(pace.pushesMissed)},
	        {QStringLiteral("pushStale"), pace.pushStale},
	        {QStringLiteral("sincePushMs"), pace.sincePushMs},
	        {QStringLiteral("pushRefused"), pace.pushRefused},
	        {QStringLiteral("unsolicited"), pace.unsolicited}};
}

bool DynamicConfiguratorProvider::watchIndividual() const
{
	return d->watch.individual();
}

int DynamicConfiguratorProvider::watchIntervalMs() const
{
	return d->watch.interval();
}

void DynamicConfiguratorProvider::setWatchIndividual(bool value)
{
	auto p = d;
	p->watch.setIndividual(value);
	// The Plot's own rows read as the Watchlist does: on a device without
	// ReadMany a whole Field is read only a Field at a time.
	p->plotWatch.setIndividual(value);
}

void DynamicConfiguratorProvider::setWatchIntervalMs(int ms)
{
	auto p = d;
	p->watch.setInterval(ms);
	p->plotWatch.setInterval(ms);
}

bool DynamicConfiguratorProvider::watchPushAllowed() const
{
	return d->watch.pushAllowed();
}

void DynamicConfiguratorProvider::setWatchPushAllowed(bool allowed)
{
	auto p = d;
	p->watch.setPushAllowed(allowed);
}

bool DynamicConfiguratorProvider::watchPushOffered() const
{
	return d->watch.pushOffered();
}

bool DynamicConfiguratorProvider::addWatch()
{
	auto p = d;
	if (!canAddWatch())
		return false;
	const int from = p->watch.count();
	if (!p->watch.add(p->state->endpointId, p->selection))
		return false;
	p->recordAdded(from);
	return true;
}

bool DynamicConfiguratorProvider::watchCandidate(const QModelIndex& index) const
{
	auto p = d;
	if (!p->current() || p->endpoints.changing())
		return false;
	const auto endpoint = p->endpoints.endpoint(index);
	return !endpoint.isEmpty() && endpoint.value(QStringLiteral("category")).toInt() == 1 &&
	       endpoint.value(QStringLiteral("readable")).toBool();
}

QVariantMap DynamicConfiguratorProvider::addWatchMany(const QVariantList& indexes)
{
	auto p = d;
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("refused")},
	                   {QStringLiteral("added"), 0}, {QStringLiteral("duplicate"), 0},
	                   {QStringLiteral("unsupported"), 0}, {QStringLiteral("capacity"), 0}};
	if (!p->selectable())
		return result;
	QVector<QPair<quint32, QString>> fields;
	int unsupported = 0;
	for (const auto& value : indexes) {
		if (!value.canConvert<QModelIndex>()) {
			result[QStringLiteral("status")] = QStringLiteral("invalid");
			return result;
		}
		const auto endpoint = p->endpoints.endpoint(value.value<QModelIndex>());
		if (endpoint.isEmpty()) {
			result[QStringLiteral("status")] = p->current() ? QStringLiteral("invalid")
			                                             : QStringLiteral("stale");
			return result;
		}
		if (endpoint.value(QStringLiteral("category")).toInt() != 1 ||
		    !endpoint.value(QStringLiteral("readable")).toBool()) {
			++unsupported;
			continue;
		}
		fields.push_back({endpoint.value(QStringLiteral("id")).toUInt(),
		                  endpoint.value(QStringLiteral("path")).toString()});
	}
	if (!p->selectable()) {
		result[QStringLiteral("status")] = QStringLiteral("stale");
		return result;
	}
	const int from = p->watch.count();
	{
		WatchRows::Changes held{p->rows};
		result = p->watch.addMany(fields);
	}
	if (result.value(QStringLiteral("added")).toInt() > 0) {
		result[QStringLiteral("serial")] = p->recordAdded(from);
		p->notify();
	}
	if (result.value(QStringLiteral("status")) == QStringLiteral("ok"))
		result[QStringLiteral("unsupported")] =
		    result.value(QStringLiteral("unsupported")).toInt() + unsupported;
	return result;
}

void DynamicConfiguratorProvider::removeWatch(int row)
{
	removeWatchRows({row});
}

QVariantMap DynamicConfiguratorProvider::removeWatchRows(const QVariantList& rows)
{
	auto p = d;
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("changed"), 0}};
	const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model());
	if (!model)
		return result;
	QSet<WatchKey> keys;
	for (const auto& row : rows) {
		bool ok = false;
		const int at = row.toInt(&ok);
		if (!ok || at < 0 || at >= model->count()) {
			result[QStringLiteral("status")] = QStringLiteral("invalid");
			return result;
		}
		keys.insert(model->key(at));
	}
	if (keys.isEmpty()) {
		result[QStringLiteral("status")] = QStringLiteral("ok");
		return result;
	}
	// Every key is a row's, so nothing removed means the Watchlist refused.
	const auto formats = p->formatsOf(keys);
	QVector<WatchlistModel::Removed> removed;
	{
		WatchRows::Changes held{p->rows};
		removed = p->watch.removeMany(keys);
	}
	if (removed.isEmpty())
		return result;
	result[QStringLiteral("status")] = QStringLiteral("ok");
	result[QStringLiteral("changed")] = static_cast<int>(removed.size());
	result[QStringLiteral("serial")] = p->recordRemoved(removed, formats);
	p->notify();
	return result;
}

namespace {
QString words(const char* text)
{
	return QCoreApplication::translate("DynamicConfiguratorProvider", text);
}
} // namespace

namespace {
// "3 Commands and 1 Service", "1 Command": what a target leaves out.
QString callsWords(int commands, int services)
{
	const auto count = [](int n, const char* one, const char* many) {
		return n == 1 ? QCoreApplication::translate("DynamicConfiguratorProvider", one)
		              : QCoreApplication::translate("DynamicConfiguratorProvider", many).arg(QLocale().toString(n));
	};
	QStringList parts;
	if (commands > 0)
		parts << count(commands, "1 Command", "%1 Commands");
	if (services > 0)
		parts << count(services, "1 Service", "%1 Services");
	return parts.join(QCoreApplication::translate("DynamicConfiguratorProvider", " and "));
}
} // namespace

QVariantMap DynamicConfiguratorProvider::checkWatchPath(const QString& text) const
{
	auto p = d;
	QVariantMap out{{QStringLiteral("status"), QStringLiteral("empty")}, {QStringLiteral("message"), QString{}},
	                {QStringLiteral("words"), QString{}}, {QStringLiteral("adds"), 0}, {QStringLiteral("already"), 0},
	                {QStringLiteral("row"), -1}};
	const auto typed = path_grammar::pathOfLine(text);
	if (typed.isEmpty())
		return out;
	const auto say = [&](const QString& status, const QString& message) {
		out[QStringLiteral("status")] = status;
		out[QStringLiteral("message")] = message;
		out[QStringLiteral("words")] = message;
		return out;
	};
	const auto device = p->deviceName.isEmpty() ? words("this device") : p->deviceName;
	const int room = watchLimit() - watchCount();
	// A large addition says what polling it costs: the last cycle's time
	// per value, for every value then watched (the pace line's figure).
	const auto polling = [&](int adds) {
		if (adds <= 1024)
			return QString{};
		const auto pace = p->watch.pace();
		if (pace.cycles <= 0 || pace.values <= 0 || pace.lastCycleMs <= 0)
			return QString{};
		const double seconds = pace.lastCycleMs / pace.values * (pace.values + adds) / 1000.0;
		return words(" · polling them takes about %1 s a cycle").arg(QLocale().toString(seconds, 'f', 1));
	};
	const auto list = p->current() && !p->updating ? p->endpoints.endpointList() : QVector<EndpointEntry>{};
	if (!list.isEmpty()) {
		// A group: every value under it (WL-10b).
		if (const auto group = groupNamed(typed, list); !group.isEmpty()) {
			int adds = 0, already = 0, commands = 0, services = 0;
			WatchKey firstWatched = 0;
			const auto entries = underGroup(group, list);
			for (const auto& entry : entries) {
				if (entry.category != 1) {
					commands += entry.category == 2;
					services += entry.category == 3;
					continue;
				}
				if (!entry.readable)
					continue;
				const auto resolved = p->watch.resolvePath(entry.path, false);
				if (resolved.missing || !resolved.error.isEmpty())
					continue;
				adds += int(resolved.adds);
				already += int(resolved.already);
				if (!firstWatched && resolved.already)
					firstWatched = resolved.firstWatched;
			}
			const auto from = leafName(group);
			out[QStringLiteral("adds")] = adds;
			out[QStringLiteral("already")] = already;
			if (adds + already == 0)
				return say(QStringLiteral("error"), words("Nothing in %1 can be watched: it holds no value the Watchlist reads.").arg(from));
			if (adds == 0) {
				const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model());
				out[QStringLiteral("row")] = model ? model->rowOf(firstWatched) : -1;
				return say(QStringLiteral("watched"), words("Everything in %1 is already watched").arg(from));
			}
			if (adds > room)
				return say(QStringLiteral("error"), words("Can't add %L1 values: the Watchlist has room for %L2 more of its %L3.")
				                                        .arg(adds)
				                                        .arg(room)
				                                        .arg(watchLimit()));
			auto message = adds == 1 ? words("Enter adds 1 value from %1").arg(from)
			                         : words("Enter adds %L1 values from %2").arg(adds).arg(from);
			if (already > 0)
				message += words(" · %L1 already watched").arg(already);
			if (const auto left = callsWords(commands, services); !left.isEmpty())
				message += (commands + services == 1 ? words(" · %1 is not a value") : words(" · %1 are not values")).arg(left);
			return say(QStringLiteral("adds"), message + polling(adds));
		}
		// A Command or a Service, or a Field it cannot read, named whole.
		for (const auto& entry : list) {
			if (entry.path.compare(typed, Qt::CaseInsensitive) != 0)
				continue;
			if (entry.category == 2)
				return say(QStringLiteral("error"), words("%1 is a Command: the Watchlist takes Fields. Add it to the Batch.").arg(entry.path));
			if (entry.category == 3)
				return say(QStringLiteral("error"), words("%1 is a Service: the Watchlist takes Fields. Add it to the Batch.").arg(entry.path));
			if (entry.category == 1 && !entry.readable)
				return say(QStringLiteral("error"), words("%1 is write-only: the Watchlist can't read it.").arg(entry.path));
		}
	}
	const auto resolved = p->watch.resolvePath(typed, false);
	// No device to look it up on: kept as a row that says so (WL-8).
	if (resolved.offline && !p->current()) {
		if (p->watch.unboundRow(typed) >= 0) {
			out[QStringLiteral("row")] = p->watch.unboundRow(typed);
			return say(QStringLiteral("watched"), words("%1 is already in the Watchlist.").arg(typed));
		}
		if (room < 1)
			return say(QStringLiteral("error"), words("The Watchlist is full: %L1 values.").arg(watchLimit()));
		return say(QStringLiteral("missing"), words("No device: Enter keeps the path; it is read on a device that has it."));
	}
	if (resolved.missing && p->watch.unboundRow(typed) >= 0) {
		out[QStringLiteral("row")] = p->watch.unboundRow(typed);
		return say(QStringLiteral("watched"), words("%1 is already in the Watchlist; it is not on %2.").arg(typed, device));
	}
	if (resolved.missing)
		return say(QStringLiteral("missing"), words("Not on %1 · Enter keeps it as a row").arg(device));
	if (!resolved.error.isEmpty())
		return say(QStringLiteral("error"), resolved.error);
	out[QStringLiteral("adds")] = static_cast<int>(resolved.adds);
	out[QStringLiteral("already")] = static_cast<int>(resolved.already);
	if (static_cast<int>(resolved.adds) > room)
		return say(QStringLiteral("error"), words("Can't add %L1 values: the Watchlist has room for %L2 more of its %L3.")
		                                        .arg(resolved.adds)
		                                        .arg(room)
		                                        .arg(watchLimit()));
	if (resolved.adds == 0) {
		const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model());
		out[QStringLiteral("row")] = model ? model->rowOf(resolved.firstWatched) : -1;
		return say(QStringLiteral("watched"), resolved.already == 1
		                                          ? words("%1 is already watched.").arg(typed)
		                                          : words("Every value of %1 is already watched.").arg(typed));
	}
	auto message = resolved.adds == 1 && resolved.already == 0 && !typed.contains(QLatin1String(" "))
	                   ? words("Enter adds %1").arg(typed)
	                   : words("Enter adds %L1 values of %2").arg(resolved.adds).arg(typed);
	if (resolved.already > 0)
		message += words(" · %L1 already watched").arg(resolved.already);
	return say(QStringLiteral("adds"), message + polling(int(resolved.adds)));
}

namespace {
// What the rows picked in the Device tree hold for a target (the designer's
// section 16): every Field under a group at any depth, a Field, a value
// inside one; Commands and Services under a group left out, and taken by
// the Batch only when picked by themselves. Each once, in tree order.
struct DropSet {
	QStringList lines;           // paths to add: Fields and values, and the Batch's calls
	int commands = 0, services = 0;  // left out
	int fields = 0;
	bool calls = false;          // a Command or Service picked by itself
	QString from;                // the one picked row's name ("power"), else empty
	QString firstPath;
	// The Batch's (DD-2): what joins it by kind, and the writes changes
	// off left out (Commands and Services left out are counted above).
	int reads = 0, writes = 0, joinCommands = 0, joinServices = 0, outWrites = 0;
};

int categoryOfKind(const QString& kind)
{
	return kind == QLatin1String("command") ? 2 : kind == QLatin1String("service") ? 3
	       : kind == QLatin1String("group") ? 0 : 1;
}

DropSet expandDrop(const QVariantList& items, const QVector<EndpointEntry>& list, bool batch, bool allowed = true)
{
	DropSet out;
	// The tree's order of every endpoint, and of the paths below one.
	QHash<QString, int> order;
	for (int at = 0; at < list.size(); ++at)
		order.insert(list[at].path, at);
	// An endpoint's place; a value's, its endpoint's; a group's, its first
	// endpoint's.
	const auto placeOf = [&](const QString& path) {
		if (const auto found = order.constFind(path); found != order.cend())
			return found.value();
		for (int at = 0; at < list.size(); ++at)
			if (path.startsWith(list[at].path + QLatin1Char('.')) || path.startsWith(list[at].path + QLatin1Char('[')) ||
			    list[at].path.startsWith(path + QLatin1Char('/')))
				return at;
		return int(list.size());
	};
	struct Picked {
		QString kind, path;
		int place;
	};
	QVector<Picked> picked;
	for (const auto& item : items) {
		const auto map = item.toMap();
		const auto path = map.value(QStringLiteral("path")).toString();
		if (path.isEmpty())
			continue;
		picked.push_back({map.value(QStringLiteral("kind")).toString(), path, placeOf(path)});
	}
	std::stable_sort(picked.begin(), picked.end(), [](const Picked& a, const Picked& b) { return a.place < b.place; });
	if (picked.size() == 1)
		out.from = path_grammar::unescaped(picked.front().path.mid(path_grammar::leafStart(picked.front().path)));
	QSet<QString> held;
	QStringList groups;
	const auto under = [](const QString& path, const QString& above) {
		return path.startsWith(above + QLatin1Char('/')) || path.startsWith(above + QLatin1Char('.')) ||
		       path.startsWith(above + QLatin1Char('['));
	};
	const auto covered = [&](const QString& path) {
		for (const auto& group : std::as_const(groups))
			if (under(path, group))
				return true;
		for (const auto& line : std::as_const(out.lines))
			if (path == line || under(path, line))
				return true;
		return false;
	};
	for (const auto& pick : std::as_const(picked)) {
		if (covered(pick.path))
			continue;
		const int category = categoryOfKind(pick.kind);
		if (category == 0) {
			groups << pick.path;
			for (const auto& entry : list) {
				if (!under(entry.path, pick.path))
					continue;
				const bool writes = entry.category == 1 && !entry.readable && entry.writable;
				// The Batch takes everything under a group, all enabled (DD-2);
				// with changes off what acts is left out, in words.
				if (batch && entry.category == 1 && writes && !allowed) {
					++out.outWrites;
				} else if (entry.category == 1 && !held.contains(entry.path)) {
					held.insert(entry.path);
					out.lines << entry.path;
					++out.fields;
					writes ? ++out.writes : ++out.reads;
				} else if (entry.category == 2 && batch && allowed) {
					out.lines << entry.path;
					++out.joinCommands;
				} else if (entry.category == 3 && batch && allowed) {
					out.lines << entry.path;
					++out.joinServices;
				} else if (entry.category == 2) {
					++out.commands;
				} else if (entry.category == 3) {
					++out.services;
				}
			}
			continue;
		}
		if (category == 1) {
			if (!held.contains(pick.path)) {
				held.insert(pick.path);
				out.lines << pick.path;
				++out.fields;
				++out.reads;
			}
			continue;
		}
		// A Command or a Service picked by itself: the Batch takes it.
		if (batch) {
			out.lines << pick.path;
			out.calls = true;
			category == 2 ? ++out.joinCommands : ++out.joinServices;
		} else {
			category == 2 ? ++out.commands : ++out.services;
		}
	}
	if (!out.lines.isEmpty())
		out.firstPath = out.lines.first();
	return out;
}

} // namespace

QVariantMap DynamicConfiguratorProvider::dropPlan(const QVariantList& items, const QString& target,
                                                  const WatchTraces* on) const
{
	auto p = d;
	const auto& traces = on ? *on : p->traces;
	QVariantMap out{{QStringLiteral("status"), QStringLiteral("empty")}, {QStringLiteral("count"), 0},
	                {QStringLiteral("already"), 0}, {QStringLiteral("words"), QString{}},
	                {QStringLiteral("refusal"), QString{}}, {QStringLiteral("lines"), QStringList{}},
	                {QStringLiteral("values"), QStringList{}}, {QStringLiteral("joins"), 0},
	                {QStringLiteral("leftOut"), QString{}}, {QStringLiteral("from"), QString{}}};
	if (!p->current() || p->updating || p->endpoints.changing())
		return out;
	const bool batch = target == QLatin1String("batch");
	const bool plot = target == QLatin1String("plot");
	const bool allowed = allowMutations();
	const auto set = expandDrop(items, p->endpoints.endpointList(), batch, allowed);
	const auto leftOut = callsWords(set.commands, set.services);
	out[QStringLiteral("from")] = set.from;
	out[QStringLiteral("lines")] = set.lines;
	out[QStringLiteral("leftOut")] = leftOut;
	out[QStringLiteral("leftOutCount")] = set.commands + set.services;
	const auto refuse = [&](const QString& words) {
		out[QStringLiteral("status")] = QStringLiteral("refused");
		out[QStringLiteral("refusal")] = words;
		return out;
	};
	const auto fromWords = [&](const QString& text) {
		return set.from.isEmpty() ? text : words("%1 from %2").arg(text, set.from);
	};
	if (batch) {
		const auto leftOutBatch = actsWords(set.outWrites, set.commands, set.services);
		out[QStringLiteral("leftOut")] = leftOutBatch;
		out[QStringLiteral("allow")] = !leftOutBatch.isEmpty();
		out[QStringLiteral("kinds")] = QVariantMap{{QStringLiteral("reads"), set.reads}, {QStringLiteral("writes"), set.writes},
		                                           {QStringLiteral("commands"), set.joinCommands},
		                                           {QStringLiteral("services"), set.joinServices}};
		if (set.lines.isEmpty())
			return refuse(!leftOutBatch.isEmpty() ? words("Changes are off. Allow changes to add a Command or a Service.")
			                                      : QString{});
		const int count = batchItemCount(set.lines);
		const int limit = p->batch.itemLimit();
		const int room = limit - p->batch.count();
		out[QStringLiteral("count")] = count;
		if (limit <= 0)
			return refuse(words("This device has no Batch."));
		if (count > room)
			return refuse(words("Can't add %L1 items: the Batch holds %L2 items at most and has room for %L3 more.")
			                  .arg(count)
			                  .arg(limit)
			                  .arg(room));
		// An item may repeat an earlier one (a recipe may); the first is named.
		QString again;
		if (const auto* model = p->batch.model())
			for (const auto& line : set.lines) {
				for (const auto& row : model->rows())
					if (row.name == line || line.startsWith(row.name + QLatin1Char('.')) ||
					    line.startsWith(row.name + QLatin1Char('['))) {
						again = row.name.mid(path_grammar::leafStart(row.name));
						break;
					}
				if (!again.isEmpty())
					break;
			}
		const int first = p->batch.count() + 1;
		const auto parts = kindParts(set.reads, set.writes, set.joinCommands, set.joinServices);
		auto text = count == 1 ? words("Drop to add 1 item as item %L1: %2").arg(first).arg(parts)
		                       : words("Drop to add %L1 items as items %L2-%L3: %4").arg(count).arg(first).arg(first + count - 1).arg(parts);
		if (!leftOutBatch.isEmpty())
			text += words(" · %1 left out: changes are off").arg(leftOutBatch);
		if (!again.isEmpty())
			text += words(" · %1 is in the Batch already").arg(again);
		out[QStringLiteral("status")] = QStringLiteral("ok");
		out[QStringLiteral("words")] = text;
		out[QStringLiteral("again")] = again;
		// Where the drop lands, for the "+" row's landing slot (DD-1).
		out[QStringLiteral("first")] = first;
		out[QStringLiteral("where")] = count == 1 ? words("item %L1").arg(first)
		                                          : words("items %L1-%L2").arg(first).arg(first + count - 1);
		return out;
	}
	// The Watchlist and the Plot take values only.
	if (set.lines.isEmpty())
		return refuse(set.commands + set.services > 0
		                  ? (plot ? words("Commands and Services are not values; the Plot draws Fields.")
		                          : words("Commands and Services are not values; the Watchlist takes Fields."))
		                  : QString{});
	int adds = 0, already = 0;
	QStringList values;
	for (const auto& line : set.lines) {
		const auto resolved = p->watch.resolvePath(line, false);
		if (resolved.missing || !resolved.error.isEmpty())
			continue;
		adds += static_cast<int>(resolved.adds);
		already += static_cast<int>(resolved.already);
		if (plot)
			values << p->watch.valuePaths(line);
	}
	out[QStringLiteral("joins")] = adds;
	out[QStringLiteral("already")] = already;
	if (plot) {
		QStringList fresh;
		for (const auto& value : std::as_const(values))
			if (!traces.isPlotted(value))
				fresh << value;
		out[QStringLiteral("values")] = fresh;
		out[QStringLiteral("count")] = int(fresh.size());
		const int room = WatchTraces::limit - int(traces.plotted().size());
		if (values.isEmpty())
			return refuse(words("Nothing here can be plotted on this device."));
		if (fresh.isEmpty())
			return refuse(values.size() == 1 ? words("%1 is on the Plot already.").arg(values.first())
			                                 : words("These %L1 values are on the Plot already.").arg(values.size()));
		if (fresh.size() > room)
			return refuse(words("Can't plot %L1 values: this Plot has %L2 free curves of its %L3.")
			                  .arg(fresh.size())
			                  .arg(room)
			                  .arg(WatchTraces::limit));
		// The Plot reads what the Watchlist does not (RD-1a): nothing joins it.
		const auto text = fresh.size() == 1 ? words("Drop to plot %1").arg(fresh.first())
		                                    : words("Drop to plot %L1 values").arg(fresh.size());
		out[QStringLiteral("status")] = QStringLiteral("ok");
		out[QStringLiteral("words")] = text;
		return out;
	}
	out[QStringLiteral("count")] = adds + already;
	const int room = watchLimit() - watchCount();
	if (adds + already == 0)
		return refuse(words("Nothing here can be watched on this device."));
	if (adds == 0) {
		out[QStringLiteral("status")] = QStringLiteral("held");
		out[QStringLiteral("words")] = set.from.isEmpty() ? words("Everything here is already watched")
		                                                  : words("Everything in %1 is already watched").arg(set.from);
		return out;
	}
	if (adds > room)
		return refuse(words("Can't add %L1 values: the Watchlist has room for %L2 more of its %L3.")
		                  .arg(adds)
		                  .arg(room)
		                  .arg(watchLimit()));
	auto text = fromWords(adds == 1 && set.lines.size() == 1 && already == 0
	                          ? words("Drop to add %1").arg(set.firstPath)
	                          : words("Drop to add %L1 values").arg(adds));
	if (already > 0)
		text += words(" · %L1 already watched").arg(already);
	// A large drop says what polling it costs: the last cycle's time per
	// value, for every value then watched (the pace line's figure).
	if (adds > 1024) {
		const auto pace = p->watch.pace();
		if (pace.cycles > 0 && pace.values > 0 && pace.lastCycleMs > 0) {
			const double seconds = pace.lastCycleMs / pace.values * (pace.values + adds) / 1000.0;
			text += words(" · polling them takes about %1 s a cycle").arg(QLocale().toString(seconds, 'f', 1));
		}
	}
	out[QStringLiteral("status")] = QStringLiteral("ok");
	out[QStringLiteral("words")] = text;
	return out;
}

QVariantMap DynamicConfiguratorProvider::dropOn(const QVariantList& items, const QString& target, WatchTraces* on)
{
	auto p = d;
	auto& traces = on ? *on : p->traces;
	auto plan = dropPlan(items, target, &traces);
	const auto status = plan.value(QStringLiteral("status")).toString();
	plan[QStringLiteral("added")] = 0;
	plan[QStringLiteral("serial")] = 0;
	if (status != QLatin1String("ok") && status != QLatin1String("held")) {
		plan[QStringLiteral("message")] = plan.value(QStringLiteral("refusal"));
		return plan;
	}
	const auto lines = plan.value(QStringLiteral("lines")).toStringList();
	const auto leftOut = plan.value(QStringLiteral("leftOut")).toString();
	const auto from = plan.value(QStringLiteral("from")).toString();
	const int leftOutCount = plan.value(QStringLiteral("leftOutCount")).toInt();
	const auto tail = [&](QString text, const char* what) {
		if (!leftOut.isEmpty())
			text += QCoreApplication::translate("DynamicConfiguratorProvider", what).arg(leftOut);
		return text;
	};
	// "· 1 Command is not a value", "· 3 Commands and 1 Service are not values".
	const char* notValues = leftOutCount == 1 ? " · %1 is not a value" : " · %1 are not values";
	if (target == QLatin1String("batch")) {
		const auto added = addBatchPaths(lines);
		plan[QStringLiteral("status")] = added.value(QStringLiteral("status"));
		plan[QStringLiteral("added")] = added.value(QStringLiteral("added"));
		plan[QStringLiteral("serial")] = added.value(QStringLiteral("serial"));
		plan[QStringLiteral("first")] = added.value(QStringLiteral("first"));
		plan[QStringLiteral("calls")] = added.value(QStringLiteral("calls"));
		const int count = added.value(QStringLiteral("added")).toInt();
		if (added.value(QStringLiteral("status")).toString() != QLatin1String("ok")) {
			plan[QStringLiteral("message")] = added.value(QStringLiteral("message")).toString();
			plan[QStringLiteral("allow")] = added.value(QStringLiteral("allow"));
			return plan;
		}
		// "Added 27 items from power: 23 reads · 3 Commands · 1 Service".
		const auto parts = kindParts(added.value(QStringLiteral("reads")).toInt(), added.value(QStringLiteral("writes")).toInt(),
		                             added.value(QStringLiteral("commands")).toInt(), added.value(QStringLiteral("services")).toInt());
		auto text = count == 1 && lines.size() == 1 ? added.value(QStringLiteral("message")).toString()
		            : !from.isEmpty() ? (count == 1 ? words("Added 1 item from %2: %3") : words("Added %L1 items from %2: %3"))
		                                    .arg(count).arg(from, parts)
		                              : words("Added %L1 items to the Batch: %2").arg(count).arg(parts);
		const auto leftOutBatch = plan.value(QStringLiteral("leftOut")).toString();
		if (!leftOutBatch.isEmpty())
			text += words(" · %1 left out: changes are off").arg(leftOutBatch);
		plan[QStringLiteral("message")] = text;
		return plan;
	}
	if (status == QLatin1String("held")) {
		// Everything is watched: the drop points at those rows.
		QSet<QString> values;
		for (const auto& line : lines) {
			const auto paths = p->watch.valuePaths(line);
			for (const auto& value : paths)
				values.insert(value);
		}
		QVariantList rows;
		if (const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model()))
			for (int row = 0; row < model->count(); ++row)
				if (values.contains(model->index(row, 0).data(WatchlistModel::NameRole).toString()))
					rows.append(row);
		plan[QStringLiteral("rows")] = rows;
		plan[QStringLiteral("message")] = plan.value(QStringLiteral("words"));
		return plan;
	}
	// The Plot: its values are plotted, and read by the Plot's own reader
	// where the Watchlist does not hold them (RD-1a) - no Watchlist row.
	const bool plot = target == QLatin1String("plot");
	if (plot) {
		const auto values = plan.value(QStringLiteral("values")).toStringList();
		const QScopedValueRollback<QString> key(p->dropKey, QStringLiteral("drop.%1").arg(++p->drops));
		const auto plotted = traces.plotMany(values, p->dropKey);
		const int curves = plotted.value(QStringLiteral("added")).toInt();
		plan[QStringLiteral("added")] = curves;
		if (curves == 0) {
			plan[QStringLiteral("status")] = QStringLiteral("refused");
			plan[QStringLiteral("message")] = plotted.value(QStringLiteral("refusal")).toString();
			return plan;
		}
		if (const auto serial = traces.history() ? traces.history()->undoSerial() : 0)
			plan[QStringLiteral("serial")] = serial;
		plan[QStringLiteral("message")] = tail(curves == 1 ? words("Plotted %1").arg(plotted.value(QStringLiteral("last")).toString())
		                                                   : words("Plotted %L1 values").arg(curves),
		                                       notValues);
		return plan;
	}
	const auto added = addWatchPaths(lines);
	plan[QStringLiteral("serial")] = added.value(QStringLiteral("serial"));
	if (added.value(QStringLiteral("status")).toString() != QLatin1String("ok")) {
		plan[QStringLiteral("status")] = added.value(QStringLiteral("status"));
		plan[QStringLiteral("message")] = added.value(QStringLiteral("message"));
		return plan;
	}
	const int count = added.value(QStringLiteral("added")).toInt();
	plan[QStringLiteral("added")] = count;
	auto text = count == 1 && lines.size() == 1 ? words("Added %1").arg(lines.first())
	                                             : words("Added %L1 values").arg(count);
	if (!from.isEmpty() && !(count == 1 && lines.size() == 1))
		text = words("%1 from %2").arg(text, from);
	plan[QStringLiteral("message")] = tail(text, notValues);
	return plan;
}

QVariantMap DynamicConfiguratorProvider::addWatchPaths(const QStringList& given)
{
	auto p = d;
	// A group gives every value under it (WL-10b), as its Fields.
	QStringList lines;
	QString fromGroup;
	const auto list = p->current() && !p->updating ? p->endpoints.endpointList() : QVector<EndpointEntry>{};
	for (const auto& line : given) {
		const auto group = list.isEmpty() ? QString{} : groupNamed(path_grammar::pathOfLine(line), list);
		if (group.isEmpty()) {
			lines << line;
			continue;
		}
		fromGroup = leafName(group);
		const auto entries = underGroup(group, list);
		for (const auto& entry : entries)
			if (entry.category == 1 && entry.readable)
				lines << entry.path;
	}
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("ok")}, {QStringLiteral("added"), 0},
	                   {QStringLiteral("already"), 0}, {QStringLiteral("missing"), QVariantList{}},
	                   {QStringLiteral("refused"), QVariantList{}}};
	if (!p->current() && !p->updating && p->watch.model())
		return p->keepWatchPaths(lines, result);
	if (!p->current() || p->updating || p->endpoints.changing()) {
		result[QStringLiteral("status")] = QStringLiteral("refused");
		result[QStringLiteral("message")] = words("The device is changing; try again in a moment.");
		return result;
	}
	QVector<WatchEntry> add;
	QSet<WatchKey> seen;
	QSet<QString> seenMissing;
	QVariantList missing, refused;
	int already = 0;
	for (const auto& line : std::as_const(lines)) {
		const auto path = path_grammar::pathOfLine(line);
		if (path.isEmpty())
			continue;
		const auto resolved = p->watch.resolvePath(path);
		if (resolved.missing) {
			// Kept as a row, once: a row for it already is enough.
			if (seenMissing.contains(path) || p->watch.unboundRow(path) >= 0) {
				++already;
				continue;
			}
			seenMissing.insert(path);
			missing.append(path);
			add.push_back(p->watch.missingEntry(path));
			continue;
		}
		if (!resolved.error.isEmpty()) {
			refused.append(QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("reason"), resolved.error}});
			continue;
		}
		already += static_cast<int>(resolved.already);
		for (const auto& entry : resolved.entries)
			if (!seen.contains(entry.key)) {
				seen.insert(entry.key);
				add.push_back(entry);
			}
	}
	result[QStringLiteral("missing")] = missing;
	result[QStringLiteral("refused")] = refused;
	result[QStringLiteral("already")] = already;
	if (given.size() == 1 && !fromGroup.isEmpty())
		result[QStringLiteral("from")] = fromGroup;
	if (add.isEmpty())
		return result;
	// All of them or none, as a tree box: a part would leave the paste half done.
	const int room = watchLimit() - watchCount();
	if (add.size() > room) {
		result[QStringLiteral("status")] = QStringLiteral("capacity");
		result[QStringLiteral("message")] =
		    words("These add %L1 values; the Watchlist has room for %L2 more of its %L3. Remove some first.")
		        .arg(add.size())
		        .arg(room)
		        .arg(watchLimit());
		return result;
	}
	QVariantMap added;
	const int from = p->watch.count();
	{
		WatchRows::Changes held{p->rows};
		added = p->watch.addEntries(add);
	}
	if (added.value(QStringLiteral("status")).toString() != QStringLiteral("ok")) {
		result[QStringLiteral("status")] = added.value(QStringLiteral("status"));
		return result;
	}
	const int count = added.value(QStringLiteral("added")).toInt();
	// The values added; the rows kept for paths not on this device are said apart.
	result[QStringLiteral("added")] = count - static_cast<int>(missing.size());
	if (count > 0)
		result[QStringLiteral("serial")] = p->recordAdded(from);
	p->notify();
	return result;
}

QVariantMap DynamicConfiguratorProvider::restoreWatchBindings(const QVariantList& bindings)
{
	return putWatchBindings(bindings, true);
}

QVariantMap DynamicConfiguratorProvider::putWatchBindings(const QVariantList& bindings, bool replace)
{
	auto p = d;
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("added"), 0},
	                   {QStringLiteral("duplicate"), 0}, {QStringLiteral("capacity"), 0},
	                   {QStringLiteral("missing"), QVariantList{}}};
	// Everything addEntries checks first, so a replacement never empties the
	// list and then fails.
	if (!p->current() || p->updating || p->endpoints.changing() || !p->watch.canTellHoldable() ||
	    (replace && bindings.size() > watchLimit()))
		return result;
	QVector<WatchEntry> entries;
	QVariantList missing;
	QSet<WatchKey> seen;
	QSet<QString> seenPaths;
	int duplicate = 0;
	for (qsizetype at = 0; at < bindings.size(); ++at) {
		const auto binding = bindings.at(at).toMap();
		const auto group = binding.value(QStringLiteral("group")).toString();
		const auto name = binding.value(QStringLiteral("name")).toString();
		const auto member = binding.value(QStringLiteral("member")).toString();
		const auto [resolution, entry] = p->watch.resolve(group, name, member);
		if (resolution == DynamicWatchlist::Resolution::Ok) {
			if (seen.contains(entry.key)) {
				++duplicate;  // the same value twice: once is enough
				continue;
			}
			auto named = entry;
			if (named.name.isEmpty())
				named.name = p->watch.pathOf(group, name);
			seen.insert(named.key);
			entries.push_back(named);
			continue;
		}
		missing.append(static_cast<int>(at));
		// Kept as a row by its path, once - only a path that can be written
		// back the same way: a group and a name.
		if (group.isEmpty() || name.isEmpty())
			continue;
		const auto path = p->watch.pathOf(group, name, member.isEmpty() || member.startsWith(QLatin1Char('['))
		                                                   ? member : QLatin1Char('.') + member);
		if (seenPaths.contains(path) || (!replace && p->watch.unboundRow(path) >= 0)) {
			++duplicate;
			continue;
		}
		seenPaths.insert(path);
		entries.push_back(p->watch.missingEntry(path));
	}
	result[QStringLiteral("duplicate")] = duplicate;
	result[QStringLiteral("missing")] = missing;
	WatchRows::Changes held{p->rows};
	if (replace)
		p->watch.clear();
	if (!entries.isEmpty()) {
		const auto added = p->watch.addEntries(entries);
		result[QStringLiteral("capacity")] = added.value(QStringLiteral("capacity"));
		if (added.value(QStringLiteral("status")).toString() != QStringLiteral("ok")) {
			result[QStringLiteral("status")] = added.value(QStringLiteral("status"));
			p->notify();
			return result;
		}
		int kept = 0;
		for (const auto& entry : std::as_const(entries))
			kept += watch_key::isUnresolved(entry.key) ? 1 : 0;
		result[QStringLiteral("added")] = added.value(QStringLiteral("added")).toInt() - kept;
		// A path this device has but cannot watch (a Command now, a name two
		// Fields share) says why, rather than "Not on device"; a struct kept
		// whole becomes its values.
		p->watch.rebindRows();
	}
	result[QStringLiteral("status")] = QStringLiteral("ok");
	p->notify();
	return result;
}

// What a device declares of a value, as its properties list it.
static void declareFacts(QVariantMap& out, const value_limits::Facts& facts)
{
	if (facts.empty())
		return;
	out[QStringLiteral("declared")] = true;
	out[QStringLiteral("unit")] = facts.unit;
	if (facts.range)
		out[QStringLiteral("range")] = value_limits::rangeWords(facts);
	if (facts.hasStep)
		out[QStringLiteral("step")] =
		    facts.unit.isEmpty() ? facts.stepText() : QStringLiteral("%1 %2").arg(facts.stepText(), facts.unit);
	if (facts.hasDefault)
		out[QStringLiteral("defaultWords")] = facts.defaultWords;
}

QVariantMap DynamicConfiguratorProvider::valueProperties(const QString& path) const
{
	auto p = d;
	QVariantMap out{{QStringLiteral("path"), path}, {QStringLiteral("declared"), false}};
	const auto schema = p->schema();
	if (!p->current() || !schema.valid() || path.isEmpty())
		return out;
	// Where a Modbus master reads it, when the device publishes a map (MB-1c).
	if (const auto modbus = modbusLine(path); !modbus.isEmpty())
		out[QStringLiteral("modbus")] = modbus;
	// The array of numbers it is, or is a number of.
	if (const auto array = number_arrays::arrayAt(schema, path); !array.isEmpty())
		out[QStringLiteral("array")] = array;
	const auto utf8 = path.toUtf8();
	declareFacts(out, value_limits::facts(schema, std::string_view(utf8.constData(), std::size_t(utf8.size()))));
	return out;
}

QVariantMap DynamicConfiguratorProvider::replyProperties(const QString& row) const
{
	auto p = d;
	QVariantMap out{{QStringLiteral("declared"), false}};
	const auto schema = p->schema();
	if (!p->current() || !schema.valid() || p->category != 3 || row.isEmpty())
		return out;
	if (const auto modbus = modbusLine(p->selection + QStringLiteral("#response") +
	                                   (row.startsWith(QLatin1Char('[')) ? QString{} : QStringLiteral(".")) + row);
	    !modbus.isEmpty())
		out[QStringLiteral("modbus")] = modbus;
	const auto utf8 = row.toUtf8();
	declareFacts(out, value_limits::replyFacts(schema, p->responseType,
	                                           std::string_view(utf8.constData(), std::size_t(utf8.size()))));
	return out;
}

void DynamicConfiguratorProvider::setModbusMap(const QString& state, const QByteArray& bytes, const QString& problem)
{
	auto& p = *d;
	if (p.modbusState == state && p.modbusBytes == bytes && p.modbusProblem == problem)
		return;
	p.modbusState = state;
	p.modbusBytes = bytes;
	p.modbusProblem = problem;
	p.modbusBuilt = false;
	Q_EMIT modbusMapChanged();
}

ModbusMap* DynamicConfiguratorProvider::modbusMap() const
{
	return d->modbusFacet;
}

PlotFeed* DynamicConfiguratorProvider::plot() const
{
	return d->plotFacet;
}

// A Plot newPlot() made from the provider's traces: known from the first time a
// panel asks for its feed or its drops on, and from then what it plots is read
// for it. Its steps go where the provider's do, unless its host gave it a
// history of its own.
const DynamicConfiguratorProvider::Impl::OtherPlot*
DynamicConfiguratorProvider::Impl::otherPlot(WatchTraces* other)
{
	if (!other || !q || other == &traces || !traces.sharesReadings(*other))
		return nullptr;
	for (const auto& known : otherPlots)
		if (known.traces == other)
			return &known;
	otherPlots.push_back({other, new ProviderPlotFeed(q, other), new ProviderTreeDrops(q, other)});
	if (!other->history())
		other->setHistory(undoHistory);
	std::weak_ptr<Impl> weak = q->d;
	QObject::connect(other, &WatchTraces::plottedChanged, q, [weak] {
		if (const auto p = weak.lock())
			p->syncPlotRows();
	});
	QObject::connect(other, &QObject::destroyed, q, [weak] {
		const auto p = weak.lock();
		if (!p)
			return;
		std::erase_if(p->otherPlots, [](const OtherPlot& known) {
			if (known.traces)
				return false;
			known.feed->deleteLater();
			known.drops->deleteLater();
			return true;
		});
		p->syncPlotRows();
	});
	// What a project put on it before; on the next turn, for a binding asks here.
	if (!other->plotted().isEmpty())
		QMetaObject::invokeMethod(q, [weak] {
			if (const auto p = weak.lock())
				p->syncPlotRows();
		}, Qt::QueuedConnection);
	return &otherPlots.back();
}

PlotFeed* DynamicConfiguratorProvider::feedOf(WatchTraces* traces)
{
	if (traces == &d->traces)
		return d->plotFacet;
	const auto* other = d->otherPlot(traces);
	return other ? other->feed : nullptr;
}

TreeDrops* DynamicConfiguratorProvider::dropsOf(WatchTraces* traces)
{
	if (traces == &d->traces)
		return d->dropsFacet;
	const auto* other = d->otherPlot(traces);
	return other ? other->drops : nullptr;
}
BatchList* DynamicConfiguratorProvider::batch() const
{
	return d->batchFacet;
}

DeviceTree* DynamicConfiguratorProvider::tree() const
{
	return d->treeFacet;
}

TreeDrops* DynamicConfiguratorProvider::drops() const
{
	return d->dropsFacet;
}

ValueDeclarations* DynamicConfiguratorProvider::declarations() const
{
	return d->declarationsFacet;
}

EndpointDetails* DynamicConfiguratorProvider::details() const
{
	return d->detailsFacet;
}

WatchValues* DynamicConfiguratorProvider::watch() const
{
	return d->watchFacet;
}

ProviderModbusMap::ProviderModbusMap(DynamicConfiguratorProvider* provider)
    : ModbusMap(provider), provider_(provider), connected_(provider->connected()), busy_(provider->busy()),
      allowMutations_(provider->allowMutations())
{
	connect(provider, &DynamicConfiguratorProvider::modbusMapChanged, this, &ProviderModbusMap::changed);
	connect(provider, &DynamicConfiguratorProvider::historyChanged, this, &ProviderModbusMap::changed);
	connect(provider, &DynamicConfiguratorProvider::stateChanged, this, [this] {
		const bool connected = provider_->connected(), busy = provider_->busy(),
		           allowMutations = provider_->allowMutations();
		if (connected == connected_ && busy == busy_ && allowMutations == allowMutations_)
			return;
		connected_ = connected;
		busy_ = busy;
		allowMutations_ = allowMutations;
		Q_EMIT changed();
	});
}

bool ProviderModbusMap::connected() const { return provider_->connected(); }
bool ProviderModbusMap::busy() const { return provider_->busy(); }
bool ProviderModbusMap::allowMutations() const { return provider_->allowMutations(); }
void ProviderModbusMap::setAllowMutations(bool allowed) { provider_->setAllowMutations(allowed); }
UndoHistory* ProviderModbusMap::history() const { return provider_->history(); }
QString ProviderModbusMap::state() const { return provider_->modbusMapState(); }
QString ProviderModbusMap::problem() const { return provider_->modbusMapProblem(); }
QString ProviderModbusMap::summary() const { return provider_->modbusMapSummary(); }
QString ProviderModbusMap::line(const QString& path) const { return provider_->modbusLine(path); }
QStringList ProviderModbusMap::facts(const QString& path) const { return provider_->modbusFacts(path); }
int ProviderModbusMap::values(const QString& scope) const { return provider_->modbusValues(scope); }
QString ProviderModbusMap::exportName(const QString& format) const { return provider_->modbusExportName(format); }
QVariantMap ProviderModbusMap::exportTo(const QString& scope, const QUrl& file, const QString& format) const
{
	return provider_->exportModbusMap(scope, file, format);
}

QString DynamicConfiguratorProvider::modbusMapState() const
{
	return d->modbusState;
}

QString DynamicConfiguratorProvider::modbusMapProblem() const
{
	// The session checks what the SDK can; the rows check the join again, so
	// a map they cannot read says why here too.
	if (d->modbusState == QLatin1String("known"))
		return d->modbusRows().problem;
	return d->modbusProblem;
}

QString DynamicConfiguratorProvider::modbusMapSummary() const
{
	if (d->modbusState != QLatin1String("known"))
		return {};
	const auto& map = d->modbusRows();
	return map.problem.isEmpty() ? modbus_rows::summary(map) : QString{};
}

QString DynamicConfiguratorProvider::modbusLine(const QString& path) const
{
	if (d->kept && !d->current())
		return path == d->kept->path ? d->kept->modbus : QString{};
	if (d->modbusState != QLatin1String("known") || path.isEmpty())
		return {};
	return modbus_rows::line(modbus_rows::under(d->modbusRows().rows, path));
}

QStringList DynamicConfiguratorProvider::modbusFacts(const QString& path) const
{
	if (d->kept && !d->current())
		return path == d->kept->path ? d->kept->modbusFacts : QStringList{};
	if (d->modbusState != QLatin1String("known") || path.isEmpty())
		return {};
	return modbus_rows::facts(modbus_rows::under(d->modbusRows().rows, path));
}

int DynamicConfiguratorProvider::modbusValues(const QString& scope) const
{
	if (d->modbusState != QLatin1String("known"))
		return 0;
	return int(modbus_rows::under(d->modbusRows().rows, scope).size());
}

QString DynamicConfiguratorProvider::modbusExportName(const QString& format) const
{
	// Of two boards of one kind two files: with the sign, where the name is the firmware's.
	const bool its = !d->deviceName.isEmpty() && d->who.shown() == d->deviceName;
	return modbus_export::fileName(its ? d->who.told() : d->deviceName, QDate::currentDate(),
	                               format == QLatin1String("csv") ? QStringLiteral("csv") : QStringLiteral("xlsx"));
}

QVariantMap DynamicConfiguratorProvider::exportModbusMap(const QString& scope, const QUrl& file,
                                                         const QString& format) const
{
	if (d->modbusState != QLatin1String("known"))
		return {{QStringLiteral("saved"), false}, {QStringLiteral("error"), tr("The device publishes no Modbus map.")}};
	return modbus_export::save(d->modbusRows(), d->deviceName, scope, file, format);
}

QString DynamicConfiguratorProvider::detailsPath(const QString& row) const
{
	const auto& selection = d->selection;
	if (row.isEmpty())
		return selection;
	return row.startsWith(QLatin1Char('[')) ? selection + row : selection + QLatin1Char('.') + row;
}

QVariantMap DynamicConfiguratorProvider::defaultsUnder(const QString& row) const
{
	return d->values.defaultsUnder(row).map(int(d->replaced.size()));
}

int DynamicConfiguratorProvider::resetDefaultsUnder(const QString& row)
{
	auto p = d;
	const auto found = p->values.defaultsUnder(row);
	if (!found.known || !p->mutate())
		return 0;
	QVector<QPair<QString, QString>> wanted;
	for (const auto& value : found.away)
		wanted.append({value.path, value.defaultText});
	const auto before = p->putTogether(wanted);
	if (before.isEmpty())
		return 0;
	p->replaced = before;
	p->notify();
	return int(before.size());
}

int DynamicConfiguratorProvider::takeBackDefaults()
{
	auto p = d;
	if (p->replaced.isEmpty() || !p->mutate())
		return 0;
	const auto put = p->putTogether(std::exchange(p->replaced, {}));
	p->notify();
	return int(put.size());
}

QString DynamicConfiguratorProvider::watchRangeRefusal(int row, const QString& text) const
{
	auto p = d;
	const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model());
	if (!model || row < 0 || row >= model->count() || text.trimmed().isEmpty())
		return {};
	const auto type = model->valueType(row);
	if (type.enumeration)
		return {};
	// Not read yet: the text as typed, held to the range by the range's type.
	if (!type.valid())
		return model->limitsRefusal(row, text.trimmed());
	const auto encoded = watch_format::encode(text.trimmed(), type, model->rowFormat(row).value_or(model->format()));
	if (!encoded.error.isEmpty())
		return {};
	return model->limitsRefusal(row, watch_format::text(encoded.value, WatchNumberFormat::Dec));
}

QString DynamicConfiguratorProvider::watchEditStep(int row, const QString& text, int direction) const
{
	auto p = d;
	const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model());
	if (!model || row < 0 || row >= model->count() || text.trimmed().isEmpty())
		return {};
	const auto type = model->valueType(row);
	if (!type.valid() || type.enumeration || model->isUnbound(row))
		return {};
	const auto format = model->rowFormat(row).value_or(model->format());
	const auto encoded = watch_format::encode(text.trimmed(), type, format);
	if (!encoded.error.isEmpty())
		return {};
	const auto next = model->limitsStepped(row, watch_format::text(encoded.value, WatchNumberFormat::Dec), direction);
	if (next.isEmpty())
		return {};
	const auto back = watch_format::encode(next, type, WatchNumberFormat::Dec);
	return back.error.isEmpty() ? watch_format::text(back.value, format) : QString{};
}

QVariantMap DynamicConfiguratorProvider::watchEditPreview(int row, const QString& text) const
{
	auto p = d;
	QVariantMap out{{QStringLiteral("preview"), QString{}}, {QStringLiteral("error"), QString{}}};
	const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model());
	if (!model || row < 0 || row >= model->count() || text.trimmed().isEmpty())
		return out;
	const auto type = model->valueType(row);
	const auto typed = text.trimmed();
	// A row never read has no type to say yet; a row without a device writes
	// nothing; an enum is chosen by name, its code only in numbers.
	static const QRegularExpression number(QStringLiteral("^(-?[0-9]+|0[xX][0-9A-Fa-f_]+)$"));
	if (!type.valid() || model->isUnbound(row) || (type.enumeration && !number.match(typed).hasMatch()))
		return out;
	// A start not yet a number ("-", "0x", "1e") is judged on Enter, not on the key.
	static const QRegularExpression unfinished(QStringLiteral("^([-+]|0[xX]|.*[eE][-+]?|.*\\.)$"));
	if (unfinished.match(typed).hasMatch())
		return out;
	const auto encoded = watch_format::encode(typed, type, model->rowFormat(row).value_or(model->format()));
	if (!encoded.error.isEmpty()) {
		out[QStringLiteral("error")] = encoded.error;
		return out;
	}
	// The device's range (VL-1), on the number the text encodes - a float's
	// hex is its bits, so the decimal form is what is compared.
	if (const auto refusal = model->limitsRefusal(row, watch_format::text(encoded.value, WatchNumberFormat::Dec));
	    !refusal.isEmpty()) {
		out[QStringLiteral("error")] = refusal;
		return out;
	}
	const bool hex = watch_format::isHex(typed);
	const auto shown = watch_format::text(encoded.value, hex ? WatchNumberFormat::Dec : WatchNumberFormat::Hex);
	if (shown.isEmpty())
		return out;
	// A float's hex is its bits, not its number: said so.
	const bool real = type.scalar == WatchScalar::F32 || type.scalar == WatchScalar::F64;
	out[QStringLiteral("preview")] = !hex && real
	    ? QStringLiteral("= %1 (%2 bits)").arg(shown, type.scalar == WatchScalar::F32 ? QStringLiteral("f32") : QStringLiteral("f64"))
	    : QStringLiteral("= ") + shown;
	return out;
}

QStringList DynamicConfiguratorProvider::watchDefaultLines(const QVariantList& rows) const
{
	QStringList lines;
	const auto* model = qobject_cast<const WatchlistModel*>(d->watch.model());
	if (!model)
		return lines;
	for (const auto& source : rows) {
		const int row = source.toInt();
		if (row < 0 || row >= model->count())
			continue;
		const auto value = model->defaultText(row);
		if (!value.isEmpty())
			lines << model->data(model->index(row, 0), WatchlistModel::NameRole).toString() + QStringLiteral(" = ") + value;
	}
	return lines;
}

// The first Field of those values that a Batch line would write only a part
// of, or empty: a value inside a struct is written with the whole Field, unless
// it is all of it. A path no longer on the device is the Batch's to refuse.
QString DynamicConfiguratorProvider::Impl::writtenWhole(const QStringList& paths) const
{
	if (paths.isEmpty())
		return {};
	const auto list = endpoints.endpointList();
	const auto known = schema();
	QSet<QString> alone; // Fields whose one member is all of them
	for (const auto& path : paths) {
		const auto pick = endpoint_paths::resolve(path, list);
		if (pick.status != QStringLiteral("adds") || !pick.member || alone.contains(pick.matches.first().path))
			continue;
		const auto& field = pick.matches.first();
		const auto* endpoint = known.endpoint(telemetry::descriptor::Category::Field, field.id);
		const auto members = request_arguments::arguments(known, endpoint ? endpoint->typeId : TypeId{});
		if (members.size() != 1 || !members.front().scalar)
			return field.path;
		alone.insert(field.path);
	}
	return {};
}

QString DynamicConfiguratorProvider::watchDefaultsRefusal(const QVariantList& rows) const
{
	const auto* model = qobject_cast<const WatchlistModel*>(d->watch.model());
	QStringList paths;
	for (const auto& source : rows)
		if (const int row = source.toInt(); model && row >= 0 && row < model->count() && !model->defaultText(row).isEmpty())
			paths << model->data(model->index(row, 0), WatchlistModel::NameRole).toString();
	const auto field = d->writtenWhole(paths);
	return field.isEmpty() ? QString{}
	                       : batchWords("%1 is written whole: the Batch would write zero over its other values. Reset it in Details.")
	                             .arg(field);
}

QString DynamicConfiguratorProvider::watchSetRefusal(const QVariantList& rows) const
{
	const auto* model = qobject_cast<const WatchlistModel*>(d->watch.model());
	QStringList paths;
	for (const auto& source : rows)
		if (const int row = source.toInt(); watchSetEntry(row).value(QStringLiteral("differs")).toBool())
			paths << model->data(model->index(row, 0), WatchlistModel::NameRole).toString();
	const auto field = d->writtenWhole(paths);
	return field.isEmpty() ? QString{}
	                       : batchWords("%1 is written whole: the Batch would write zero over its other values. Write each saved "
	                                    "value from its row's menu.")
	                             .arg(field);
}

QString DynamicConfiguratorProvider::watchFormat() const
{
	return watch_format::name(d->watchFormat);
}

void DynamicConfiguratorProvider::setWatchFormat(const QString& format)
{
	auto p = d;
	const auto parsed = watch_format::parse(format);
	if (!parsed || *parsed == p->watchFormat)
		return;
	p->putFormat(*parsed);
	++p->formatRevision;
	p->notify();
}

bool DynamicConfiguratorProvider::chooseWatchFormat(const QString& format)
{
	auto p = d;
	const auto parsed = watch_format::parse(format);
	if (!parsed)
		return false;
	if (*parsed == p->watchFormat)
		return true;
	// A format chosen is one step (WL-2c); choices within two seconds merge,
	// and one back where they started leaves none.
	const auto before = p->formatState({}, true);
	p->putFormat(*parsed);
	++p->formatRevision;
	p->recordWatch(tr("Show the Watchlist %1").arg(Impl::formatWords(watch_format::name(*parsed))),
	               QStringLiteral("watch.format"), before, p->formatState({}, true), QStringLiteral("watch.format:"));
	p->notify();
	return true;
}

bool DynamicConfiguratorProvider::setWatchRowFormat(const QVariantList& rows, const QString& format)
{
	auto p = d;
	auto* model = qobject_cast<WatchlistModel*>(p->watch.model());
	const auto parsed = watch_format::parse(format);
	if (!model || (!format.isEmpty() && !parsed))
		return false;
	QVector<int> chosen;
	for (const auto& row : rows) {
		bool ok = false;
		const int at = row.toInt(&ok);
		if (!ok || at < 0 || at >= model->count())
			return false;
		chosen.push_back(at);
	}
	const auto target = format.isEmpty() ? std::nullopt : parsed;
	const auto formatsBefore = model->pathFormats();
	QStringList paths;
	for (const int row : std::as_const(chosen))
		if (const auto path = model->index(row, 0).data(WatchlistModel::NameRole).toString(); !paths.contains(path))
			paths << path;
	const auto before = p->formatState(paths, false);
	bool done = true;
	{
		WatchRows::Changes held{p->rows};
		for (const int row : std::as_const(chosen))
			done = model->setRowFormat(row, target) && done;
	}
	if (model->pathFormats() != formatsBefore) {
		// One step for all the rows given; the same rows again within two
		// seconds merge into it.
		++p->formatRevision;
		const auto what = paths.size() == 1 ? paths.first() : tr("%L1 values").arg(paths.size());
		auto sorted = paths;
		std::sort(sorted.begin(), sorted.end());
		p->recordWatch(format.isEmpty() ? tr("Show %1 like the Watchlist").arg(what)
		                                : tr("Show %1 %2").arg(what, Impl::formatWords(format)),
		               QStringLiteral("watch.format"), before, p->formatState(paths, false),
		               QStringLiteral("watch.format:%1").arg(qHash(sorted.join(QLatin1Char('\n')))));
	}
	p->notify();
	return done;
}

int DynamicConfiguratorProvider::watchOwnFormatCount() const
{
	return d->ownFormatRows();
}

bool DynamicConfiguratorProvider::watchFormatsDiffer() const
{
	if (d->watchFormat != WatchNumberFormat::Original)
		return true;
	const auto* model = qobject_cast<const WatchlistModel*>(d->watch.model());
	for (int row = 0; model && row < model->count(); ++row)
		if (const auto own = model->rowFormat(row); own && *own != WatchNumberFormat::Original)
			return true;
	return false;
}

QVariantMap DynamicConfiguratorProvider::resetWatchFormats()
{
	auto p = d;
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("unchanged")}, {QStringLiteral("rows"), 0}};
	const auto formats = p->pathFormats();
	if (p->watchFormat == WatchNumberFormat::Original && formats.isEmpty())
		return result;
	const int rows = p->ownFormatRows();
	const auto paths = formats.keys();
	const auto before = p->formatState(paths, true);
	if (!p->putPathFormats({})) {
		result[QStringLiteral("status")] = QStringLiteral("refused");
		return result;
	}
	p->putFormat(WatchNumberFormat::Original);
	++p->formatRevision;
	result[QStringLiteral("serial")] = p->recordWatch(tr("Reset number formats to Original"), QStringLiteral("watch.format"),
	                                                  before, p->formatState(paths, true));
	p->notify();
	result[QStringLiteral("status")] = QStringLiteral("ok");
	result[QStringLiteral("rows")] = rows;
	return result;
}

QVariantMap DynamicConfiguratorProvider::watchRowFormats() const
{
	const auto* model = qobject_cast<const WatchlistModel*>(d->watch.model());
	const auto formats = model ? model->pathFormats() : d->rowFormats;
	QVariantMap saved;
	for (auto at = formats.cbegin(); at != formats.cend(); ++at)
		saved.insert(at.key(), watch_format::name(at.value()));
	return saved;
}

QStringList DynamicConfiguratorProvider::watchRangeBeyond() const
{
	const auto* model = qobject_cast<const WatchlistModel*>(d->watch.model());
	return model ? model->rangeBeyondNames() : QStringList{};
}

int DynamicConfiguratorProvider::watchRowOf(const QString& path) const
{
	const auto* model = qobject_cast<const WatchlistModel*>(d->watch.model());
	return model ? model->rowOfName(path) : -1;
}

QVariantMap DynamicConfiguratorProvider::watchLimits() const
{
	QVariantMap saved;
	for (auto at = d->limits.cbegin(); at != d->limits.cend(); ++at)
		saved.insert(at.key(), Impl::limitValue(at.value()));
	return saved;
}

QVariantMap DynamicConfiguratorProvider::setWatchLimits(const QVariantList& rows, const QVariant& low, const QVariant& high)
{
	auto p = d;
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("refused")}};
	const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model());
	Impl::Limit limit;
	if (!model || !Impl::bound(low, limit.low) || !Impl::bound(high, limit.high)) {
		result[QStringLiteral("message")] = tr("Type a number for Low or High, or leave it empty.");
		return result;
	}
	if (!std::isnan(limit.low) && !std::isnan(limit.high) && !(limit.low < limit.high)) {
		result[QStringLiteral("message")] = tr("Low must be below High.");
		return result;
	}
	QStringList paths;
	for (const auto& row : rows) {
		bool ok = false;
		const int at = row.toInt(&ok);
		if (!ok || at < 0 || at >= model->count()) {
			result[QStringLiteral("message")] = tr("That row is not in the Watchlist.");
			return result;
		}
		if (const auto path = model->index(at, 0).data(WatchlistModel::NameRole).toString(); !paths.contains(path))
			paths << path;
	}
	const bool clear = std::isnan(limit.low) && std::isnan(limit.high);
	if (paths.isEmpty() || (!clear && p->limits.size() + paths.size() > Impl::limitsKept + p->limitState(paths).size())) {
		result[QStringLiteral("message")] = paths.isEmpty() ? tr("Choose a value first.")
		                                                    : tr("The Watchlist keeps limits for %L1 values.").arg(Impl::limitsKept);
		return result;
	}
	const auto before = p->limitState(paths);
	for (const auto& path : std::as_const(paths)) {
		if (clear)
			p->limits.remove(path);
		else
			p->limits.insert(path, limit);
	}
	p->limitsToTraces();
	const auto after = p->limitState(paths);
	if (after == before) {
		result[QStringLiteral("status")] = QStringLiteral("unchanged");
		return result;
	}
	// Each Apply its own step: a limit is typed, never stepped through.
	const auto what = paths.size() == 1 ? paths.first() : tr("%L1 values").arg(paths.size());
	result[QStringLiteral("serial")] =
	    p->recordWatch(clear ? tr("Clear the limits of %1").arg(what) : tr("Set the limits of %1").arg(what), QStringLiteral("watch.limits"),
	                   before, after);
	result[QStringLiteral("status")] = QStringLiteral("ok");
	p->notify();
	return result;
}

QVariantMap DynamicConfiguratorProvider::saveWatchSet(const QUrl& file, const QVariantList& rows)
{
	auto p = d;
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("saved"), 0},
	                   {QStringLiteral("skipped"), 0}};
	const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model());
	const auto local = file.isLocalFile() ? file.toLocalFile() : QString{};
	if (!model || local.isEmpty()) {
		result[QStringLiteral("message")] = tr("Choose a file on this computer.");
		return result;
	}
	QVector<int> chosen;
	for (const auto& row : rows) {
		bool ok = false;
		const int at = row.toInt(&ok);
		if (!ok || at < 0 || at >= model->count()) {
			result[QStringLiteral("message")] = tr("That row is not in the Watchlist.");
			return result;
		}
		chosen << at;
	}
	if (rows.isEmpty())
		for (int at = 0; at < model->count(); ++at)
			chosen << at;
	QStringList lines{QStringLiteral("# Telemetry parameter set"),
	                  QStringLiteral("# device: %1").arg(deviceName().isEmpty() ? tr("not named") : deviceName()),
	                  QStringLiteral("# saved: %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate))};
	QSet<QString> seen;
	int saved = 0, skipped = 0;
	for (const int at : std::as_const(chosen)) {
		const auto index = model->index(at, 0);
		const auto path = index.data(WatchlistModel::NameRole).toString();
		if (seen.contains(path))
			continue;
		seen.insert(path);
		const auto text = model->writableText(at);
		if (!index.data(WatchlistModel::WritableRole).toBool() || text.isEmpty()) {
			++skipped;
			continue;
		}
		lines << path + QStringLiteral(" = ") + text;
		++saved;
	}
	result[QStringLiteral("skipped")] = skipped;
	if (saved == 0) {
		result[QStringLiteral("message")] = tr("Nothing to save: no value here can be written and has been read.");
		return result;
	}
	QSaveFile out(local);
	if (!out.open(QIODevice::WriteOnly | QIODevice::Text) || out.write((lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8()) < 0 ||
	    !out.commit()) {
		result[QStringLiteral("message")] = tr("%1 could not be written: %2").arg(QFileInfo(local).fileName(), out.errorString());
		return result;
	}
	result[QStringLiteral("status")] = QStringLiteral("ok");
	result[QStringLiteral("saved")] = saved;
	result[QStringLiteral("message")] =
	    skipped > 0 ? tr("Saved %L1 values to %2 · %L3 left out: not writable or not read").arg(saved).arg(QFileInfo(local).fileName()).arg(skipped)
	                : tr("Saved %L1 values to %2").arg(saved).arg(QFileInfo(local).fileName());
	return result;
}

QVariantMap DynamicConfiguratorProvider::loadWatchSet(const QUrl& file)
{
	auto p = d;
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("values"), 0},
	                   {QStringLiteral("ignored"), 0}};
	const auto local = file.isLocalFile() ? file.toLocalFile() : QString{};
	const auto name = QFileInfo(local).fileName();
	QFile in(local);
	if (local.isEmpty() || !in.open(QIODevice::ReadOnly | QIODevice::Text)) {
		result[QStringLiteral("message")] = local.isEmpty() ? tr("Choose a file on this computer.")
		                                                    : tr("%1 could not be read: %2").arg(name, in.errorString());
		return result;
	}
	if (in.size() > Impl::setBytes) {
		result[QStringLiteral("message")] = tr("%1 is larger than a parameter set can be (8 MB).").arg(name);
		return result;
	}
	QStringList paths;
	QHash<QString, QString> values;
	int ignored = 0;
	const auto parts = QString::fromUtf8(in.readAll()).split(QLatin1Char('\n'));
	for (const auto& raw : parts) {
		const auto line = raw.trimmed();
		if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
			continue;
		const auto at = line.indexOf(QStringLiteral(" = "));
		const auto path = at > 0 ? line.left(at).trimmed() : QString{};
		const auto value = at > 0 ? line.mid(at + 3).trimmed() : QString{};
		if (path.isEmpty() || value.isEmpty()) {
			++ignored;
			continue;
		}
		if (!values.contains(path))
			paths << path;
		values.insert(path, value);
		if (paths.size() > Impl::setKept) {
			result[QStringLiteral("message")] = tr("%1 has more values than a parameter set can hold (%L2).").arg(name).arg(Impl::setKept);
			return result;
		}
	}
	result[QStringLiteral("ignored")] = ignored;
	if (paths.isEmpty()) {
		result[QStringLiteral("message")] = tr("%1 has no \"path = value\" line.").arg(name);
		return result;
	}
	p->setPaths = paths;
	p->setValues = values;
	p->setName = name;
	p->notify();
	result[QStringLiteral("status")] = QStringLiteral("ok");
	result[QStringLiteral("values")] = int(paths.size());
	result[QStringLiteral("message")] =
	    ignored > 0 ? tr("Comparing with %1: %L2 values · %L3 lines not read").arg(name).arg(paths.size()).arg(ignored)
	                : tr("Comparing with %1: %L2 values").arg(name).arg(paths.size());
	return result;
}

void DynamicConfiguratorProvider::clearWatchSet()
{
	auto p = d;
	if (p->setName.isEmpty() && p->setPaths.isEmpty())
		return;
	p->setPaths.clear();
	p->setValues.clear();
	p->setName.clear();
	p->notify();
}

QVariantMap DynamicConfiguratorProvider::watchSet() const
{
	QVariantMap out;
	for (auto at = d->setValues.cbegin(); at != d->setValues.cend(); ++at)
		out.insert(at.key(), at.value());
	return out;
}

QString DynamicConfiguratorProvider::watchSetName() const
{
	return d->setName;
}

QVariantMap DynamicConfiguratorProvider::watchSetEntry(int row) const
{
	const auto* model = qobject_cast<const WatchlistModel*>(d->watch.model());
	if (!model || d->setPaths.isEmpty() || row < 0 || row >= model->count())
		return {};
	const auto path = model->index(row, 0).data(WatchlistModel::NameRole).toString();
	const auto current = model->writableText(row);
	QVariantMap entry{{QStringLiteral("current"), current}, {QStringLiteral("differs"), false}};
	if (const auto saved = d->setValues.constFind(path); saved != d->setValues.cend()) {
		entry.insert(QStringLiteral("saved"), saved.value());
		entry.insert(QStringLiteral("differs"), !current.isEmpty() && current != saved.value());
	}
	return entry;
}

QStringList DynamicConfiguratorProvider::watchSetMissing() const
{
	const auto* model = qobject_cast<const WatchlistModel*>(d->watch.model());
	QSet<QString> watched;
	for (int row = 0; model && row < model->count(); ++row)
		watched.insert(model->index(row, 0).data(WatchlistModel::NameRole).toString());
	QStringList missing;
	for (const auto& path : std::as_const(d->setPaths))
		if (!watched.contains(path))
			missing << path;
	return missing;
}

bool DynamicConfiguratorProvider::restoreWatchLimits(const QVariantMap& limits)
{
	auto p = d;
	if (limits.size() > Impl::limitsKept)
		return false;
	QHash<QString, Impl::Limit> parsed;
	for (auto at = limits.cbegin(); at != limits.cend(); ++at) {
		const auto limit = Impl::parseLimit(at.value());
		if (at.key().isEmpty() || !limit)
			return false;
		parsed.insert(at.key(), *limit);
	}
	p->limits = std::move(parsed);
	p->limitsToTraces();
	p->notify();
	return true;
}

bool DynamicConfiguratorProvider::setWatchRowFormats(const QVariantMap& formats)
{
	auto p = d;
	QHash<QString, WatchNumberFormat> parsed;
	for (auto at = formats.cbegin(); at != formats.cend(); ++at) {
		const auto format = watch_format::parse(at.value().toString());
		if (at.key().isEmpty() || !format)
			return false;
		parsed.insert(at.key(), *format);
	}
	if (parsed.size() > WatchlistModel::formatLimit || !p->putPathFormats(std::move(parsed)))
		return false;
	++p->formatRevision;
	p->notify();
	return true;
}

void DynamicConfiguratorProvider::clearWatch()
{
	auto p = d;
	// Every row as it is, for the step: its place, its path and its format.
	QVector<WatchlistModel::Removed> rows;
	QHash<WatchKey, std::optional<WatchNumberFormat>> formats;
	if (const auto* model = qobject_cast<const WatchlistModel*>(p->watch.model()))
		for (int row = 0; row < model->count(); ++row) {
			const auto key = model->key(row);
			rows.push_back({row, WatchEntry::of(key, model->index(row, 0).data(WatchlistModel::NameRole).toString())});
			formats.insert(key, model->rowFormat(row));
		}
	p->watch.clear();
	if (!rows.isEmpty() && p->watch.count() == 0)
		p->recordRemoved(rows, formats, true);
}

int DynamicConfiguratorProvider::watchRevision() const
{
	return static_cast<int>((d->watch.membership() + d->plotWatch.membership() + d->treeEpoch + d->availability +
	                         d->formatRevision) &
	                        0x7fffffffU);
}

UndoHistory* DynamicConfiguratorProvider::history() const
{
	return d->undoHistory;
}

void DynamicConfiguratorProvider::setHistory(UndoHistory* history)
{
	if (d->undoHistory == history)
		return;
	UndoHistory* before = d->undoHistory;
	d->undoHistory = history;
	// The live Plots' changes and the Batch's go to the same history; a Plot
	// with one of its own keeps it.
	d->traces.setHistory(history);
	for (const auto& other : d->otherPlots)
		if (other.traces && (!other.traces->history() || other.traces->history() == before))
			other.traces->setHistory(history);
	d->batch.setHistory(history);
	Q_EMIT historyChanged();
}

bool DynamicConfiguratorProvider::polls(quint64 key) const
{
	return d->watch.active() && d->held().contains(key);
}

int DynamicConfiguratorProvider::watchState(const QModelIndex& index) const
{
	auto p = d;
	if (!p->current() || p->updating || p->endpoints.changing() || !index.isValid() ||
	    index.model() != &p->endpoints)
		return -1;
	p->ensureCoverage();
	using Role = EndpointModel::Role;
	if (index.data(Role::PreviewChildRole).toBool())
		return p->coverage.memberState(index.data(Role::PreviewFieldIdRole).toUInt(),
		                               index.data(Role::WatchLeafFirstRole).toUInt(),
		                               index.data(Role::WatchLeafCountRole).toUInt(), p->held(),
		                               p->watch.membership());
	return p->coverage.state(index, p->held(), p->watch.membership());
}

QVariantList DynamicConfiguratorProvider::watchBindings() const
{
	auto p = d;
	QVariantList saved;
	// Without a device every row is kept by its path (WL-4c) and saved so.
	if (p->current() && !p->watch.canTellHoldable())
		return saved;
	for (int row = 0; row < p->watch.count(); ++row) {
		const auto binding = p->watch.binding(row);
		if (binding.isEmpty())
			return {};
		saved.push_back(binding);
	}
	return saved;
}

QVariantMap DynamicConfiguratorProvider::addWatchBindings(const QVariantList& bindings)
{
	return putWatchBindings(bindings, false);
}

QVariantMap DynamicConfiguratorProvider::watchTally(const QModelIndex& index) const
{
	auto p = d;
	if (!p->current() || p->updating || p->endpoints.changing() || !index.isValid() ||
	    index.model() != &p->endpoints)
		return {};
	p->ensureCoverage();
	using Role = EndpointModel::Role;
	qint64 watched = 0, total = 0;
	QString kind = index.data(Role::WatchLeafKindRole).toString();
	if (index.data(Role::PreviewChildRole).toBool()) {
		const auto field = index.data(Role::PreviewFieldIdRole).toUInt();
		const auto first = index.data(Role::WatchLeafFirstRole).toUInt();
		total = index.data(Role::WatchLeafCountRole).toUInt();
		if (total == 0 || !p->coverage.aggregate(field))
			return {};
		watched = p->coverage.countIn(field, first, quint32(total), p->held(), p->watch.membership());
	} else {
		const auto tally = p->coverage.tally(index, p->held(), p->watch.membership());
		if (!tally)
			return {};
		watched = tally->watched;
		total = tally->total;
		if (!index.data(Role::IsEndpointRole).toBool())
			kind = tally->aggregates > 0 ? QStringLiteral("values") : QStringLiteral("fields");
	}
	if (kind.isEmpty())
		kind = QStringLiteral("values");
	return {{QStringLiteral("watched"), watched}, {QStringLiteral("total"), total},
	        {QStringLiteral("kind"), kind}};
}

QString DynamicConfiguratorProvider::watchRefusal(const QModelIndex& index) const
{
	auto p = d;
	// Until the Watchlist can tell what it holds, a box is not refused yet.
	if (!p->current() || p->updating || p->endpoints.changing() || !index.isValid() ||
	    index.model() != &p->endpoints || !p->watch.canTellHoldable() || watchState(index) >= 0)
		return {};
	using Role = EndpointModel::Role;
	// A group holds Fields, Commands and Services alike (one tree, 14.1): one
	// with no Field has no box at all, as a Command has none.
	const bool group = index.data(Role::KindRole).toString() == QLatin1String("group");
	if (group ? index.data(Role::FieldCountRole).toUInt() == 0
	          : index.data(Role::CategoryRole).toInt() != static_cast<int>(telemetry::descriptor::Category::Field))
		return {};
	// The Field a row belongs to, by its path: the row itself or the nearest
	// endpoint above a member.
	auto field = index;
	while (field.isValid() && !field.data(Role::IsEndpointRole).toBool())
		field = field.parent();
	const auto path = [&p](const QModelIndex& at) {
		return p->endpoints.pathOf(at);
	};
	// A Field's reason; a value row inside it gives its Field's.
	const auto reason = [&p, &path](const QModelIndex& at) -> QString {
		if (!at.data(Role::ReadableRole).toBool())
			return tr("%1 is write only, so it can't be watched.").arg(path(at));
		if (!at.data(Role::PreviewAggregateRole).toBool())
			return {};
		if (at.data(Role::WatchLeafCountRole).toUInt() == 0)
			return tr("%1 has no values to watch.").arg(path(at));
		if (at.data(Role::WireBytesRole).toUInt() > workbenchSnapshotBytes)
			return tr("%1 is larger than the Watchlist reads at once (64 KiB), so it can't be watched.").arg(path(at));
		if (!p->watch.readsMembers())
			return tr("This connection can't read struct members, so %1 can't be watched.").arg(path(at));
		return {};
	};
	if (index.data(Role::PreviewChildRole).toBool() || index.data(Role::IsEndpointRole).toBool())
		return field.isValid() ? reason(field) : QString{};
	// A group of Fields the Watchlist can hold none of.
	return p->endpoints.rowCount(index) > 0
	    ? tr("Nothing in %1 can be watched.").arg(p->endpoints.pathOf(index))
	    : QString{};
}

QVariantMap DynamicConfiguratorProvider::setWatchMany(const QVariantList& indexes, bool watched)
{
	auto p = d;
	QVariantMap result{{QStringLiteral("status"), QStringLiteral("refused")},
	                   {QStringLiteral("changed"), 0}, {QStringLiteral("unchanged"), 0},
	                   {QStringLiteral("fields"), 0}, {QStringLiteral("room"), 0},
	                   {QStringLiteral("values"), false}};
	// A read or a write in Details does not hold the tree's boxes, nor does
	// polling (the Watchlist takes changes between two reads); a model update
	// and a stale connection do.
	if (!p->current() || p->updating || p->endpoints.changing())
		return result;
	p->ensureCoverage();
	using Role = EndpointModel::Role;
	// Whole Fields by key, and per struct or array Field the ranges of its
	// values asked for, merged so a value counts once.
	QVector<WatchCoverage::Holdable> whole;
	QSet<quint64> seen;
	struct Span {
		quint32 first = 0, count = 0;
	};
	QHash<quint32, std::vector<Span>> spans;
	QVector<quint32> order;
	// Tree order: a whole Field (its place in whole) or a struct's values
	// (its id), as each is first met.
	QVector<std::pair<bool, quint32>> items;
	const auto span = [&spans, &order, &items](quint32 field, quint32 first, quint32 count) {
		if (count == 0)
			return;
		if (!spans.contains(field)) {
			order.push_back(field);
			items.push_back({false, field});
		}
		spans[field].push_back({first, count});
	};
	for (const auto& value : indexes) {
		const auto index = value.value<QModelIndex>();
		if (!value.canConvert<QModelIndex>() || !index.isValid() || index.model() != &p->endpoints) {
			result[QStringLiteral("status")] = QStringLiteral("invalid");
			return result;
		}
		if (index.data(Role::PreviewChildRole).toBool()) {
			const auto field = index.data(Role::PreviewFieldIdRole).toUInt();
			if (!p->coverage.aggregate(field)) {
				result[QStringLiteral("status")] = QStringLiteral("stale");
				return result;
			}
			span(field, index.data(Role::WatchLeafFirstRole).toUInt(),
			     index.data(Role::WatchLeafCountRole).toUInt());
			continue;
		}
		// An index of a tree since replaced, or past the walk's bounds.
		if (!p->coverage.contains(index)) {
			result[QStringLiteral("status")] = QStringLiteral("stale");
			return result;
		}
		const auto holdable = p->coverage.holdableUnder(index);
		for (const auto& field : holdable) {
			if (field.aggregate)
				span(watch_key::field(field.key), 0, field.leaves);
			else if (!seen.contains(field.key)) {
				seen.insert(field.key);
				items.push_back({true, quint32(whole.size())});
				whole.push_back(field);
			}
		}
	}
	qint64 total = whole.size();
	for (auto& ranges : spans) {
		std::sort(ranges.begin(), ranges.end(),
		          [](const Span& a, const Span& b) { return a.first < b.first; });
		std::vector<Span> merged;
		for (const auto& range : ranges) {
			if (!merged.empty() && range.first <= quint64{merged.back().first} + merged.back().count) {
				const auto end = (std::max)(quint64{merged.back().first} + merged.back().count,
				                            quint64{range.first} + range.count);
				merged.back().count = quint32(end - merged.back().first);
			} else {
				merged.push_back(range);
			}
		}
		ranges = std::move(merged);
		for (const auto& range : ranges)
			total += range.count;
	}
	const auto& held = p->held();
	const auto membership = p->watch.membership();
	const int room = watchlistRowLimit - p->watch.count();
	result[QStringLiteral("fields")] = total;
	result[QStringLiteral("room")] = room;
	result[QStringLiteral("values")] = !spans.isEmpty();
	const auto watchedIn = [&](quint32 field, const Span& range) {
		return p->coverage.watchedIn(field, range.first, range.count, held, membership);
	};
	if (watched) {
		qint64 adding = 0;
		for (const auto& field : whole)
			adding += held.contains(field.key) ? 0 : 1;
		for (const auto field : order)
			for (const auto& range : spans.value(field))
				adding += qint64(range.count) -
				          p->coverage.countIn(field, range.first, range.count, held, membership);
		result[QStringLiteral("unchanged")] = total - adding;
		result[QStringLiteral("adding")] = adding;
		// All of them or none: a part would leave the box partly ticked, and the
		// next tick would try again. Counted before any row is made.
		if (adding > room) {
			result[QStringLiteral("status")] = QStringLiteral("capacity");
			return result;
		}
		QVector<WatchEntry> add;
		for (const auto& [isWhole, at] : items) {
			if (isWhole) {
				const auto& field = whole[qsizetype(at)];
				if (!held.contains(field.key))
					add.push_back(WatchEntry::of(field.key, field.name));
				continue;
			}
			const auto field = at;
			const auto holdable = p->coverage.aggregate(field);
			for (const auto& range : spans.value(field)) {
				const auto entries =
				    holdable ? p->watch.entries(field, range.first, range.count, holdable->name) : std::nullopt;
				if (!entries) {
					result[QStringLiteral("status")] = QStringLiteral("stale");
					return result;
				}
				add += *entries;
			}
		}
		if (!add.isEmpty()) {
			QVariantMap added;
			const int from = p->watch.count();
			{
				WatchRows::Changes held{p->rows};
				added = p->watch.addEntries(add);
			}
			if (added.value(QStringLiteral("status")).toString() != QStringLiteral("ok")) {
				result[QStringLiteral("status")] = added.value(QStringLiteral("status"));
				return result;
			}
			const int count = added.value(QStringLiteral("added")).toInt();
			result[QStringLiteral("changed")] = count;
			if (count > 0)
				result[QStringLiteral("serial")] = p->recordAdded(from);
		}
	} else {
		QSet<WatchKey> keys;
		for (const auto& field : std::as_const(whole))
			if (held.contains(field.key))
				keys.insert(field.key);
		for (const auto field : order)
			for (const auto& range : spans.value(field))
				for (const auto ordinal : watchedIn(field, range))
					keys.insert(watch_key::member(field, ordinal));
		result[QStringLiteral("unchanged")] = total - keys.size();
		if (!keys.isEmpty()) {
			const auto formats = p->formatsOf(keys);
			QVector<WatchlistModel::Removed> removed;
			{
				WatchRows::Changes held{p->rows};
				removed = p->watch.removeMany(keys);
			}
			if (removed.isEmpty())
				return result;
			result[QStringLiteral("changed")] = static_cast<int>(removed.size());
			result[QStringLiteral("serial")] = p->recordRemoved(removed, formats);
		}
	}
	result[QStringLiteral("status")] = QStringLiteral("ok");
	p->notify();
	return result;
}

void DynamicConfiguratorProvider::refreshWatch()
{
	auto p = d;
	p->watch.begin(false);
	if (p->plotWatch.count() > 0)
		p->plotWatch.begin(false);
}

// Start reads the Watchlist's rows and the Plot's own (RD-1a), whichever has
// something on this device.
void DynamicConfiguratorProvider::startWatch()
{
	auto p = d;
	const bool watched = p->watch.begin(true);
	const bool plotted = p->plotWatch.count() > 0 && p->plotWatch.begin(true);
	if ((watched || plotted) && p->current())
		p->pollDevice = p->who;
}

bool DynamicConfiguratorProvider::canWriteWatch() const
{
	return d->current() && d->allowed && d->binding && d->binding->mutationsAllowed() && d->writer &&
	       !d->writer->retired && d->writer->action == DynamicViewState::Action::None;
}

bool DynamicConfiguratorProvider::watchWriting() const
{
	return d->writer && d->writer->action != DynamicViewState::Action::None;
}

QString DynamicConfiguratorProvider::watchWriteKind() const
{
	// Said only while its words are: an outcome of an earlier session is gone.
	return watchWriteOutcome().isEmpty() ? QString{} : d->watchWriteKind;
}

QString DynamicConfiguratorProvider::watchWriteOutcome() const
{
	auto text = d->history(d->watchWrite, d->watchWriteSession);
	// A refusal or a lost reply says what the device holds once it is read
	// (WL-9 C5), in the row's format; it follows each reading.
	if (d->watchWriteHolds && !text.isEmpty() && d->current() && d->writer &&
	    d->watchWriteSession == d->writer->view.session()) {
		const auto* model = d->watchModel();
		const int row = d->writeRow();
		if (model && row >= 0 &&
		    model->data(model->index(row, 0), WatchlistModel::StatusRole).toString() == QStringLiteral("Ok"))
			text += said(" · it holds %1").arg(model->shownText(row));
	}
	return text;
}

double DynamicConfiguratorProvider::watchWriteAt() const
{
	return watchWriteOutcome().isEmpty() ? 0.0 : d->watchWriteAt;
}

qint64 DynamicConfiguratorProvider::watchWriteEndedNs() const noexcept
{
	return d->watchWriteEndedNs;
}

bool DynamicConfiguratorProvider::holdWatchText(int row, const QString& text, const QString& reason)
{
	auto* model = d->watchModel();
	if (!model || row < 0 || row >= model->rowCount() || text.isEmpty())
		return false;
	return model->setHeld(row, text, reason, QStringLiteral("invalid"), d->current() ? d->who : DeviceSaid{});
}

bool DynamicConfiguratorProvider::dropWatchHeld(int row)
{
	auto* model = d->watchModel();
	if (!model || row < 0 || row >= model->rowCount())
		return false;
	// Esc on the row lets go of a doubtful write's mark too.
	const auto state = OperationOutcome(model->data(model->index(row, 0), WatchlistModel::WriteOutcomeRole).toInt());
	const bool marked = state == OperationOutcome::Differs || state == OperationOutcome::Unknown;
	if (marked)
		model->setWriteOutcome(row, OperationOutcome::None);
	return model->dropHeld(row) || marked;
}

bool DynamicConfiguratorProvider::writeWatch(int row, const QString& text)
{
	auto p = d;
	auto* model = p->watch.model();
	if (!canWriteWatch() || !model || row < 0 || row >= model->rowCount())
		return false;
	const auto index = model->index(row, 0);
	if (!model->data(index, WatchlistModel::WritableRole).toBool())
		return false;
	// The value as last read, as it is typed: what writing it again takes back.
	const auto previous = model->data(index, WatchlistModel::EditorTextRole).toString();
	p->watchWriteSession = p->writer->view.session();
	// Hex is taken whatever the row shows: as the value's exact text.
	auto typed = text.trimmed();
	if (watch_format::isHex(typed)) {
		const auto* watched = qobject_cast<const WatchlistModel*>(model);
		const auto parsed = watch_format::fromHex(typed, watched ? watched->valueType(row) : WatchValueType{},
		                                          watched ? watched->rowFormat(row).value_or(watched->format())
		                                                  : WatchNumberFormat::Original);
		if (!parsed.error.isEmpty()) {
			p->watchWrite = model->data(index, WatchlistModel::NameRole).toString() + QStringLiteral(" not written: ") +
			                parsed.error;
			p->watchWriteKind = QStringLiteral("refused");
			p->notify();
			return false;
		}
		typed = parsed.canonical;
	}
	// The device's range, before anything is sent, whatever brought the
	// text - typed, a saved value, the default (VL-3b W1). No Log line: nothing
	// went to the device.
	if (const auto refusal = watchRangeRefusal(row, typed); !refusal.isEmpty()) {
		p->watchWrite = QStringLiteral("Not written: %1 = %2. %3")
		                    .arg(model->data(index, WatchlistModel::NameRole).toString(), typed, refusal);
		p->watchWriteKind = QStringLiteral("refused");
		p->notify();
		return false;
	}
	const auto key = WatchKey(model->data(index, WatchlistModel::WatchKeyRole).toULongLong());
	const auto id = watch_key::field(key);
	std::optional<WatchLeaves::Leaf> leaf;
	if (!watch_key::isWhole(key) && !(leaf = p->watch.leaf(key))) {
		p->watchWrite = QStringLiteral("Write refused: the Field is not available");
		p->watchWriteKind = QStringLiteral("refused");
		p->notify();
		return false;
	}
	auto& view = p->writer->view;
	if (view.editing())
		view.cancelEdit();
	const auto field = view.bindField(id);
	if (!field || view.selectField(field.endpoint) != cl::Status::Ok) {
		p->watchWrite = QStringLiteral("Write refused: the Field is not available");
		p->watchWriteKind = QStringLiteral("refused");
		p->notify();
		return false;
	}
	auto target = p->writer;
	const auto submitted = view.refresh([target](const ins::ReadResult& value) noexcept {
		target->read = value;
		target->dirty = true;
	});
	if (!submitted) {
		p->watchWrite =
		    QStringLiteral("Write refused: %1").arg(static_cast<unsigned>(submitted.status));
		p->watchWriteKind = QStringLiteral("refused");
		p->notify();
		return false;
	}
	p->writer->action = DynamicViewState::Action::Read;
	p->writer->staleData = false;
	p->writer->submittedSession = view.session();
	p->writer->sequence = submitted.handle.sequence;
	p->writer->eventReported = false;
	if (p->binding)
		p->binding->requestSubmitted();
	p->writeId = id;
	p->writeLeaf = std::move(leaf);
	p->writeIntended = typed;
	p->writeText = typed;
	p->writeName = model->data(index, WatchlistModel::NameRole).toString();
	auto* watchedRow = qobject_cast<WatchlistModel*>(model);
	p->writeType = watchedRow ? watchedRow->valueType(row) : WatchValueType{};
	p->writeForm = watchedRow ? watchedRow->rowFormat(row).value_or(watchedRow->format()) : WatchNumberFormat::Original;
	// The row shows what was typed while the write runs (WL-9 C5), and
	// holds it if the device refuses it (C4).
	p->writeKey = key;
	p->writeTyped = text.trimmed();
	p->watchWriteAt = 0;
	p->watchWriteHolds = false;
	if (watchedRow)
		watchedRow->setWriteOutcome(row, OperationOutcome::None, true, watchedRow->shownFor(row, typed));
	p->watchWrite = p->writingText();
	p->watchWriteKind = QStringLiteral("writing");
	// The Log's line (LG-1): the row's path and the value as typed, in the
	// row's format.
	p->watchAction = p->startLogged(1, QStringLiteral("value"), p->writeName,
	                                QStringLiteral("= ") + (watchedRow ? watchedRow->shownFor(row, typed) : typed));
	// Never a step: the first Ctrl+Z says so instead (UR-1).
	if (p->undoHistory)
		p->undoHistory->noteIrreversible(
		    previous.isEmpty() ? tr("The write to %1 is not undone.").arg(p->writeName)
		                       : tr("The write to %1 is not undone; write %2 to go back.").arg(p->writeName, previous));
	const QPointer<DynamicConfiguratorProvider> alive(this);
	p->notify();
	if (alive && p->watchAction.active())
		Q_EMIT operationOutcome(Impl::outcomeOf(p->watchAction, OperationOutcome::None, said("writing…")));
	return true;
}

void DynamicConfiguratorProvider::stopWatch()
{
	auto p = d;
	p->watch.stop();
	p->plotWatch.stop();
	// The Plot's lines end here; the time not read is not drawn.
	p->traces.breakAll();
}

QString DynamicConfiguratorProvider::selection() const
{
	return d->selection;
}

void DynamicConfiguratorProvider::revealGroup(const QString& path)
{
	if (!path.isEmpty())
		Q_EMIT revealGroupRequested(path);
}

QModelIndex DynamicConfiguratorProvider::selectedEndpointIndex() const
{
	const QModelIndex index = d->selectedIndex;
	return d->current() && d->category != 0 &&
	               d->endpoints.matchesEndpoint(index, d->category, d->state->endpointId)
	           ? index : QModelIndex{};
}

QString DynamicConfiguratorProvider::serviceResponseEndpoint() const
{
	return d->shows() && d->responses.rowCount() ? d->responseEndpoint : QString{};
}

bool DynamicConfiguratorProvider::connected() const
{
	return d->current();
}

bool DynamicConfiguratorProvider::busy() const
{
	// The Watchlist's own reads are not this view's work: Cancel, Batch editing
	// and the busy indicator stay as they are while it polls.
	return d->busy() || d->batch.pending();
}

bool DynamicConfiguratorProvider::rereads() const
{
	return d->busy() && d->typing.reads;
}

bool DynamicConfiguratorProvider::reading() const
{
	return d->state && d->state->action == DynamicViewState::Action::Read;
}

bool DynamicConfiguratorProvider::editing() const
{
	// A draft, or what was typed and still waits for a read to go back over:
	// with no device under it, it can still be cancelled (DE-5).
	return (d->current() && d->state->view.editing()) ||
	       (d->shows() && !d->busy() && d->category == 1 && !d->waiting.isEmpty()) ||
	       (d->typing.reads && d->values.unsentCount() > 0);
}

bool DynamicConfiguratorProvider::detailsRetained() const
{
	return !d->current() && d->kept.has_value() && d->category != 0;
}

bool DynamicConfiguratorProvider::selectionRequiresDiscard() const
{
	if (!d->current())
		return false;
	if (!d->invalid.isEmpty() || d->typedBefore)
		return true;
	return d->category == 2 || d->category == 3 ? d->requestChanged()
	                                            : d->state->view.dirty() || (editing() && !d->state->view.editing());
}

bool DynamicConfiguratorProvider::allowMutations() const
{
	return d->allowed && d->binding && d->binding->mutationsAllowed();
}

void DynamicConfiguratorProvider::setAllowMutations(bool allowed)
{
	auto p = d;
	if (p->updating)
		return;
	p->allowed = allowed && p->current() && p->binding->mutationsAllowed();
	p->notify();
}

bool DynamicConfiguratorProvider::canEdit() const
{
	return d->mutate() && d->state->view.canEdit();
}

bool DynamicConfiguratorProvider::canApply() const
{
	return d->mutate() && d->state->view.canApply() && d->invalid.isEmpty();
}

bool DynamicConfiguratorProvider::canRefresh() const
{
	return d->selectable() && d->category == 1;
}

bool DynamicConfiguratorProvider::commandSelected() const
{
	return d->shows() && d->category == 2;
}

bool DynamicConfiguratorProvider::canExecute() const
{
	return d->mutate() && d->state->view.canExecute() && d->invalid.isEmpty() && !d->startsAnew();
}

bool DynamicConfiguratorProvider::serviceSelected() const
{
	return d->shows() && d->category == 3;
}

bool DynamicConfiguratorProvider::canCallService() const
{
	return d->mutate() && d->state->view.canCallService() && d->invalid.isEmpty() && !d->startsAnew();
}

QString DynamicConfiguratorProvider::writeOutcome() const
{
	return d->earlier(d->write, d->writeSession);
}

QString DynamicConfiguratorProvider::commandOutcome() const
{
	return d->earlier(d->command, d->commandSession);
}

QString DynamicConfiguratorProvider::serviceOutcome() const
{
	return d->earlier(d->service, d->serviceSession);
}

bool DynamicConfiguratorProvider::writeOutcomeNeedsAttention() const
{
	return d->writeAttention;
}

bool DynamicConfiguratorProvider::commandOutcomeNeedsAttention() const
{
	return d->commandAttention;
}

bool DynamicConfiguratorProvider::serviceOutcomeNeedsAttention() const
{
	return d->serviceAttention;
}

QString DynamicConfiguratorProvider::statusText() const
{
	return d->status;
}

QVariantMap DynamicConfiguratorProvider::detailsStatus() const
{
	const auto& p = *d;
	// What was typed was sent and not answered: Cancel clears it here only.
	const bool unanswered = p.category == 1 && !p.waiting.sentAt.isEmpty();
	// busy() is true of a Batch too: the buttons' words are of this alone.
	const bool working = p.busy() && !rereads();
	const auto line = [unanswered, working](const QString& text, bool failed = false, const QString& tip = {}, bool warning = false) {
		return QVariantMap{{QStringLiteral("text"), text}, {QStringLiteral("failed"), failed},
		                   {QStringLiteral("tip"), tip}, {QStringLiteral("warning"), warning},
		                   {QStringLiteral("unanswered"), unanswered},
		                   {QStringLiteral("working"), working}};
	};
	if (detailsRetained()) {
		const auto& said = p.kept->said;
		return said.text.isEmpty() ? line(telemetry::ux::said("Connection dropped %1").arg(p.kept->at), false, {}, true)
		                           : line(said.away.isEmpty() ? said.text : said.away, said.failed, said.tip, said.warning);
	}
	if (!p.current() || p.category == 0)
		return {};
	switch (p.state->action) {
		case DynamicViewState::Action::Read:
			// Under an open cell nobody is told.
			if (p.typing.reads)
				break;
			return line(said("Reading…"));
		case DynamicViewState::Action::Apply:
			return line(said("Writing…"));
		case DynamicViewState::Action::Command:
			return line(said("Executing…"));
		case DynamicViewState::Action::Service:
			return line(said("Calling…"));
		default:
			break;
	}
	if (p.typedBefore) {
		const auto& typed = *p.typedBefore;
		const auto what = p.category != 1 && !Impl::nested(typed.line) ? typed.line
		                  : typed.texts.size() == 1 ? typed.texts.cbegin().value()
		                                            : said("%L1 values").arg(typed.texts.size());
		const auto which = typed.held ? said("%1 · this device holds it, and does not say which one it is")
		                              : said("%1 · this device does not say which one it is");
		auto out = line(typed.outdated           ? said("Typed and not sent: %1 · something else has changed the device since").arg(what)
		                : typed.sentAt.isEmpty() ? which.arg(said("Typed before the break: %1").arg(what))
		                                         : which.arg(said("Sent %1 before the break, no answer: %2").arg(typed.sentAt, what)),
		                false, {}, true);
		// Where a value takes it: a Field that was read and has another one, a request, prepared anew if need be.
		out.insert(QStringLiteral("typedBefore"), p.selectable() && (p.category != 1 || (p.state->view.snapshotInfo().ready && !typed.held)));
		out.insert(QStringLiteral("typedWaits"), p.selectable());
		return out;
	}
	if (p.category == 1 && p.waiting.outdated)
		return line(p.waiting.typed.size() == 1 ? said("Edited, not applied · 1 change · something else has changed the device since: Read, then Apply")
		                                        : said("Edited, not applied · %L1 changes · something else has changed the device since: Read, then Apply").arg(p.waiting.typed.size()),
		            false, {}, true);
	// A refused Apply's draft, kept as it was: the refusal, said once (WL-9
	// C4); and what was typed, until a read says what the device holds.
	if (p.category == 1 && editing() && !p.typing.reads && (p.applyRefused || !p.waiting.isEmpty())) {
		if (const auto& last = p.outcomes[0]; !last.text.isEmpty() && last.id == p.state->endpointId)
			return line(last.text, last.failed, last.tip, last.warning);
	}
	if (p.category == 1 && editing()) {
		const auto changes = p.values.unsentCount();
		if (!allowMutations())
			return line(changes == 0   ? said("Edited, not applied · changes are off")
			            : changes == 1 ? said("Edited, not applied · 1 change · changes are off")
			                           : said("Edited, not applied · %L1 changes · changes are off").arg(changes));
		return line(changes == 0   ? said("Edited, not applied")
		            : changes == 1 ? said("Edited, not applied · 1 change")
		                           : said("Edited, not applied · %L1 changes").arg(changes));
	}
	if (p.typing.since && p.category != 1)
		return line(p.category == 2 ? said("Not executed yet · something else has changed the device since")
		                            : said("Not called yet · something else has changed the device since"), false, {}, true);
	if (const auto& last = p.outcomes[std::size_t(p.category - 1)];
	    !last.text.isEmpty() && last.id == p.state->endpointId && last.session == p.state->view.session()) {
		// A read's line stands only over the values it speaks of.
		if (!last.readAt.isEmpty() && !p.valuesKept)
			return line(said("No values held · last read %1").arg(last.readAt));
		if (!last.readAt.isEmpty() && p.changedSince)
			return line(said("Read %1 · the device may have changed since").arg(last.readAt), false,
			            said("A write, a Command or a Service was accepted after this read. Read shows the present values."));
		return line(last.text, last.failed, last.tip, last.warning);
	}
	if (p.category == 2)
		return line(said("Not executed yet"));
	if (p.category == 3)
		return line(said("Not called yet"));
	return line(!p.valuesKept ? said("Not read yet") : said("Read"));
}

bool DynamicConfiguratorProvider::selectEndpoint(const QModelIndex& index)
{
	auto p = d;
	if (!p->selectable())
		return false;
	// Keep a fresh Field, one that shows what was read, or a prepared request
	// draft. An invalidated or cancelled request still needs explicit
	// preparation on selection.
	if (index.isValid() && index == p->selectedIndex && (!p->state->staleData || (p->category == 1 && p->valuesKept)) &&
	    (p->category == 1 || p->state->view.editing()))
		return true;
	const auto endpoint = p->endpoints.endpoint(index);
	if (endpoint.isEmpty())
		return false;
	const auto id = endpoint.value(QStringLiteral("id")).toUInt();
	const auto category = endpoint.value(QStringLiteral("category")).toInt();
	cl::Status status = cl::Status::InvalidArgument;
	if (category == 1) {
		const auto field = p->state->view.bindField(id);
		if (field)
			status = p->state->view.selectField(field.endpoint);
	} else if (category == 2) {
		const auto endpoint = p->state->view.bindCommand(id);
		if (endpoint)
			status = p->state->view.selectCommand(endpoint.endpoint);
	} else if (category == 3) {
		const auto endpoint = p->state->view.bindService(id);
		if (endpoint)
			status = p->state->view.selectService(endpoint.endpoint);
	}
	if (status != cl::Status::Ok) {
		p->status = QStringLiteral("Selection refused: %1").arg(static_cast<unsigned>(status));
		p->notify();
		return false;
	}
	p->updating = true;
	// An edit that something else has outdated is in the Log, as a call's arguments are.
	if (const auto left = std::exchange(p->waiting, {}); left.outdated)
		p->tellTyped({left.typed, {}, {}, p->who, true}, 1, p->selection, left.typed);
	// The same one again keeps what waits beside it; with another it is in the Log.
	if (p->category != category || p->selection != endpoint.value(QStringLiteral("path")).toString())
		p->leaveTyped();
	p->rereadRefused = p->applyRefused = false;
	p->typing = {};
	// What outlives the link is read from this program's own descriptor.
	if (const auto live = p->schema();
	    live.valid() && (!p->ownSchema || p->ownSchema->schema.fingerprint() != live.fingerprint()))
		p->ownSchema = OwnSchema::of(live);
	p->selection = endpoint.value(QStringLiteral("path")).toString();
	p->category = category;
	p->state->endpointId = id;
	p->selectedIndex = index;
	p->present(false);
	p->invalid.clear();
	p->state->staleData = false;
	p->valueType = endpoint.value(QStringLiteral("typeId")).toUInt();
	p->responseType = endpoint.value(QStringLiteral("responseTypeId")).toUInt();
	p->valuesAt.clear();
	p->responseAt.clear();
	p->valuesFailed = p->responseFailed = p->responseOld = false;
	p->valuesKept = false;
	p->heldValues.clear();
	p->changedSince = false;
	p->values.resetSnapshot(p->state->view);
	// A Command's or Service's request starts at the device's defaults where
	// it declares them, zero elsewhere (VL-1, the owner's answer of 12
	// December 2026).
	if (category != 1)
		p->applyRequestDefaults();
	p->requestStart = category != 1 ? p->requestBytes() : QByteArray{};
	p->startTexts.clear();
	// A Field not read yet, and a Service's response before any call, show
	// their structure, "–" in every value.
	if (category == 1 && p->values.rowCount() == 0)
		p->shapeValues();
	p->responses.clear();
	p->shapeResponse();
	p->markSent();
	p->present();
	p->status = category == 1
	                ? QStringLiteral("Press Refresh to read")
	                : QStringLiteral("Arguments start at the device's defaults, else at zero; no request sent");
	p->updating = false;
	if (p->publishLogged())
		p->notify();
	return true;
}

bool DynamicConfiguratorProvider::refresh()
{
	auto p = d;
	if (!canRefresh())
		return false;
	auto state = p->state;
	// The view drops its snapshot as it takes the request: a read that does
	// not come leaves the values from before it, whole.
	p->holdTexts();
	const auto submitted = state->view.refresh([state](const ins::ReadResult& value) noexcept {
		state->read = value;
		state->dirty = true;
	});
	if (!submitted) {
		p->status = QStringLiteral("Read refused: %1").arg(static_cast<unsigned>(submitted.status));
		p->notify();
		return false;
	}
	state->action = DynamicViewState::Action::Read;
	state->staleData = false;
	p->waiting.outdated = false;
	state->submittedSession = state->view.session();
	state->sequence = submitted.handle.sequence;
	state->eventReported = false;
	p->actionTimer.start();
	p->sentAt = clockText();
	if (p->binding)
		p->binding->requestSubmitted();
	// The rows hold their texts: the values read before stay in sight while
	// the read runs.
	p->status = QStringLiteral("Read pending");
	p->notify();
	return true;
}

bool DynamicConfiguratorProvider::beginEdit()
{
	auto p = d;
	if (!canEdit())
		return false;
	if (p->beginDraft() != rt::Status::Ok)
		return false;
	p->updating = true;
	p->invalid.clear();
	p->values.resetSnapshot(p->state->view);
	p->updating = false;
	p->notify();
	return true;
}

void DynamicConfiguratorProvider::cancelEdit()
{
	auto p = d;
	// The link is gone and the edit waits: dropped from what is kept.
	if (detailsRetained() && !p->busy() && !p->waiting.isEmpty() && !p->updating && !p->values.changing()) {
		p->waiting = {};
		p->kept->waiting = {};
		p->updating = true;
		p->shapeValues();
		p->updating = false;
		p->notify();
		return;
	}
	if (!p->selectable())
		return;
	p->state->view.cancelEdit();
	p->state->staleData = false;
	p->invalid.clear();
	const bool waited = !std::exchange(p->waiting, {}).isEmpty();
	p->applyRefused = false;
	p->leaveTyped();
	p->updating = true;
	if (waited && p->values.shape())
		p->shapeValues();
	else
		p->showValues();
	p->updating = false;
	if (p->publishLogged())
		p->notify();
}

void DynamicConfiguratorProvider::stayOpen(const QString& row, const QString& text)
{
	d->typing.said = true;
	d->typing.row = row;
	d->typing.text = text;
}

bool DynamicConfiguratorProvider::useTyped()
{
	auto p = d;
	if (!detailsStatus().value(QStringLiteral("typedBefore")).toBool() || !p->prepared())
		return false;
	const auto typed = std::exchange(p->typedBefore, std::nullopt);
	auto left = typed->texts;
	bool changed = false;
	for (auto at = typed->texts.cbegin(); at != typed->texts.cend(); ++at) {
		const auto index = p->values.indexOfPath(at.key());
		const auto put = index.isValid() ? p->putText(index, at.value()) : Impl::Put::Refused;
		changed |= put == Impl::Put::Set;
		if (put == Impl::Put::Set || put == Impl::Put::Same)
			left.remove(at.key());
	}
	p->settleEdit(changed);
	// One that no value took is in the Log.
	p->tellTyped(*typed, p->category, p->selection, left);
	if (p->publishLogged())
		p->notify();
	return true;
}

bool DynamicConfiguratorProvider::dropTyped()
{
	auto p = d;
	if (!detailsStatus().value(QStringLiteral("typedWaits")).toBool())
		return false;
	p->leaveTyped();
	// A call is as it starts then, and can be sent.
	(void)p->prepared();
	if (p->publishLogged())
		p->notify();
	return true;
}

bool DynamicConfiguratorProvider::apply()
{
	auto p = d;
	if (!canApply())
		return false;
	auto state = p->state;
	// What the draft changed, kept should the device refuse it (WL-9 C4).
	Impl::Waiting draft{p->values.unsentTexts(), {}, {}};
	draft.shown = Impl::only(p->values.shownTexts(), draft.typed);
	// One write of the draft's Field: only what shows that Field goes stale.
	const DynamicConfiguratorBinding::WriteScope scope(p->binding, state->endpointId, state.get(), false);
	const auto submitted = state->view.apply([state](const wb::ApplyResult& value) noexcept {
		state->applied = value;
		state->dirty = true;
	});
	if (!submitted) {
		p->status =
		    QStringLiteral("Write refused: %1").arg(static_cast<unsigned>(submitted.status));
		p->notify();
		return false;
	}
	state->action = DynamicViewState::Action::Apply;
	p->leaveTyped(draft.typed);
	p->waiting = std::move(draft);
	p->sentAt = clockText();
	p->applyRefused = false;
	p->writeSession = state->view.session();
	state->submittedSession = state->view.session();
	state->sequence = submitted.handle.sequence;
	state->eventReported = false;
	if (p->binding)
		p->binding->requestSubmitted();
	p->write = p->status = QStringLiteral("Write pending");
	p->writeAttention = false;
	p->actionTimer.start();
	// The Log's line (LG-1): the one value changed names its place in the
	// Field ("device/Config.Gain = 2"); several are counted.
	p->refusedAction = {};
	if (p->waiting.typed.size() == 1) {
		const auto only = p->waiting.typed.cbegin();
		p->action = p->startLogged(1, QStringLiteral("value"), p->selection + memberSuffix(only.key()),
		                           QStringLiteral("= ") + only.value());
		p->action.member = only.key();
	} else {
		const auto root = p->values.index(0, 0);
		const auto kind = root.isValid() ? p->values.data(root, ValueModel::KindRole).toString() : QString{};
		p->action = p->startLogged(1, kind.isEmpty() ? QStringLiteral("struct") : kind, p->selection, {});
	}
	p->action.count = static_cast<int>(p->waiting.typed.size());
	// Never a step: the first Ctrl+Z says so instead (UR-1).
	if (p->undoHistory)
		p->undoHistory->noteIrreversible(
		    tr("The write to %1 is not undone; apply the old value to go back.").arg(p->selection));
	// The draft as it was sent stays in view, taking no text, until the
	// read-back replaces it.
	p->updating = true;
	p->freezeValues();
	p->responses.clear();
	p->updating = false;
	if (p->binding) {
		p->binding->mutationAccepted(state);
		// This panel's own change is elsewhere to the Batch's values.
		p->batch.invalidateValues();
	}
	const QPointer<DynamicConfiguratorProvider> alive(this);
	p->notify();
	if (alive && p->action.active())
		Q_EMIT operationOutcome(Impl::outcomeOf(p->action, OperationOutcome::None, said("writing…")));
	return true;
}

bool DynamicConfiguratorProvider::executeCommand()
{
	auto p = d;
	if (!canExecute())
		return false;
	auto state = p->state;
	auto texts = p->values.texts();
	const auto submitted = state->view.execute([state](const ins::OperationResult& value) noexcept {
		state->commanded = value;
		state->dirty = true;
	});
	if (!submitted) {
		p->status =
		    QStringLiteral("Command refused: %1").arg(static_cast<unsigned>(submitted.status));
		p->notify();
		return false;
	}
	state->action = DynamicViewState::Action::Command;
	p->typing = {};
	// The Log's line (LG-1): the Command and its arguments, "(true)".
	p->action = p->startLogged(2, QStringLiteral("command"), p->selection, p->values.callLine(texts));
	p->leaveTyped(texts);
	p->remember(std::move(texts));
	p->sentAt = p->sent.at;
	p->commandSession = state->view.session();
	state->submittedSession = state->view.session();
	state->sequence = submitted.handle.sequence;
	state->eventReported = false;
	if (p->binding)
		p->binding->requestSubmitted();
	p->command = p->status = QStringLiteral("Command pending");
	p->commandAttention = false;
	p->actionTimer.start();
	if (p->undoHistory)
		p->undoHistory->noteIrreversible(tr("The Command %1 was sent; Undo does not take it back.").arg(p->selection));
	// The arguments as they were sent stay in view while it runs.
	p->updating = true;
	p->freezeValues();
	p->responses.clear();
	p->updating = false;
	if (p->binding) {
		p->binding->mutationAccepted(state);
		// This panel's own change is elsewhere to the Batch's values.
		p->batch.invalidateValues();
	}
	const QPointer<DynamicConfiguratorProvider> alive(this);
	p->notify();
	if (alive && p->action.active())
		Q_EMIT operationOutcome(Impl::outcomeOf(p->action, OperationOutcome::None, said("executing…")));
	return true;
}

bool DynamicConfiguratorProvider::callService()
{
	auto p = d;
	if (!canCallService())
		return false;
	auto state = p->state;
	auto texts = p->values.texts();
	const auto submitted =
	    state->view.callService([state](const wb::ServiceResult& value) noexcept {
		    state->serviced = value;
		    state->dirty = true;
	    });
	if (!submitted) {
		p->status =
		    QStringLiteral("Service refused: %1").arg(static_cast<unsigned>(submitted.status));
		p->notify();
		return false;
	}
	state->action = DynamicViewState::Action::Service;
	p->typing = {};
	// The Log's line (LG-1): the request as sent, "(2, 3)"; the answer joins
	// it when it comes.
	p->action = p->startLogged(3, QStringLiteral("service"), p->selection, p->values.callLine(texts));
	p->leaveTyped(texts);
	p->remember(std::move(texts));
	p->sentAt = p->sent.at;
	p->serviceSession = state->view.session();
	p->responseEndpoint = p->selection;
	p->responseId = state->endpointId;
	state->submittedSession = state->view.session();
	state->sequence = submitted.handle.sequence;
	state->eventReported = false;
	if (p->binding)
		p->binding->requestSubmitted();
	p->service = p->status = QStringLiteral("Service pending");
	p->serviceAttention = false;
	p->actionTimer.start();
	if (p->undoHistory)
		p->undoHistory->noteIrreversible(tr("The request to %1 was sent; Undo does not take it back.").arg(p->selection));
	// The request as it was sent and the response from before stay in view
	// while the call runs.
	p->updating = true;
	p->present(false);
	p->freezeValues();
	p->shapeResponse(p->responses.shownTexts());
	p->present();
	p->updating = false;
	if (p->binding) {
		p->binding->mutationAccepted(state);
		// This panel's own change is elsewhere to the Batch's values.
		p->batch.invalidateValues();
	}
	const QPointer<DynamicConfiguratorProvider> alive(this);
	p->notify();
	if (alive && p->action.active())
		Q_EMIT operationOutcome(Impl::outcomeOf(p->action, OperationOutcome::None, said("calling…")));
	return true;
}

bool DynamicConfiguratorProvider::setScalarText(const QModelIndex& index, const QString& value)
{
	auto p = d;
	if (p->takesUnder()) {
		const bool taken = p->putUnder(index, value, false);
		p->notify();
		return taken;
	}
	if (!p->mutate())
		return false;
	const auto put = p->putText(index, value);
	if (put == Impl::Put::Refused)
		return false;
	if (put == Impl::Put::Set)
		p->replaced.clear();
	p->settleEdit(put == Impl::Put::Set);
	if (put == Impl::Put::Invalid)
		p->status = QStringLiteral("Invalid exact scalar value - draft unchanged");
	p->notify();
	return put != Impl::Put::Invalid;
}

bool DynamicConfiguratorProvider::takeBackText(const QModelIndex& index, const QString& value)
{
	auto p = d;
	if (!p->takesUnder())
		return setScalarText(index, value);
	const bool taken = p->putUnder(index, value, true);
	p->notify();
	return taken;
}

// The Plot's "+ Value" (WL-10b): a typed path as the rows a drop of it
// would carry - a group, an endpoint, a value inside one.
namespace {
template<class P>
QVariantList plotItems(const P& p, const QString& typed, QString& refusal)
{
	const auto list = p.endpoints.endpointList();
	if (const auto group = groupNamed(typed, list); !group.isEmpty())
		return {QVariantMap{{QStringLiteral("kind"), QStringLiteral("group")}, {QStringLiteral("path"), group}}};
	for (const auto& entry : list) {
		if (entry.path.compare(typed, Qt::CaseInsensitive) != 0)
			continue;
		if (entry.category == 2) {
			refusal = words("%1 is a Command: the Plot draws values.").arg(entry.path);
			return {};
		}
		if (entry.category == 3) {
			refusal = words("%1 is a Service: the Plot draws values.").arg(entry.path);
			return {};
		}
		if (!entry.readable) {
			refusal = words("%1 is write-only: the Plot can't read it.").arg(entry.path);
			return {};
		}
		return {QVariantMap{{QStringLiteral("kind"), QStringLiteral("field")}, {QStringLiteral("path"), entry.path}}};
	}
	const auto resolved = p.watch.resolvePath(typed, false);
	if (resolved.missing) {
		refusal = words("Nothing on %1 matches \"%2\".").arg(p.deviceName.isEmpty() ? words("this device") : p.deviceName, typed);
		return {};
	}
	if (!resolved.error.isEmpty()) {
		refusal = resolved.error;
		return {};
	}
	return {QVariantMap{{QStringLiteral("kind"), QStringLiteral("member")}, {QStringLiteral("path"), typed}}};
}
} // namespace

QVariantMap DynamicConfiguratorProvider::checkPlotPath(const QString& text, const WatchTraces* on) const
{
	auto p = d;
	const auto& traces = on ? *on : p->traces;
	QVariantMap out{{QStringLiteral("status"), QStringLiteral("empty")}, {QStringLiteral("message"), QString{}},
	                {QStringLiteral("words"), QString{}}, {QStringLiteral("count"), 0}, {QStringLiteral("colorIndex"), -1}};
	const auto typed = path_grammar::pathOfLine(text);
	if (typed.isEmpty())
		return out;
	const auto say = [&](const QString& status, const QString& message) {
		out[QStringLiteral("status")] = status;
		out[QStringLiteral("message")] = message;
		out[QStringLiteral("words")] = message;
		return out;
	};
	if (!p->current() || p->updating || p->endpoints.changing())
		return say(QStringLiteral("refused"), words("Connect to a device to plot its values."));
	const int plotted = int(traces.plotted().size());
	const int free = WatchTraces::limit - plotted;
	QString refusal;
	const auto items = plotItems(*p, typed, refusal);
	const auto plan = items.isEmpty() ? QVariantMap{} : dropPlan(items, QStringLiteral("plot"), &traces);
	const auto values = plan.value(QStringLiteral("values")).toStringList();
	const int count = int(values.size());
	// It names values of this device, whatever becomes of them.
	out[QStringLiteral("known")] = !items.isEmpty();
	// Past 8 curves a ninth hue is no longer told apart (dataviz), and past 16 there is no place: a new Plot
	// takes them (Ctrl+Enter, with several Plots), where one holds all that is named.
	const int all = plan.value(QStringLiteral("joins")).toInt() + plan.value(QStringLiteral("already")).toInt();
	out[QStringLiteral("newPlot")] = count > 0 && all <= WatchTraces::limit && plotted + count > 8;
	if (free <= 0)
		return say(QStringLiteral("refused"), words("This Plot is full: take a curve off with ×."));
	if (items.isEmpty())
		return say(QStringLiteral("refused"), refusal);
	if (plan.value(QStringLiteral("status")).toString() != QLatin1String("ok"))
		return say(QStringLiteral("refused"), plan.value(QStringLiteral("refusal")).toString());
	const auto from = plan.value(QStringLiteral("from")).toString();
	const bool group = items.first().toMap().value(QStringLiteral("kind")).toString() == QLatin1String("group");
	out[QStringLiteral("count")] = count;
	out[QStringLiteral("values")] = values;
	out[QStringLiteral("colorIndex")] = traces.nextColorIndex();
	auto message = count == 1 ? words("Enter plots %1").arg(values.first())
	               : group ? words("Enter plots %L1 values from %2").arg(count).arg(from)
	                       : words("Enter plots %L1 values of %2").arg(count).arg(typed);
	message += words(" · %L1 free curves of %L2").arg(free).arg(WatchTraces::limit);
	if (plotted + count > 8)
		message += words(" · past 8 curves colours are hard to tell apart");
	return say(QStringLiteral("adds"), message);
}

QVariantMap DynamicConfiguratorProvider::plotPaths(const QStringList& lines, WatchTraces* on)
{
	auto p = d;
	QVariantList items;
	for (const auto& line : lines) {
		const auto typed = path_grammar::pathOfLine(line);
		if (typed.isEmpty())
			continue;
		QString refusal;
		const auto found = plotItems(*p, typed, refusal);
		if (found.isEmpty())
			return {{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("added"), 0},
			        {QStringLiteral("serial"), 0},
			        {QStringLiteral("message"), lines.size() == 1 ? refusal
			                                                      : words("Not plotted: %1 - %2").arg(typed, refusal)}};
		items << found;
	}
	return dropOn(items, QStringLiteral("plot"), on);
}

QVector<PathCompletionSource::Endpoint> DynamicConfiguratorProvider::completionEndpoints() const
{
	QVector<Endpoint> out;
	if (!d->current() || d->updating)
		return out;
	const auto endpoints = d->endpoints.endpointList();
	for (const auto& entry : endpoints)
		out.push_back({entry.category, entry.path, entry.typeText, entry.readable, entry.writable, entry.aggregate});
	return out;
}

QVector<PathCompletionSource::Member> DynamicConfiguratorProvider::completionMembers(const QString& typed, int limit) const
{
	QVector<Member> out;
	const auto candidates = d->watch.pathCandidates(typed, limit);
	for (const auto& c : candidates)
		out.push_back({c.path, c.typeText, c.next, c.container});
	return out;
}

PathCompletionSource::Note DynamicConfiguratorProvider::completionNote(int target, const QString& path, int category) const
{
	return completionNote(target, path, category, nullptr);
}

PathCompletionSource::Note DynamicConfiguratorProvider::completionNote(int target, const QString& path, int category,
                                                                      const WatchTraces* on) const
{
	auto p = d;
	const auto& traces = on ? *on : p->traces;
	Note note;
	if (target == Watchlist) {
		if (category != 1)
			return note;
		const auto resolved = p->watch.resolvePath(path, false);
		if (resolved.missing || !resolved.error.isEmpty() || resolved.already == 0)
			return note;
		note.words = resolved.adds == 0 ? words("watched")
		                                : words("%L1 of %L2 watched").arg(resolved.already).arg(resolved.already + resolved.adds);
	} else if (target == Batch) {
		int held = 0;
		if (const auto* model = p->batch.model())
			for (const auto& row : model->rows())
				held += row.name == path && !row.historical;
		note.words = held == 1 ? words("in Batch") : held > 1 ? words("%L1 in Batch").arg(held) : QString{};
	} else if (traces.isPlotted(path)) {
		note.words = words("on Plot");
		note.colorIndex = traces.colorIndex(path);
	}
	return note;
}

QVariantMap DynamicConfiguratorProvider::completionCheck(int target, const QString& text) const
{
	return completionCheck(target, text, nullptr);
}

QVariantMap DynamicConfiguratorProvider::completionCheck(int target, const QString& text, const WatchTraces* on) const
{
	auto out = target == Watchlist ? checkWatchPath(text)
	           : target == Batch   ? checkBatchPath(text)
	                               : checkPlotPath(text, on);
	const auto status = out.value(QStringLiteral("status")).toString();
	// How the row says it, and what Enter does: adds, keeps a row for a path
	// this device lacks (the Watchlist), shows the row already watched, or
	// nothing - the line says why.
	const bool adds = status == QLatin1String("adds");
	const bool kept = target == Watchlist && status == QLatin1String("missing");
	const bool watched = target == Watchlist && status == QLatin1String("watched");
	out[QStringLiteral("quiet")] = adds || kept || watched;
	out[QStringLiteral("enter")] = adds || kept ? QStringLiteral("add") : watched ? QStringLiteral("reveal") : QStringLiteral("none");
	if (!out.contains(QStringLiteral("words")))
		out[QStringLiteral("words")] = out.value(QStringLiteral("message"));
	return out;
}

BatchItemDetails::BatchItemDetails(DynamicConfiguratorProvider* provider)
    : EndpointDetails(provider), provider_(provider)
{
	connect(provider, &DynamicConfiguratorProvider::stateChanged, this, &EndpointDetails::changed);
	connect(provider, &DynamicConfiguratorProvider::batchFinished, this, [this] { Q_EMIT readFinished(true); });
}

QString BatchItemDetails::selection() const
{
	const auto* row = provider_->d->batch.selectedRow();
	return row ? row->name : QString{};
}

int BatchItemDetails::item() const
{
	return provider_->d->batch.selectedRow() ? provider_->d->batch.selection() + 1 : 0;
}

QString BatchItemDetails::operation() const
{
	const auto* row = provider_->d->batch.selectedRow();
	if (!row)
		return {};
	switch (row->operation) {
		case cl::Operation::FieldRead:
			return QStringLiteral("read");
		case cl::Operation::FieldWrite:
			return QStringLiteral("write");
		case cl::Operation::Command:
			return QStringLiteral("command");
		case cl::Operation::Service:
			return QStringLiteral("service");
		default:
			return {};
	}
}

QString BatchItemDetails::line() const
{
	// Bare, as it is typed into the "+" row; the list's own line has units.
	const auto* row = provider_->d->batch.selectedRow();
	if (!row)
		return {};
	return DynamicBatch::lineOf(row->historical && row->schema ? row->schema->schema : provider_->d->batch.schema(),
	                            row->requestType, row->request);
}

QVariantMap BatchItemDetails::selectionInfo() const
{
	const auto& p = *provider_->d;
	const auto* row = p.batch.selectedRow();
	if (!row)
		return {};
	const bool live = p.current() && !row->historical;
	auto info = live ? p.itemInfo(*row) : row->info;
	const auto schema = live ? p.schema() : row->schema ? row->schema->schema : rt::RuntimeSchema{};
	p.declareForm(info, row->name, schema);
	info.insert(QStringLiteral("switchable"),
	            row->operation != cl::Operation::Command && row->operation != cl::Operation::Service &&
	                info.value(QStringLiteral("readable")).toBool() && info.value(QStringLiteral("writable")).toBool());
	// A read is not a change: its pane offers no edit, and changes off do not refuse it.
	info.insert(QStringLiteral("writable"), row->operation == cl::Operation::FieldWrite);
	if (!info.contains(QStringLiteral("detail")))
		info.insert(QStringLiteral("detail"), operation());
	return info;
}

QAbstractItemModel* BatchItemDetails::values() const
{
	return provider_->d->batch.values();
}

QAbstractItemModel* BatchItemDetails::responses() const
{
	return provider_->d->batch.responses();
}

QString BatchItemDetails::serviceResponseEndpoint() const
{
	const auto* row = provider_->d->batch.selectedRow();
	return row && row->operation == cl::Operation::Service && (row->hasValue || !row->answer.isEmpty()) ? row->name
	                                                                                                 : QString{};
}

bool BatchItemDetails::connected() const
{
	const auto* row = provider_->d->batch.selectedRow();
	return provider_->d->current() && (!row || !row->historical);
}

bool BatchItemDetails::historical() const
{
	const auto* row = provider_->d->batch.selectedRow();
	return row && row->historical;
}

bool BatchItemDetails::retained() const
{
	return historical();
}

bool BatchItemDetails::busy() const
{
	return provider_->d->batch.pending();
}

bool BatchItemDetails::commandSelected() const
{
	const auto* row = provider_->d->batch.selectedRow();
	return row && row->operation == cl::Operation::Command;
}

bool BatchItemDetails::serviceSelected() const
{
	const auto* row = provider_->d->batch.selectedRow();
	return row && row->operation == cl::Operation::Service;
}

bool BatchItemDetails::allowMutations() const
{
	return provider_->allowMutations();
}

void BatchItemDetails::setAllowMutations(bool allowed)
{
	provider_->setAllowMutations(allowed);
}

bool BatchItemDetails::switchable() const
{
	const auto& p = *provider_->d;
	const auto* row = p.batch.selectedRow();
	if (!row || row->historical || !p.current() ||
	    (row->operation != cl::Operation::FieldRead && row->operation != cl::Operation::FieldWrite))
		return false;
	const auto info = p.endpoints.endpoint(p.endpoints.endpointIndex(1, row->id));
	return info.value(QStringLiteral("readable")).toBool() && info.value(QStringLiteral("writable")).toBool();
}

bool BatchItemDetails::canEdit() const
{
	return provider_->d->batch.canEdit() && provider_->allowMutations();
}

// An item of an earlier connection (DE-5): whether it was sent, not sent, or
// sent and not answered, for it is never sent again.
template <typename Line>
static QVariantMap earlierStatus(const BatchRow& row, const Line& line)
{
	const auto why = DynamicBatch::why(row);
	if (row.status == QStringLiteral("NotSent") || row.sent.isNull())
		return line(said("Not sent before the connection dropped"), false,
		            row.status == QStringLiteral("NotSent") && row.lost != cl::Status::Ok
		                ? said("Not sent: %1.").arg(why.words)
		                : QString{});
	if (row.sent != row.request)
		return line(said("Changed since the run %1, not sent since").arg(row.at));
	const bool read = row.operation == cl::Operation::FieldRead;
	if (DynamicBatch::itemUnknown(row))
		return line((read ? said("Sent %1, no answer") : said("Unknown: sent %1, no answer. The device may have done it")).arg(row.at),
		            false, said("No answer: %1.").arg(why.words), true);
	if (DynamicBatch::itemFailed(row))
		return line((why.refused ? said("Refused %1, before the connection dropped \u00b7 %2")
		                         : said("Failed %1, before the connection dropped \u00b7 %2")).arg(row.at, why.words), true);
	const bool accepted = row.result.value(QStringLiteral("accepted")).toBool();
	return line((read                                           ? said("Read %1, before the connection dropped")
	             : row.operation == cl::Operation::FieldWrite ? said("Written %1, before the connection dropped")
	             : row.operation == cl::Operation::Service    ? said("Called %1, before the connection dropped")
	             : accepted ? said("Accepted %1, before the connection dropped")
	                        : said("Executed %1, before the connection dropped")).arg(row.at),
	            false, accepted ? said("Accepted means the device took the Command, not that it finished.") : QString{});
}

QVariantMap BatchItemDetails::status() const
{
	const auto& p = *provider_->d;
	const auto* row = p.batch.selectedRow();
	if (!row)
		return {};
	const auto line = [](const QString& text, bool failed = false, const QString& tip = {}, bool warning = false) {
		return QVariantMap{{QStringLiteral("text"), text}, {QStringLiteral("failed"), failed},
		                   {QStringLiteral("tip"), tip}, {QStringLiteral("warning"), warning}};
	};
	if (p.batch.pending())
		return line(said("Sending\u2026"));
	if (row->historical)
		return earlierStatus(*row, line);
	// A run that never left this computer.
	if (row->status == QStringLiteral("NotSent") && row->lost != cl::Status::Ok)
		return line(said("Not sent \u00b7 %1").arg(DynamicBatch::why(*row).words));
	// Left unsent by a stop: where the run stopped, while the list is as it ran.
	if (row->status == QStringLiteral("NotSent")) {
		const int resume = p.batch.resumeFrom();
		const bool stoppedThere = resume >= 0 && p.batch.model()->rows()[std::size_t(resume)].status != QStringLiteral("NotSent");
		return line(stoppedThere ? said("Not sent \u00b7 the run stopped at item %L1").arg(resume + 1)
		                         : said("Not sent \u00b7 the run stopped before it"));
	}
	// Before the first run: what Execute Batch will do with it.
	if (row->sent.isNull()) {
		switch (row->operation) {
			case cl::Operation::FieldRead:
				return line(said("Not read yet \u00b7 Execute Batch reads it"));
			case cl::Operation::FieldWrite:
				return line(said("Not written yet \u00b7 Execute Batch writes it"));
			case cl::Operation::Command:
				return line(said("Not executed yet \u00b7 Execute Batch runs it"));
			default:
				return line(said("Not called yet \u00b7 Execute Batch calls it"));
		}
	}
	if (row->sent != row->request)
		return line(said("Changed since the run %1").arg(row->at));
	if (DynamicBatch::itemUnknown(*row)) {
		const auto why = DynamicBatch::why(*row);
		return line(said("Unknown %1 \u00b7 %2").arg(row->at, why.words), false, {}, true);
	}
	if (DynamicBatch::itemFailed(*row)) {
		const auto why = DynamicBatch::why(*row);
		QString words;
		switch (row->operation) {
			case cl::Operation::FieldRead:
				words = why.refused ? said("Read refused %1 \u00b7 %2") : said("Read failed %1 \u00b7 %2");
				break;
			case cl::Operation::FieldWrite:
				words = why.refused ? said("Write refused %1 \u00b7 %2") : said("Write failed %1 \u00b7 %2");
				break;
			case cl::Operation::Command:
				words = why.refused ? said("Execute refused %1 \u00b7 %2") : said("Execute failed %1 \u00b7 %2");
				break;
			default:
				words = why.refused ? said("Call refused %1 \u00b7 %2") : said("Call failed %1 \u00b7 %2");
				break;
		}
		return line(words.arg(row->at, why.words), true);
	}
	switch (row->operation) {
		case cl::Operation::FieldRead:
			if (row->old)
				return line(said("Read %1 \u00b7 the device may have changed since").arg(row->at), false,
				            said("A write, a Command or a Service was accepted after this read."));
			return line(said("Read %1 \u00b7 in the Batch").arg(row->at));
		case cl::Operation::FieldWrite:
			return line(said("Written %1 \u00b7 in the Batch").arg(row->at));
		case cl::Operation::Command:
			if (row->result.value(QStringLiteral("accepted")).toBool())
				return line(said("Executed %1 \u00b7 in the Batch \u00b7 accepted").arg(row->at), false,
				            said("Accepted means the device took the Command, not that it finished."));
			return line(said("Executed %1 \u00b7 in the Batch").arg(row->at));
		default:
			return line(said("Called %1 \u00b7 in the Batch").arg(row->at));
	}
}

QAbstractItemModel* BatchItemDetails::definitions() const
{
	return &provider_->d->itemDefinitions;
}

QModelIndex BatchItemDetails::definitionRootIndex() const
{
	return provider_->d->itemDefinitions.rootIndex();
}

QString BatchItemDetails::valueNote() const
{
	const auto& p = *provider_->d;
	const auto* row = p.batch.selectedRow();
	if (!row || row->historical || row->operation != cl::Operation::FieldWrite)
		return {};
	if (row->startsFrom == QStringLiteral("read"))
		return said("Starts from the last value read.");
	if (row->startsFrom != QStringLiteral("zero"))
		return {};
	// A Field that can be read can start from the device's value instead.
	const auto info = p.current() ? p.endpoints.endpoint(p.endpoints.endpointIndex(1, row->id)) : QVariantMap{};
	return info.value(QStringLiteral("readable")).toBool()
	           ? said("Starts at zero; read it first to start from the device's value.")
	           : said("Starts at zero.");
}

bool BatchItemDetails::setScalarText(const QModelIndex& index, const QString& text)
{
	auto p = provider_->d;
	if (!canEdit())
		return false;
	const bool done = p->batch.setScalarText(index, text);
	p->notify();
	return done;
}

void BatchItemDetails::closeValue()
{
	provider_->d->batch.closeValue();
}

QVariantMap BatchItemDetails::defaultsUnder(const QString& row) const
{
	return provider_->d->batch.defaultsUnder(row);
}

int BatchItemDetails::resetDefaultsUnder(const QString& row)
{
	auto p = provider_->d;
	if (!canEdit())
		return 0;
	const int set = p->batch.resetDefaultsUnder(row);
	p->notify();
	return set;
}

int BatchItemDetails::takeBackDefaults()
{
	auto p = provider_->d;
	if (!canEdit())
		return 0;
	const int put = p->batch.takeBackDefaults();
	p->notify();
	return put;
}

UndoHistory* BatchItemDetails::history() const
{
	return provider_->history();
}

bool BatchItemDetails::setOperation(const QString& operation)
{
	auto p = provider_->d;
	const auto* row = p->batch.selectedRow();
	if (!row || !p->current() || !p->state || !switchable())
		return false;
	const bool write = operation == QStringLiteral("write");
	if (!write && operation != QStringLiteral("read"))
		return false;
	if (write == (row->operation == cl::Operation::FieldWrite))
		return true;
	// A write is a change: only while changes are allowed.
	if (write && !provider_->allowMutations())
		return false;
	const auto bound = p->state->view.bindField(row->id);
	if (!bound)
		return false;
	BatchRow next;
	next.id = row->id;
	next.session = row->session;
	next.name = row->name;
	next.info = row->info;
	const auto type = bound.endpoint.responseType();
	const auto bytes = bound.endpoint.responseBytes();
	if (write) {
		next.operation = cl::Operation::FieldWrite;
		next.requestType = type;
		// From the value last read, else from the type's initial value.
		if (row->hasValue && std::size_t(row->response.size()) == bytes) {
			next.request = row->response;
			next.startsFrom = QStringLiteral("read");
		} else {
			next.startsFrom = QStringLiteral("zero");
			next.request = QByteArray(qsizetype(bytes), '\0');
			const auto schema = p->batch.schema();
			if (wb::RequestEditor::initialize(schema, type,
			                                  std::span{reinterpret_cast<std::byte*>(next.request.data()),
			                                            std::size_t(next.request.size())}) != rt::Status::Ok)
				return false;
		}
		next.start = next.request;
	} else {
		next.operation = cl::Operation::FieldRead;
		next.responseType = type;
		next.responseBytes = bytes;
	}
	const auto at = p->batch.selection();
	const bool done = p->batch.replace(at, std::move(next),
	                                   write ? said("Make item %L1 a write").arg(at + 1)
	                                         : said("Make item %L1 a read").arg(at + 1));
	p->notify();
	return done;
}
} // namespace telemetry::ux
