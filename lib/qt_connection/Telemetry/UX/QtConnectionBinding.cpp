// One session-owned view registry with automatic retirement and rebinding. MIT.
#include "QtConnectionBinding.hpp"
#include <Telemetry/UX/StatusWords.hpp>
#include <Telemetry/UX/DynamicWatchlist.hpp>
#include <Telemetry/UX/DynamicBatch.hpp>
#include <Telemetry/UX/EndpointPreviews.hpp>
#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QThread>
#include <algorithm>
#include <memory>
#include <vector>

namespace telemetry::ux {
namespace {
QString batchValueStatus(client::ValueStatus value)
{
	using Status = client::ValueStatus;
	switch (value) {
		case Status::Ok:
			return QStringLiteral("Ok");
		case Status::Stale:
			return QStringLiteral("Stale");
		case Status::NoValue:
			return QStringLiteral("NoValue");
		case Status::InvalidPayload:
			return QStringLiteral("InvalidPayload");
	}
	return QStringLiteral("InvalidPayload");
}

BatchSource batchSource(integration::qt::ConnectionSession* value)
{
	using Session = integration::qt::ConnectionSession;
	namespace bt = integration::batch;
	const QPointer<Session> session(value);
	const auto storage = value ? value->storage() : nullptr;
	BatchSource source;
	source.storage = storage;
	source.current = [session, storage] {
		return session && storage && session->ready() && session->storage() == storage &&
		       storage->inspector.isCurrent();
	};
	const auto current = source.current;
	source.busy = [session] {
		return !session || session->busy() || readsHeld(session);
	};
	source.session = [storage, current] {
		return current() ? storage->inspector.session() : 0;
	};
	source.schema = [storage, current] {
		return current() ? storage->schema : runtime::RuntimeSchema{};
	};
	source.capability = [session, current]() -> std::optional<BatchSource::Limits> {
		const auto cap = current() ? session->batchCapability() : std::nullopt;
		if (!cap)
			return {};
		return BatchSource::Limits{cap->itemLimit, cap->requestLimit, cap->replyLimit};
	};
	source.submit = [session, current](std::span<const BatchSource::Request> items,
	                                   BatchSource::Completion done) -> client::Submission {
		if (!current())
			return {client::Status::NotAdmitted, {}};
		if (items.size() > 32)
			return {client::Status::InvalidArgument, {}};
		std::array<Session::BatchRequest, 32> requests{};
		for (std::size_t i = 0; i < items.size(); ++i)
			requests[i] = {items[i].operation, items[i].id, items[i].payload};
		const auto origin = session->storage()->inspector.session();
		return session->batch(
		    std::span{requests}.first(items.size()),
		    [done = std::move(done), origin](const bt::BatchResult& result) noexcept {
			    BatchCompletion out;
			    // When the reply came, to the millisecond: a transfer's values share it (BA-5).
			    out.at = QDateTime::currentMSecsSinceEpoch();
			    out.status = result.operation.status;
			    out.succeeded = result.operation.succeeded();
			    out.valueStatus = batchValueStatus(result.valueStatus);
			    out.count = result.count <= out.rows.size() ? int(result.count) : 0;
			    for (int i = 0; i < out.count; ++i) {
				    const auto& item = result.items[std::size_t(i)];
				    auto& row = out.rows[std::size_t(i)];
				    row.id = item.id;
				    row.operation = item.operation.operation;
				    const auto valueStatus = batchValueStatus(item.valueStatus);
				    row.result = {{QStringLiteral("status"), unsigned(item.operation.status)},
				                  {QStringLiteral("dispatch"), item.operation.dispatch},
				                  {QStringLiteral("endpointStatus"), item.operation.endpointStatus},
				                  {QStringLiteral("succeeded"), item.operation.succeeded()},
				                  {QStringLiteral("accepted"), item.operation.accepted()},
				                  {QStringLiteral("executed"), item.operation.executed()},
				                  {QStringLiteral("session"), origin},
				                  {QStringLiteral("valueStatus"), valueStatus}};
				    row.hasValue = item.hasValue();
				    if (row.hasValue)
					    row.payload =
					        QByteArray(reinterpret_cast<const char*>(item.operation.payload.data()),
					                   qsizetype(item.operation.payload.size()));
			    }
			    *done = std::move(out);
		    });
	};
	return source;
}

// Which device it is, for what a provider keeps over a break.
void tellDevice(const integration::qt::ConnectionSession& session, DynamicConfiguratorProvider& provider)
{
	provider.setDeviceIdentity(session.deviceId(), session.deviceName(),
	                           session.identityState() == integration::qt::ConnectionSession::IdentityState::Reading);
}
} // namespace

class ConnectionViews final : public QObject {
public:
	QPointer<integration::qt::ConnectionSession> session;
	std::unique_ptr<DynamicConfiguratorBinding> current;
	std::vector<std::unique_ptr<DynamicConfiguratorBinding>> retired;
	std::vector<QPointer<DynamicConfiguratorProvider>> providers;
	// Each progress starts with the next provider, so Watchlists on one
	// session take turns instead of the first one always going first.
	std::size_t turn = 0;
	// Those that read beside them, one turn each too.
	std::vector<ReadingTurn*> turns;
	std::vector<QPointer<QtConnectionBinding>> adapters;
	bool allowed = false, publishing = false, previewQueued = false;
	EndpointPreviews previews{this};
	QHash<const void*, QPair<quint64, bool>> watchRevisions;
	QSet<quint32> watched;

