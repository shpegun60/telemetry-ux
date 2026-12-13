// One session-owned view registry with automatic retirement and rebinding. MIT.
#include "QtConnectionBinding.hpp"
#include "StatusWords.hpp"
#include "DynamicWatchlist.hpp"
#include "DynamicBatch.hpp"
#include "EndpointPreviews.hpp"
#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QThread>
#include <algorithm>
#include <memory>
#include <vector>

namespace telemetry::ux {
namespace {
QString batchValueStatus(integration::batch::ValueStatus value)
{
	using Status = integration::batch::ValueStatus;
	switch (value) {
		case Status::Ok:
			return QStringLiteral("Ok");
		case Status::Stale:
			return QStringLiteral("Stale");
		case Status::NoValue:
			return QStringLiteral("NoValue");
		case Status::InvalidPayload:
			return QStringLiteral("InvalidPayload");
		case Status::TypeMismatch:
			return QStringLiteral("TypeMismatch");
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
		return !session || session->busy();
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

// A scalar or enum type as the Watchlist carries its value; invalid otherwise.
WatchValueType watchType(const runtime::RuntimeSchema& schema, TypeId id)
{
	const auto* type = schema.type(id);
	if (!type || (type->kind != TypeKind::Scalar && type->kind != TypeKind::Enum) ||
	    type->wireBytes == 0 || type->wireBytes > 8) return {};
	const auto* scalar = type->kind == TypeKind::Enum ? schema.type(type->relatedTypeId) : type;
	if (!scalar || scalar->kind != TypeKind::Scalar) return {};
	WatchScalar code = WatchScalar::Unknown;
	switch (scalar->scalarCode) {
		case ScalarCode::Bool: code = WatchScalar::Boolean; break;
		case ScalarCode::U8: code = WatchScalar::U8; break;
		case ScalarCode::S8: code = WatchScalar::S8; break;
		case ScalarCode::U16: code = WatchScalar::U16; break;
		case ScalarCode::S16: code = WatchScalar::S16; break;
		case ScalarCode::U32: code = WatchScalar::U32; break;
		case ScalarCode::S32: code = WatchScalar::S32; break;
		case ScalarCode::U64: code = WatchScalar::U64; break;
		case ScalarCode::S64: code = WatchScalar::S64; break;
		case ScalarCode::F32: code = WatchScalar::F32; break;
		case ScalarCode::F64: code = WatchScalar::F64; break;
	}
	WatchValueType result{type->id, code, quint8(type->wireBytes), type->kind == TypeKind::Enum};
	return result.valid() ? result : WatchValueType{};
}
// A whole Field's value type: the type its read answers with.
WatchValueType watchType(const integration::qt::ConnectionStorage& storage, quint32 id)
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
		return !session || session->busy();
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
			(*frozen)[i].value.type = watchType(*storage, ids[i]);
			if (!(*frozen)[i].value.type.valid()) return {client::Status::NotAdmitted, {}};
		}
		const WatchSourceSnapshot origin{storage->inspector.session(), storage->schema.fingerprint(), storage->schema.generation()};
		return session->readMany(
		    ids, [done = std::move(done), frozen = std::move(frozen), origin, at = storage.get()](
		             const rm::ReadManyResult& result) noexcept {
			    WatchlistCompletion out;
			    out.rows = *frozen;
			    out.source = origin;
			    out.native = watchStatus(result.operation, int(result.valueStatus));
			    out.completed = replyStamp(at);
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
		    });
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
			const auto type = watchType(*storage, id);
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
					    const auto type = watchType(*storage, item.id);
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
		    field, [done = std::move(done), rows = std::move(rows), plan = std::move(plan), origin, at = storage.get()](
		               const integration::dynamic::DynamicResult& result) noexcept {
			    WatchlistCompletion out;
			    out.source = origin;
			    out.native = watchStatus(result.operation, int(result.valueStatus));
			    out.completed = replyStamp(at);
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
		    });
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
		     origin, at = storage.get()](const bt::BatchResult& result) noexcept {
			    WatchlistCompletion out;
			    out.source = origin;
			    out.native = watchStatus(result.operation, int(result.valueStatus));
			    out.completed = replyStamp(at);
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
		    });
	};
	source.readField = [session, storage, current](quint32 id,
	                                      WatchlistSource::Completion done) -> client::Submission {
		if (!current())
			return {client::Status::NotAdmitted, {}};
		const auto type = watchType(*storage, id);
		if (!type.valid()) return {client::Status::NotAdmitted, {}};
		const WatchSourceSnapshot origin{storage->inspector.session(), storage->schema.fingerprint(), storage->schema.generation()};
		return session->readFieldValue(
		    id, [id, type, origin, at = storage.get(), done = std::move(done)](
		            const integration::dynamic::DynamicResult& result) noexcept {
			    WatchlistCompletion out;
			    out.source = origin;
			    out.native = watchStatus(result.operation, int(result.valueStatus));
			    out.completed = replyStamp(at);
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
		    });
	};
	return source;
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
	std::vector<QPointer<QtConnectionBinding>> adapters;
	bool allowed = false, publishing = false, previewQueued = false;
	EndpointPreviews previews{this};
	QHash<DynamicConfiguratorProvider*, QPair<int, bool>> watchRevisions;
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
		const auto liveProviders = providers;
		const QPointer<ConnectionViews> alive(this);
		for (const auto& provider : liveProviders) {
			if (provider)
				provider->setBinding(nullptr);
			if (!alive)
				return;
		}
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
		const auto first = watchers.empty() ? 0 : turn++ % watchers.size();
		for (std::size_t k = 0; k < watchers.size(); ++k) {
			const auto& provider = watchers[(first + k) % watchers.size()];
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
		QHash<DynamicConfiguratorProvider*, QPair<int, bool>> revisions;
		for (const auto& provider : providers)
			if (provider) revisions.insert(provider.data(), {provider->watchRevision(), provider->watchActive()});
		if (revisions != watchRevisions) {
			watched.clear();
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
			if (!registry || !target || !valid() || target->busy()) return true;
			for (const auto& provider : registry->providers)
				if (provider && (provider->busy() || provider->watchPending() ||
				    provider->batchPending() || provider->watchWriting())) return true;
			return false;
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
				if (provider) provider->setBinding(current.get());
				if (provider)
					provider->setWatchSource(watchSource(session));
				if (provider)
					provider->setBatchSource(batchSource(session));
			}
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
	if (!overlay.replace(json, presentationError_)) {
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

QString QtConnectionBinding::presentationError() const
{
	return presentationError_;
}

bool QtConnectionBinding::connected() const
{
	return session_ && session_->ready();
}

QString QtConnectionBinding::lastError() const
{
	return session_ ? session_->lastError() : QStringLiteral("Connection is closed");
}

bool QtConnectionBinding::mutationsAllowed() const
{
	const auto* registry = dynamic_cast<const ConnectionViews*>(views_.data());
	return connected() && registry && registry->allowed;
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
} // namespace telemetry::ux
