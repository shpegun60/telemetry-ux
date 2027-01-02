/*
 * @file WatchSource.cpp
 * @brief The session's reads for a polling list, each answer in owned copies.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "WatchSource.hpp"
#include <Telemetry/UX/PathValue.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include <integration/workbench/Operations.hpp>
#include <QtCore/QVariant>
#include <algorithm>
#include <memory>
#include <tuple>
#include <vector>

namespace telemetry::ux {
namespace {
constexpr const char* readsHeldProperty = "telemetryUxReadsHeld";
constexpr const char* readPlaceProperty = "telemetryUxReadPlace";

// How long a read of a list may wait and take. Its time counts from its place in the queue, behind others whose
// requests may take half a minute each, and one that ran out there would end the list, or end the connection when it was
// just sent. So it has as long as it takes: from the moment it is sent the session gives every exchange 30 s, whatever
// the request was given, and a connection that ends completes them all.
//
// Where nobody is before it, it goes out at once, and then it has the 30 s of a request that names no limit: on a serial
// line the SDK (since 1.7.0) gives a device up after 10 s that answers nothing to such a one, and waits for a limit of the
// caller's own, as the longest one is, to its end.
std::uint32_t readMs(const integration::qt::ConnectionSession& session)
{
	return session.busy() ? client::maxTimeoutMs : 30000U;
}

// The places of the session's queue. The last free one is left to others, whose requests are turned away without it.
template<std::size_t N, std::size_t Payload, std::size_t Snapshot, std::size_t Callback>
constexpr std::size_t placesOf(const integration::workbench::WorkbenchModel<N, Payload, Snapshot, Callback>*)
{
	return N;
}
constexpr auto queuePlaces = placesOf(static_cast<const integration::qt::HostWorkbench*>(nullptr));

// The one read of all the lists on a session that may be on its way: its answer's slot, empty until it comes and
// gone when nobody waits for it. One at a time, so that lists which take their place in the queue do not fill it.
using ReadPlace = std::shared_ptr<std::weak_ptr<std::optional<WatchlistCompletion>>>;

ReadPlace readPlace(integration::qt::ConnectionSession* session)
{
	auto place = session->property(readPlaceProperty).value<ReadPlace>();
	if (!place) {
		place = std::make_shared<ReadPlace::element_type>();
		session->setProperty(readPlaceProperty, QVariant::fromValue(place));
	}
	return place;
}

// A read that keeps the place once it is accepted; its slot is its last argument.
template<class... Args>
std::function<client::Submission(Args...)> placed(std::function<client::Submission(Args...)> read, const ReadPlace& place)
{
	return [read = std::move(read), place](Args... args) {
		const WatchlistSource::Completion slot = std::get<sizeof...(Args) - 1>(std::tie(args...));
		const auto submitted = read(std::move(args)...);
		if (submitted)
			*place = slot;
		return submitted;
	};
}

// A whole Field's value type: the type its read answers with.
WatchValueType fieldType(const integration::qt::ConnectionStorage& storage, quint32 id)
{
	const auto binding = storage.inspector.bindField(id);
	return binding ? watchType(storage.schema, binding.endpoint.responseType()) : WatchValueType{};
}
WatchNativeStatus watchStatus(const client::ResultView& result, int valueStatus)
{
	return {qint32(result.status), result.dispatch, result.endpointStatus, result.codec, valueStatus};
}
void copyWatchValue(WatchValueBits& into, const runtime::DynamicValueView& value)
{
	const auto bytes = value.bytes();
	if (bytes) (void)into.assign(bytes.value.data(), bytes.value.size());
}
// The value at a leaf of a struct or array value, by the steps WatchLeaves
// located it with; false when the reply lacks it.
bool fillLeaf(WatchlistCompletion::Row& row, runtime::DynamicValueView value, const WatchLeaves::Leaf& leaf)
{
	for (std::size_t step = 0; step < leaf.depth; ++step) {
		const auto next = leaf.steps[step].element ? value.index(leaf.steps[step].index)
		                                           : value.member(leaf.steps[step].index);
		if (!next)
			return false;
		value = next.value;
	}
	row.status = QStringLiteral("Ok");
	copyWatchValue(row.value, value);
	row.text = WatchlistModel::formatValue(value);
	row.sample = WatchlistModel::sampleOf(value);
	return true;
}
// A struct or array Field's leaves as rows to fill, with their steps; empty
// when the Field or a leaf can't be read this way.
bool planLeaves(const integration::qt::ConnectionStorage& storage, WatchLeaves& numbered, quint32 field,
                std::span<const std::uint32_t> leaves, std::vector<WatchlistCompletion::Row>& rows,
                std::vector<WatchLeaves::Leaf>& plan)
{
	if (leaves.empty() || leaves.size() > std::size_t(watchlistRowLimit))
		return false;
	const auto binding = storage.inspector.bindField(field);
	const auto root = binding ? binding.endpoint.responseType() : TypeId{0};
	const auto* type = binding ? storage.schema.type(root) : nullptr;
	if (!type || (type->kind != TypeKind::Struct && type->kind != TypeKind::Array) || type->wireBytes == 0 ||
	    type->wireBytes > workbenchSnapshotBytes)
		return false;
	if (!numbered.matches(storage.schema))
		numbered.reset(storage.schema);
	for (std::size_t i = 0; i < leaves.size(); ++i) {
		auto leaf = numbered.locate(root, leaves[i]);
		if (!leaf || (i && leaves[i] <= leaves[i - 1]))
			return false;
		WatchlistCompletion::Row row;
		row.id = field;
		row.leaf = leaves[i] + 1;
		row.value.type = watchType(storage.schema, leaf->type);
		if (!row.value.type.valid())
			return false;
		rows.push_back(std::move(row));
		plan.push_back(std::move(*leaf));
	}
	return true;
}
// A row with no value: "Refused: " when the device answered no, "Failed: "
// when no answer came or it could not be read - the statuses the Watchlist
// words as "Refused" and "Failed" - and why, from the one table (S4-F), for
// the row's tooltip.
QString refusedText(const client::ResultView& result)
{
	return result.status == client::Status::Ok
	           ? QStringLiteral("Refused: %1")
	                 .arg(status_words::said(result.operation, result.dispatch, result.endpointStatus))
	           : QStringLiteral("Failed: %1").arg(status_words::said(result.status));
}

// A reading's time: when its reply arrived (PL-2 b), which the storage holds
// while it hands that reply to the client - however late the GUI thread got
// round to it; the time now when there is none (a timeout, a refusal made
// before sending). UTC goes back by the same amount.
WatchTimestamp replyStamp(const integration::qt::ConnectionStorage* storage)
{
	const auto now = WatchTimestamp::now();
	const auto arrival = storage ? storage->deliveringArrivalNs : 0;
	if (arrival <= 0 || arrival > now.monotonicNs)
		return now;
	return {arrival, now.utcMs - (now.monotonicNs - arrival) / 1000000};
}

// A push's time: when its last byte arrived; the time now when that is not
// known. UTC goes back by the same amount.
WatchTimestamp arrivalStamp(qint64 arrivalNs)
{
	const auto now = WatchTimestamp::now();
	if (arrivalNs <= 0 || arrivalNs > now.monotonicNs)
		return now;
	return {arrivalNs, now.utcMs - (now.monotonicNs - arrivalNs) / 1000000};
}

// A ReadMany item's status in the words a row keeps.
QString itemWords(protocol::encoded::read_many::ItemStatus status, bool hasValue)
{
	using Item = protocol::encoded::read_many::ItemStatus;
	switch (status) {
		case Item::Ok:
			return hasValue ? QStringLiteral("Ok") : QStringLiteral("Stale");
		case Item::NotFound:
			return QStringLiteral("NotFound");
		case Item::UnsupportedType:
			return QStringLiteral("UnsupportedType");
		case Item::Unavailable:
			return QStringLiteral("Unavailable");
		case Item::ReadError:
			return QStringLiteral("ReadError");
	}
	return QStringLiteral("ReadError");
}

// A pushed item as a row: read as a ReadMany item is, with its Field's type.
WatchlistCompletion::Row pushedRow(const integration::qt::ConnectionStorage& storage, quint32 id,
                                   const WatchValueType& type, protocol::encoded::read_many::ItemStatus status,
                                   std::span<const std::byte> payload)
{
	namespace rm = integration::read_many;
	WatchlistCompletion::Row row;
	row.id = id;
	row.value.type = type;
	row.itemStatus = qint32(status);
	bool has = false;
	if (status == protocol::encoded::read_many::ItemStatus::Ok) {
		const auto view = storage.schema.view(type.typeId, payload);
		if (view) {
			has = true;
			row.valueStatus = qint32(rm::ValueStatus::Ok);
			copyWatchValue(row.value, view.value);
			row.text = WatchlistModel::formatValue(view.value);
			row.sample = WatchlistModel::sampleOf(view.value);
		} else {
			row.valueStatus = qint32(rm::ValueStatus::InvalidPayload);
		}
	}
	row.status = itemWords(status, has);
	return row;
}
} // namespace

void holdReads(integration::qt::ConnectionSession* session, bool hold)
{
	if (session)
		session->setProperty(readsHeldProperty, hold ? QVariant(true) : QVariant());
}

bool readsHeld(const integration::qt::ConnectionSession* session)
{
	return session && session->property(readsHeldProperty).toBool();
}

WatchlistSource watchSource(integration::qt::ConnectionSession* value)
{
	using Session = integration::qt::ConnectionSession;
	namespace rm = integration::read_many;
	namespace bt = integration::batch;
	const QPointer<Session> session(value);
	const auto storage = value ? value->storage() : nullptr;
	WatchlistSource source;
	source.storage = storage;
	source.current = [session, storage] {
		return session && storage && session->ready() && session->storage() == storage &&
		       storage->inspector.isCurrent();
	};
	const auto current = source.current;
	source.schema = [storage, current] {
		return current() ? storage->schema : runtime::RuntimeSchema{};
	};
	source.busy = [session] {
		return !session || session->busy() || readsHeld(session);
	};
	const auto place = value ? readPlace(value) : std::make_shared<ReadPlace::element_type>();
	source.held = [session, storage, place] {
		const auto waiting = place->lock();
		return !session || readsHeld(session) || (waiting && !*waiting) || !storage || storage->inspector.pending() + 2 > queuePlaces;
	};
	source.capability = [session, current]() -> std::optional<WatchlistSource::Limits> {
		const auto capability = current() ? session->readManyCapability() : std::nullopt;
		if (!capability)
			return {};
		return WatchlistSource::Limits{capability->itemLimit, capability->requestLimit,
		                               capability->replyLimit};
	};
	source.fieldBytes = [storage, current](quint32 id) -> std::optional<unsigned> {
		if (!current())
			return {};
		const auto binding = storage->inspector.bindField(id);
		const auto* type =
		    binding ? storage->schema.type(binding.endpoint.responseType()) : nullptr;
		if (!type || (type->kind != TypeKind::Scalar && type->kind != TypeKind::Enum) ||
		    type->wireBytes == 0 || type->wireBytes > 8)
			return {};
		return type->wireBytes;
	};
	// The same rule as fieldBytes, over every Field in one pass, for the Device
	// tree's watch boxes: binding each Field by id would search the schema
	// once per Field.
	source.holdable = [storage, current]() -> QSet<quint32> {
		QSet<quint32> ids;
		if (!current())
			return ids;
		for (const auto& endpoint : storage->schema.endpoints(telemetry::descriptor::Category::Field)) {
			// A Field read answers with the Field's own type (DynamicClient::contract).
			const auto* type = storage->schema.type(endpoint.typeId);
			if (type && (type->kind == TypeKind::Scalar || type->kind == TypeKind::Enum) &&
			    type->wireBytes != 0 && type->wireBytes <= 8)
				ids.insert(endpoint.id);
		}
		return ids;
	};
	source.readMany = [session, storage, current](std::span<const std::uint32_t> ids,
	                                     WatchlistSource::Completion done) -> client::Submission {
		if (!current())
			return {client::Status::NotAdmitted, {}};
		if (ids.empty() || ids.size() > 32) return {client::Status::InvalidArgument, {}};
		auto frozen = std::make_shared<std::array<WatchlistCompletion::Row, 32>>();
		for (std::size_t i = 0; i < ids.size(); ++i) {
			(*frozen)[i].id = ids[i];
			(*frozen)[i].value.type = fieldType(*storage, ids[i]);
			if (!(*frozen)[i].value.type.valid()) return {client::Status::NotAdmitted, {}};
		}
		const WatchSourceSnapshot origin{storage->inspector.session(), storage->schema.fingerprint(), storage->schema.generation()};
		return session->readMany(
		    ids, [done = std::move(done), frozen = std::move(frozen), origin, storage](
		             const rm::ReadManyResult& result) noexcept {
			    WatchlistCompletion out;
			    out.rows = *frozen;
			    out.source = origin;
			    out.native = watchStatus(result.operation, int(result.valueStatus));
			    out.completed = replyStamp(storage.get());
			    out.status = result.operation.status;
			    if (out.status == client::Status::Ok &&
			        (!result.operation.succeeded() || result.valueStatus != rm::ValueStatus::Ok))
				    out.status = client::Status::CodecError;
			    out.count = result.count;
			    if (out.count > int(out.rows.size())) {
				    out.status = client::Status::CodecError;
				    out.count = 0;
			    }
			    for (int i = 0; i < out.count; ++i) {
				    const auto& item = result.items[i];
				    auto& row = out.rows[i];
				    row.id = item.id;
				    row.itemStatus = qint32(item.status);
				    row.valueStatus = qint32(item.valueStatus);
				    switch (item.status) {
					    case rm::wire::ItemStatus::Ok:
						    row.status =
						        item.hasValue() ? QStringLiteral("Ok") : QStringLiteral("Stale");
						    break;
					    case rm::wire::ItemStatus::NotFound:
						    row.status = QStringLiteral("NotFound");
						    break;
					    case rm::wire::ItemStatus::UnsupportedType:
						    row.status = QStringLiteral("UnsupportedType");
						    break;
					    case rm::wire::ItemStatus::Unavailable:
						    row.status = QStringLiteral("Unavailable");
						    break;
					    case rm::wire::ItemStatus::ReadError:
						    row.status = QStringLiteral("ReadError");
						    break;
				    }
				    if (item.hasValue()) {
					    copyWatchValue(row.value, item.value);
					    row.text = WatchlistModel::formatValue(item.value);
					    row.sample = WatchlistModel::sampleOf(item.value);
				    }
			    }
			    *done = std::move(out);
		    },
		    readMs(*session));
	};
	// Pushes (SUB-1): the session's watch() over subscribe.bin. Each push's
	// items are read as ReadMany's are, with each Field's type found once.
	source.pushCapability = [session, current]() -> std::optional<WatchlistSource::PushLimits> {
		const auto capability = current() ? session->pushCapability() : std::nullopt;
		if (!capability)
			return std::nullopt;
		// The room the device's largest push leaves for values: its frame
		// less the header and the count, as its own check counts it.
		namespace sw = protocol::encoded::subscribe;
		const unsigned frame = unsigned(protocol::encoded::headerBytes) + 2u;
		const unsigned room = capability->pushBytes > frame ? unsigned(capability->pushBytes) - frame : 1u;
		return WatchlistSource::PushLimits{capability->maxItems,
		                                   capability->minPeriodMs,
		                                   capability->minLeaseMs,
		                                   capability->maxLeaseMs,
		                                   room,
		                                   (capability->modes & sw::modeEvery) != 0,
		                                   (capability->modes & sw::modeChanged) != 0};
	};
	source.watch = [session, storage, current](std::span<const std::uint32_t> ids,
	                                           WatchlistSource::PushPlan plan,
	                                           std::function<void(WatchlistCompletion)> deliver) -> bool {
		if (!current() || ids.empty() || !deliver)
			return false;
		auto types = std::make_shared<QHash<quint32, WatchValueType>>();
		for (const auto id : ids) {
			const auto type = fieldType(*storage, id);
			if (!type.valid())
				return false;
			types->insert(id, type);
		}
		const WatchSourceSnapshot origin{storage->inspector.session(), storage->schema.fingerprint(),
		                                 storage->schema.generation()};
		Session::WatchOptions options;
		options.mode = plan.changed ? protocol::encoded::subscribe::Mode::Changed : protocol::encoded::subscribe::Mode::Every;
		options.periodMs = plan.periodMs;
		options.heartbeatMs = plan.heartbeatMs;
		options.leaseMs = plan.leaseMs;
		return session->watch(
		    ids, options,
		    [types, origin, storage, deliver = std::move(deliver)](const integration::encoded::PushEvent& event,
		                                                           qint64 arrivalNs) {
			    WatchlistCompletion out;
			    out.source = origin;
			    out.missed = event.missed;
			    out.completed = arrivalStamp(arrivalNs);
			    out.native.value = qint32(rm::ValueStatus::Ok);
			    out.members.reserve(event.items.count);
			    for (const auto item : event.items)
				    out.members.push_back(pushedRow(*storage, item.id, types->value(item.id), item.status, item.payload));
			    out.count = int(out.members.size());
			    deliver(std::move(out));
		    });
	};
	// Pushes no watch of this connection asked for (SUB-2): read as the
	// watch's are, each Field's type found by its id; an item of a Field the
	// Watchlist could not hold is left out, and a push with none is not
	// handed on. Every listener - the Watchlist, the Plot's own reads - holds
	// a token; the session's one callback hands each push to every listener
	// whose token is still held. The session is told on the first listener of
	// this source, which replaces a source before it.
	using Deliver = std::function<void(WatchlistCompletion)>;
	const auto listeners = std::make_shared<std::vector<std::weak_ptr<Deliver>>>();
	source.unsolicited = [session, storage, current, listeners](Deliver deliver) -> std::shared_ptr<void> {
		if (!session || !storage || !deliver)
			return {};
		auto held = std::make_shared<Deliver>(std::move(deliver));
		std::erase_if(*listeners, [](const std::weak_ptr<Deliver>& listener) { return listener.expired(); });
		const bool first = listeners->empty();
		listeners->push_back(held);
		if (first)
			session->setUnsolicitedPushCallback(
			    [storage, current, listeners](const Session::UnsolicitedPush& push, qint64 arrivalNs) {
				    if (!current())
					    return;
				    WatchlistCompletion out;
				    out.source = {storage->inspector.session(), storage->schema.fingerprint(),
				                  storage->schema.generation()};
				    out.completed = arrivalStamp(arrivalNs);
				    out.native.value = qint32(rm::ValueStatus::Ok);
				    for (const auto item : push.items) {
					    const auto type = fieldType(*storage, item.id);
					    if (type.valid())
						    out.members.push_back(pushedRow(*storage, item.id, type, item.status, item.payload));
				    }
				    if (out.members.empty())
					    return;
				    out.count = int(out.members.size());
				    // The listeners as they are now: one may let go of its
				    // token, or another take one, while this push is handed on.
				    const auto now = *listeners;
				    for (const auto& listener : now)
					    if (const auto deliverTo = listener.lock())
						    (*deliverTo)(out);
			    });
		return held;
	};
	source.stopWatching = [session] {
		if (session)
			session->stopWatching();
	};
	source.watchProblem = [session]() -> QString {
		return session && session->watchState() == Session::WatchState::Refused ? session->watchProblem()
		                                                                        : QString{};
	};
	// One read of a struct or array Field, answered value by value: each leaf
	// is found in the reply by the steps WatchLeaves located it with. The
	// leaves are numbered once per admission, on first use.
	const auto numbered = std::make_shared<WatchLeaves>();
	source.readMembers = [session, storage, current, numbered](
	                         quint32 field, std::span<const std::uint32_t> leaves,
	                         WatchlistSource::Completion done) -> client::Submission {
		if (!current())
			return {client::Status::NotAdmitted, {}};
		if (leaves.empty() || leaves.size() > std::size_t(watchlistRowLimit))
			return {client::Status::InvalidArgument, {}};
		auto rows = std::make_shared<std::vector<WatchlistCompletion::Row>>();
		auto plan = std::make_shared<std::vector<WatchLeaves::Leaf>>();
		rows->reserve(leaves.size());
		plan->reserve(leaves.size());
		if (!planLeaves(*storage, *numbered, field, leaves, *rows, *plan))
			return {client::Status::NotAdmitted, {}};
		const WatchSourceSnapshot origin{storage->inspector.session(), storage->schema.fingerprint(), storage->schema.generation()};
		return session->readFieldValue(
		    field, [done = std::move(done), rows = std::move(rows), plan = std::move(plan), origin, storage](
		               const integration::dynamic::DynamicResult& result) noexcept {
			    WatchlistCompletion out;
			    out.source = origin;
			    out.native = watchStatus(result.operation, int(result.valueStatus));
			    out.completed = replyStamp(storage.get());
			    out.status = result.operation.status;
			    if (result.operation.succeeded() && !result.hasValue())
				    out.status = client::Status::CodecError;
			    out.members = std::move(*rows);
			    out.count = int(out.members.size());
			    const auto refused = refusedText(result.operation);
			    for (std::size_t i = 0; i < out.members.size(); ++i) {
				    auto& row = out.members[i];
				    row.itemStatus = result.operation.endpointStatus;
				    row.valueStatus = qint32(result.valueStatus);
				    if (!result.hasValue()) {
					    row.status = refused;
					    continue;
				    }
				    if (!fillLeaf(row, result.value, (*plan)[i])) {
					    row.status = QStringLiteral("Bad reply");
					    out.status = client::Status::CodecError;
				    }
			    }
			    *done = std::move(out);
		    },
		    readMs(*session));
	};
	// Several struct or array Fields in one Batch of FieldReads where the
	// device has Batch: one exchange, each Field answered as its own member
	// read would be, with its own outcome. A Batch of reads changes nothing on
	// the device and is never retried.
	source.batchCapability = [session, current]() -> std::optional<WatchlistSource::Limits> {
		const auto capability = current() ? session->batchCapability() : std::nullopt;
		if (!capability)
			return {};
		return WatchlistSource::Limits{capability->itemLimit, capability->requestLimit, capability->replyLimit};
	};
	source.valueBytes = [storage, current](quint32 id) -> std::optional<unsigned> {
		if (!current())
			return {};
		const auto binding = storage->inspector.bindField(id);
		const auto* type = binding ? storage->schema.type(binding.endpoint.responseType()) : nullptr;
		if (!type || (type->kind != TypeKind::Struct && type->kind != TypeKind::Array) || type->wireBytes == 0 ||
		    type->wireBytes > workbenchSnapshotBytes)
			return {};
		return type->wireBytes;
	};
	source.readBatch = [session, storage, current, numbered](std::span<const WatchlistSource::BatchField> fields,
	                                                         WatchlistSource::Completion done) -> client::Submission {
		if (!current())
			return {client::Status::NotAdmitted, {}};
		if (fields.size() < 2 || fields.size() > 32)
			return {client::Status::InvalidArgument, {}};
		auto rows = std::make_shared<std::vector<WatchlistCompletion::Row>>();
		auto plan = std::make_shared<std::vector<WatchLeaves::Leaf>>();
		auto parts = std::make_shared<std::vector<WatchlistCompletion::Part>>();
		std::array<Session::BatchRequest, 32> requests{};
		for (std::size_t i = 0; i < fields.size(); ++i) {
			WatchlistCompletion::Part part;
			part.field = fields[i].field;
			part.first = int(rows->size());
			if (!planLeaves(*storage, *numbered, fields[i].field, fields[i].leaves, *rows, *plan))
				return {client::Status::NotAdmitted, {}};
			part.count = int(rows->size()) - part.first;
			parts->push_back(part);
			requests[i] = {client::Operation::FieldRead, fields[i].field, {}};
		}
		const WatchSourceSnapshot origin{storage->inspector.session(), storage->schema.fingerprint(), storage->schema.generation()};
		return session->batch(
		    std::span{requests}.first(fields.size()),
		    [done = std::move(done), rows = std::move(rows), plan = std::move(plan), parts = std::move(parts),
		     origin, storage](const bt::BatchResult& result) noexcept {
			    WatchlistCompletion out;
			    out.source = origin;
			    out.native = watchStatus(result.operation, int(result.valueStatus));
			    out.completed = replyStamp(storage.get());
			    out.status = result.operation.status;
			    out.members = std::move(*rows);
			    out.count = int(out.members.size());
			    out.parts = std::move(*parts);
			    if (out.status == client::Status::Ok && (!result.operation.succeeded() || result.count != out.parts.size()))
				    out.status = client::Status::CodecError;
			    for (std::size_t i = 0; out.status == client::Status::Ok && i < out.parts.size(); ++i) {
				    const auto& item = result.items[i];
				    auto& part = out.parts[i];
				    part.native = watchStatus(item.operation, int(item.valueStatus));
				    part.status = item.operation.status;
				    if (item.id != part.field) {
					    out.status = client::Status::CodecError;
					    break;
				    }
				    if (item.operation.succeeded() && !item.hasValue()) {
					    // Read, yet no value to show: the reply does not match the schema.
					    part.status = client::Status::CodecError;
					    out.status = client::Status::CodecError;
					    break;
				    }
				    const auto refused = refusedText(item.operation);
				    for (int r = part.first; r < part.first + part.count; ++r) {
					    auto& row = out.members[std::size_t(r)];
					    row.itemStatus = item.operation.endpointStatus;
					    row.valueStatus = qint32(item.valueStatus);
					    if (!item.hasValue()) {
						    row.status = refused;
						    continue;
					    }
					    if (!fillLeaf(row, item.value, (*plan)[std::size_t(r)])) {
						    row.status = QStringLiteral("Bad reply");
						    part.status = client::Status::CodecError;
						    out.status = client::Status::CodecError;
					    }
				    }
			    }
			    *done = std::move(out);
		    },
		    readMs(*session));
	};
	source.readField = [session, storage, current](quint32 id,
	                                      WatchlistSource::Completion done) -> client::Submission {
		if (!current())
			return {client::Status::NotAdmitted, {}};
		const auto type = fieldType(*storage, id);
		if (!type.valid()) return {client::Status::NotAdmitted, {}};
		const WatchSourceSnapshot origin{storage->inspector.session(), storage->schema.fingerprint(), storage->schema.generation()};
		return session->readFieldValue(
		    id, [id, type, origin, storage, done = std::move(done)](
		            const integration::dynamic::DynamicResult& result) noexcept {
			    WatchlistCompletion out;
			    out.source = origin;
			    out.native = watchStatus(result.operation, int(result.valueStatus));
			    out.completed = replyStamp(storage.get());
			    out.rows[0].value.type = type;
			    out.rows[0].itemStatus = result.operation.endpointStatus;
			    out.rows[0].valueStatus = qint32(result.valueStatus);
			    out.status = result.operation.status;
			    out.count = 1;
			    out.rows[0].id = id;
			    out.rows[0].status = result.hasValue() ? QStringLiteral("Ok") : refusedText(result.operation);
			    if (result.operation.succeeded() && !result.hasValue())
				    out.status = client::Status::CodecError;
			    if (result.hasValue()) {
				    copyWatchValue(out.rows[0].value, result.value);
				    out.rows[0].text = WatchlistModel::formatValue(result.value);
				    out.rows[0].sample = WatchlistModel::sampleOf(result.value);
			    }
			    *done = std::move(out);
		    },
		    readMs(*session));
	};
	source.readMany = placed(std::move(source.readMany), place);
	source.readField = placed(std::move(source.readField), place);
	source.readMembers = placed(std::move(source.readMembers), place);
	source.readBatch = placed(std::move(source.readBatch), place);
	return source;
}

client::Submission writeField(integration::qt::ConnectionSession* session, quint32 field, const QByteArray& value,
                              ReadingHost::Written done)
{
	namespace wb = integration::workbench;
	const auto owner = session && session->ready() ? session->storage() : nullptr;
	if (!owner)
		return {client::Status::NotAdmitted, {}};
	const auto binding = wb::bindOperation(owner->inspector, client::Operation::FieldWrite, field);
	if (!binding)
		return {binding.status, {}};
	const auto submitted = wb::submitOperation(
	    owner->inspector, binding.endpoint,
	    client::Input{reinterpret_cast<const std::byte*>(value.constData()), std::size_t(value.size())},
	    [owner, done = std::move(done)](const integration::dynamic::DynamicResult& result) noexcept {
		    const auto& operation = result.operation;
		    done(operation.status, operation.dispatch, operation.endpointStatus);
	    });
	// Past the session, which runs only when it has work.
	if (submitted)
		session->wake();
	return submitted;
}

} // namespace telemetry::ux