	explicit ConnectionViews(integration::qt::ConnectionSession& owner)
	    : QObject(&owner), session(&owner)
	{
		QObject::connect(&owner, &integration::qt::ConnectionSession::aboutToRetire, this, [this] {
			retire();
		});
		QObject::connect(&owner, &integration::qt::ConnectionSession::progressed, this, [this] {
			poll();
		});
		QObject::connect(&owner, &integration::qt::ConnectionSession::dataInvalidated, this,
		                 [this] {
			                 const QPointer<ConnectionViews> alive(this);
			                 previews.invalidateValues();
			                 if (alive && current)
				                 current->invalidateData();
		                 });
		QObject::connect(&owner, &integration::qt::ConnectionSession::admissionChanged, this,
		                 [this] {
			                 admit();
		                 });
		QObject::connect(&owner, &QObject::destroyed, this, [this] {
			session.clear();
			retire();
			poll();
		});
		admit();
	}

	~ConnectionViews() override
	{
		retire();
		poll();
		// Session destruction closes/drains its native owner before destroying
		// QObject children. Accepted view backing therefore remains stable.
		for (const auto& binding : retired)
			if (!binding->drained())
				qFatal("Destroy the Qt connection outside its native callback stack");
	}

	void retire()
	{
		const QPointer<ConnectionViews> guard(this);
		previews.retire();
		if (!guard) return;
		watched.clear(); watchRevisions.clear();
		if (!current)
			return;
		current->retire();
		retired.push_back(std::move(current));
		const auto readers = turns;
		for (auto* reader : readers)
			if (reads(reader))
				reader->detach();
		const auto liveProviders = providers;
		const QPointer<ConnectionViews> alive(this);
		for (const auto& provider : liveProviders) {
			if (provider)
				provider->setBinding(nullptr);
			if (!alive)
				return;
		}
	}

	[[nodiscard]] bool reads(const ReadingTurn* reader) const
	{
		return std::find(turns.cbegin(), turns.cend(), reader) != turns.cend();
	}

	void poll()
	{
		if (publishing)
			return;
		publishing = true;
		const QPointer<ConnectionViews> alive(this);
		for (std::size_t i = 0; i < retired.size(); ++i) {
			retired[i]->poll();
			if (!alive)
				return;
		}
		if (current)
			current->poll();
		if (!alive)
			return;
		const auto watchers = providers;
		const auto readers = turns;
		const auto everyone = watchers.size() + readers.size();
		const auto first = everyone ? turn++ % everyone : 0;
		for (std::size_t k = 0; k < everyone; ++k) {
			const auto at = (first + k) % everyone;
			if (at >= watchers.size()) {
				if (auto* reader = readers[at - watchers.size()]; reads(reader))
					reader->poll();
				if (!alive)
					return;
				continue;
			}
			const auto& provider = watchers[at];
			if (provider) {
				provider->pollWatch();
				if (provider)
					provider->pollBatch();
			}
			if (!alive)
				return;
		}
		std::erase_if(retired, [](const auto& binding) {
			return binding->drained();
		});
		std::erase_if(providers, [](const auto& value) {
			return value.isNull();
		});
		std::erase_if(adapters, [](const auto& value) {
			return value.isNull();
		});
		// Watch membership is copied only when it changes, never per visible row.
		QHash<const void*, QPair<quint64, bool>> revisions;
		for (const auto& provider : providers)
			if (provider) revisions.insert(provider.data(), {quint64(provider->watchRevision()), provider->watchActive()});
		for (const auto* reader : turns)
			revisions.insert(reader, {reader->revision(), true});
		if (revisions != watchRevisions) {
			watched.clear();
			for (const auto* reader : turns) {
				const auto keys = reader->reads();
				for (const auto key : keys)
					if (watch_key::isWhole(key))
						watched.insert(watch_key::field(key));
			}
			// The Watchlist's rows and the Plot's own (RD-1a): either reads them.
			for (const auto& provider : providers) if (provider && provider->watchActive()) {
				for (const auto* model : {provider->watchlist(), provider->plotReads()}) {
					for (int row = 0; model && row < model->rowCount(); ++row) {
						// A whole Field only: a struct with watched values keeps its preview.
						const auto key = WatchKey(model->data(model->index(row, 0), WatchlistModel::WatchKeyRole).toULongLong());
						if (watch_key::isWhole(key))
							watched.insert(watch_key::field(key));
					}
				}
			}
			watchRevisions = std::move(revisions);
		}
		// progressed() is published while Session still guards native progress.
		// Its public readFieldValue() correctly refuses submissions on that stack.
		// Coalesce one owner-loop turn after every explicit view and Watch/Batch
		// had its turn; recheck demand, admission and busy there before submitting.
		if (!previewQueued) {
			previewQueued = true;
			QMetaObject::invokeMethod(this, [this] {
				previewQueued = false;
				previews.poll();
			}, Qt::QueuedConnection);
		}
		publishing = false;
	}

	void admit()
	{
		if (!session || !session->ready()) {
			retire();
			poll();
			return;
		}
		if (current)
			return;
		const auto owner = session->storage();
		if (!owner)
			return;
		current = std::make_unique<DynamicConfiguratorBinding>(
		    owner->inspector, owner, nullptr,
		    QStringLiteral("0x%1").arg(owner->schema.fingerprint(), 16, 16, QLatin1Char('0')));
		current->setMutationsAllowed(allowed);
		// The providers submit to the session's Workbench, past the session,
		// which runs only when it has work: each accepted request wakes it, or
		// it would wait for the session's idle heartbeat, up to a second.
		QObject::connect(current.get(), &DynamicConfiguratorBinding::submitted, session.data(),
		                 [target = QPointer<integration::qt::ConnectionSession>(session)] {
			                 if (target)
				                 target->wake();
		                 });
		EndpointPreviewSource source;
		const QPointer<ConnectionViews> registry(this);
		const QPointer<integration::qt::ConnectionSession> target(session);
		source.backing = owner;
		source.current = [target, owner] {
			return target && target->ready() && target->storage() == owner && owner->inspector.isCurrent();
		};
		const auto valid = source.current;
		source.schema = [owner, valid] { return valid() ? owner->schema : runtime::RuntimeSchema{}; };
		source.session = [owner, valid] { return valid() ? owner->inspector.session() : 0; };
		source.watched = [registry](quint32 id) { return registry && registry->watched.contains(id); };
		source.busy = [registry, target, valid] {
			if (!registry || !target || !valid() || target->busy() || readsHeld(target)) return true;
			for (const auto& provider : registry->providers)
				if (provider && (provider->busy() || provider->watchPending() ||
				    provider->batchPending() || provider->watchWriting())) return true;
			return std::any_of(registry->turns.cbegin(), registry->turns.cend(),
			                   [](const ReadingTurn* reader) { return reader->pending(); });
		};
		source.read = [target, valid](quint32 id, EndpointPreviewSource::Completion done) -> client::Submission {
			if (!target || !valid()) return {client::Status::NotAdmitted, {}};
			return target->readFieldValue(id, [done = std::move(done)](const integration::dynamic::DynamicResult& result) noexcept {
				EndpointPreviewResult out;
				out.status = result.operation.status;
				out.hasValue = result.operation.succeeded() && result.hasValue();
				if (out.hasValue) {
					const auto bytes = result.value.bytes();
					if (bytes && bytes.value.size() <= EndpointPreviews::fieldBytesLimit)
						out.bytes = QByteArray(reinterpret_cast<const char*>(bytes.value.data()), qsizetype(bytes.value.size()));
					else out.hasValue = false;
				}
				if (!out.hasValue)
					out.reason = QStringLiteral("Field unavailable (client %1, dispatch %2, endpoint %3, value %4).")
					    .arg(int(result.operation.status)).arg(result.operation.dispatch)
					    .arg(result.operation.endpointStatus).arg(int(result.valueStatus));
				*done = std::move(out);
			});
		};
		// Several Fields in one request (PV-2): scalars by ReadMany, whole
		// Fields by a Batch of FieldReads, each with the device's budget.
		const auto copied = [](const runtime::DynamicValueView& value, EndpointPreviewResult& out) {
			const auto bytes = value.bytes();
			out.hasValue = bytes && bytes.value.size() <= EndpointPreviews::fieldBytesLimit;
			if (out.hasValue)
				out.bytes = QByteArray(reinterpret_cast<const char*>(bytes.value.data()), qsizetype(bytes.value.size()));
		};
		source.readManyBudget = [target, valid]() -> std::optional<read_portions::Budget> {
			const auto capability = target && valid() ? target->readManyCapability() : std::nullopt;
			if (!capability) return std::nullopt;
			return read_portions::Budget{capability->itemLimit, capability->requestLimit, capability->replyLimit};
		};
		source.batchBudget = [target, valid]() -> std::optional<read_portions::Budget> {
			const auto capability = target && valid() ? target->batchCapability() : std::nullopt;
			if (!capability) return std::nullopt;
			return read_portions::Budget{capability->itemLimit, capability->requestLimit, capability->replyLimit};
		};
		source.readMany = [target, valid, copied](std::span<const std::uint32_t> ids,
		                                          EndpointPreviewSource::ManyCompletion done) -> client::Submission {
			if (!target || !valid()) return {client::Status::NotAdmitted, {}};
			return target->readMany(ids, [done = std::move(done), copied](const integration::read_many::ReadManyResult& result) noexcept {
				EndpointPreviewManyResult out;
				out.status = result.operation.status;
				if (out.status == client::Status::Ok && !result.operation.succeeded())
					out.status = client::Status::CodecError;
				for (int i = 0; out.status == client::Status::Ok && i < result.count; ++i) {
					const auto& item = result.items[std::size_t(i)];
					EndpointPreviewResult one;
					one.status = client::Status::Ok;
					if (item.status == integration::read_many::wire::ItemStatus::Ok && item.hasValue())
						copied(item.value, one);
					if (!one.hasValue)
						one.reason = QStringLiteral("Field unavailable (item %1, value %2).")
						                 .arg(int(item.status)).arg(int(item.valueStatus));
					out.items.emplace_back(item.id, std::move(one));
				}
				*done = std::move(out);
			});
		};
		source.readBatch = [target, valid, copied](std::span<const std::uint32_t> ids,
		                                           EndpointPreviewSource::ManyCompletion done) -> client::Submission {
			if (!target || !valid()) return {client::Status::NotAdmitted, {}};
			if (ids.empty() || ids.size() > 32) return {client::Status::InvalidArgument, {}};
			std::array<integration::qt::ConnectionSession::BatchRequest, 32> requests{};
			for (std::size_t i = 0; i < ids.size(); ++i)
				requests[i] = {client::Operation::FieldRead, ids[i], {}};
			return target->batch(std::span{requests}.first(ids.size()),
			                     [done = std::move(done), copied](const integration::batch::BatchResult& result) noexcept {
				EndpointPreviewManyResult out;
				out.status = result.operation.status;
				if (out.status == client::Status::Ok && !result.operation.succeeded())
					out.status = client::Status::CodecError;
				for (std::size_t i = 0; out.status == client::Status::Ok && i < result.count; ++i) {
					const auto& item = result.items[i];
					EndpointPreviewResult one;
					one.status = item.operation.status;
					if (item.hasValue())
						copied(item.value, one);
					if (!one.hasValue)
						one.reason = QStringLiteral("Field unavailable (dispatch %1, endpoint %2).")
						                 .arg(item.operation.dispatch).arg(item.operation.endpointStatus);
					out.items.emplace_back(item.id, std::move(one));
				}
				*done = std::move(out);
			});
		};
		const QPointer<ConnectionViews> sourceGuard(this);
		previews.setSource(std::move(source));
		if (!sourceGuard || !current) return;
		QObject::connect(current.get(), &DynamicConfiguratorBinding::managedMutationAccepted,
		                 &previews, &EndpointPreviews::invalidateValues);
		QObject::connect(current.get(), &DynamicConfiguratorBinding::operationFinished, this,
		                 [this](const QVariantMap& facts) {
			                 const auto observers = adapters;
			                 for (const auto& adapter : observers)
				                 if (adapter)
					                 Q_EMIT adapter->operationFinished(facts);
		                 });
		const auto liveProviders = providers;
		const QPointer<ConnectionViews> alive(this);
		for (const auto& provider : liveProviders) {
			if (provider) {
				provider->setEndpointPreviews(&previews);
				if (!alive) return;
				if (provider) tellDevice(*session, *provider);
				if (!alive) return;
				if (provider) provider->setBinding(current.get());
				if (provider)
					provider->setWatchSource(watchSource(session));
				if (provider)
					provider->setBatchSource(batchSource(session));
			}
			if (!alive)
				return;
		}
		const auto readers = turns;
		for (auto* reader : readers) {
			if (reads(reader))
				reader->attach(watchSource(session));
			if (!alive)
				return;
		}
	}
};

QtConnectionBinding::QtConnectionBinding(integration::qt::ConnectionSession* session,
                                         QObject* parent)
    : QObject(parent), session_(session)
{
	if (!session)
		return;
	Q_ASSERT(session->thread() == thread());
	ConnectionViews* registry = nullptr;
	for (auto* child : session->children())
		if (auto* existing = dynamic_cast<ConnectionViews*>(child)) {
			registry = existing;
			break;
		}
	if (!registry)
		registry = new ConnectionViews(*session);
	views_ = registry;
	registry->adapters.emplace_back(this);
	QObject::connect(session, &integration::qt::ConnectionSession::stateChanged, this,
	                 &QtConnectionBinding::stateChanged);
	QObject::connect(session, &QObject::destroyed, this, [this] {
		Q_EMIT stateChanged();
	});
}

QtConnectionBinding::~QtConnectionBinding() = default;

DynamicConfiguratorProvider* QtConnectionBinding::createProvider(QObject* parent)
{
	Q_ASSERT(thread() == QThread::currentThread());
	auto* registry = dynamic_cast<ConnectionViews*>(views_.data());
	auto* provider = new DynamicConfiguratorProvider(registry ? registry->current.get() : nullptr,
	                                                 parent ? parent : this);
	if (registry)
		registry->providers.emplace_back(provider);
	if (registry) {
		provider->setEndpointPreviews(&registry->previews);
		QObject::connect(provider, &DynamicConfiguratorProvider::watchCompleted, &registry->previews,
		                 &EndpointPreviews::ingest);
		QObject::connect(provider, &DynamicConfiguratorProvider::plotReadCompleted, &registry->previews,
		                 &EndpointPreviews::ingest);
	}
	provider->setWatchSource(watchSource(session_));
	provider->setBatchSource(batchSource(session_));
	// The device's Modbus map, as the session reads it (MB-1c): published
	// now and on every change, never read here.
	if (session_) {
		const QPointer<integration::qt::ConnectionSession> session(session_);
		const QPointer<DynamicConfiguratorProvider> fed(provider);
		const auto publish = [session, fed] {
			if (!session || !fed)
				return;
			using State = integration::qt::ConnectionSession::ModbusMapState;
			const auto state = session->modbusMapState();
			const auto words = state == State::Known        ? QStringLiteral("known")
			                   : state == State::Reading    ? QStringLiteral("reading")
			                   : state == State::Unreadable ? QStringLiteral("unreadable")
			                                                : QStringLiteral("absent");
			fed->setModbusMap(words, session->modbusMap(), session->modbusMapProblem());
		};
		publish();
		QObject::connect(session_, &integration::qt::ConnectionSession::modbusMapChanged, provider, publish);
		tellDevice(*session_, *provider);
		QObject::connect(session_, &integration::qt::ConnectionSession::identityChanged, provider, [session, provider] {
			if (session)
				tellDevice(*session, *provider);
		});
	}
	providers_.removeIf([](const auto& value) {
		return value.isNull();
	});
	providers_.append(provider);
	const QPointer<DynamicConfiguratorProvider> alive(provider);
	provider->setPresentationOverlay(presentation_);
	return alive.data();
}

bool QtConnectionBinding::setPresentation(const QByteArray& json)
{
	Q_ASSERT(thread() == QThread::currentThread());
	if (presentationChanging_)
		return false;
	providers_.removeIf([](const auto& value) {
		return value.isNull();
	});
	for (const auto& provider : std::as_const(providers_))
		if (provider && !provider->canSetPresentation())
			return false;
	auto overlay = presentation_;
	if (!overlay.replace(json, presentationProblem_)) {
		Q_EMIT stateChanged();
		return false;
	}
	presentation_ = overlay;
	presentationChanging_ = true;
	const auto providers = providers_;
	const QPointer<QtConnectionBinding> alive(this);
	for (const auto& provider : providers) {
		if (provider)
			provider->setPresentationOverlay(overlay);
		if (!alive)
			return true;
	}
	presentationChanging_ = false;
	Q_EMIT stateChanged();
	return true;
}

QString QtConnectionBinding::presentationProblem() const
{
	return presentationProblem_;
}

bool QtConnectionBinding::connected() const
{
	return session_ && session_->ready();
}

QString QtConnectionBinding::problem() const
{
	return session_ ? session_->lastError() : QStringLiteral("Connection is closed");
}

bool QtConnectionBinding::mutationsAllowed() const
{
	return connected() && programAllows();
}

bool QtConnectionBinding::programAllows() const
{
	const auto* registry = dynamic_cast<const ConnectionViews*>(views_.data());
	return registry && registry->allowed;
}

void QtConnectionBinding::setMutationsAllowed(bool allowed)
{
	auto* registry = dynamic_cast<ConnectionViews*>(views_.data());
	if (!registry || registry->allowed == allowed)
		return;
	registry->allowed = allowed;
	const QPointer<ConnectionViews> alive(registry);
	if (registry->current)
		registry->current->setMutationsAllowed(allowed);
	if (!alive)
		return;
	const auto observers = registry->adapters;
	for (const auto& adapter : observers)
		if (adapter)
			Q_EMIT adapter->stateChanged();
}

integration::qt::ConnectionSession* QtConnectionBinding::session() const
{
	return session_;
}

void QtConnectionBinding::add(ReadingTurn& turn)
{
	auto* registry = dynamic_cast<ConnectionViews*>(views_.data());
	if (!registry || registry->reads(&turn))
		return;
	registry->turns.push_back(&turn);
	if (registry->current)
		turn.attach(watchSource(session_));
}

void QtConnectionBinding::remove(ReadingTurn& turn)
{
	if (auto* registry = dynamic_cast<ConnectionViews*>(views_.data()))
		std::erase(registry->turns, &turn);
}

void QtConnectionBinding::read(const WatchFrame& frame)
{
	if (auto* registry = dynamic_cast<ConnectionViews*>(views_.data()))
		registry->previews.ingest(frame);
}

client::Submission QtConnectionBinding::write(quint32 field, const QByteArray& value, Written done)
{
	const QPointer<ConnectionViews> registry(dynamic_cast<ConnectionViews*>(views_.data()));
	// One write of this Field, from a reading host's own control: what shows
	// that Field goes stale, a draft or typed arguments in a panel stay.
	const DynamicConfiguratorBinding::WriteScope scope(registry && registry->current ? registry->current.get() : nullptr,
	                                                   field, nullptr, true);
	const auto submitted = writeField(session_, field, value, std::move(done));
	if (submitted && registry)
		registry->previews.invalidateValues();
	if (submitted && registry && registry->current)
		registry->current->invalidateData();
	return submitted;
}

} // namespace telemetry::ux
