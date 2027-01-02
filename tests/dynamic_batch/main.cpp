// Deterministic presentation fixture. It does not claim native execution. MIT.
#include <Telemetry/UX/DynamicBatch.hpp>
#include <Telemetry/UX/RequestArguments.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include "../support/DynamicFixture.hpp"
#include "../support/UndoKinds.hpp"
#include <QtTest/QAbstractItemModelTester>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <utility>

namespace ux = telemetry::ux;
namespace cl = telemetry::client;
namespace f = dynamic_qml_fixture;

namespace {
struct Peer {
	bool current = true, busy = false, supported = true, permitted = true, blocked = false;
	bool otherBusy = false; // another panel's request (a polling Watchlist) in the session
	cl::Status refusal = cl::Status::Ok;
	quint32 session = 17;
	unsigned payloadBytes = 8;
	ux::BatchSource::Limits limits{32, 4096, 65536};
	std::shared_ptr<f::Backing> storage = std::make_shared<f::Backing>();
	ux::BatchSource::Completion completion;
	std::vector<ux::BatchRow> submitted;
	unsigned calls = 0, notifications = 0, finishes = 0;
	// Whether the next reply, though Ok, checks no item.
	bool unchecked = false;
	// The item of the next reply the device refuses, by its place in the transfer; -1 none.
	int refuseAt = -1;
	// And these as well.
	std::vector<int> refuseAlso;
	// With what: the endpoint's code, or the router's.
	int refuseCode = 1, refuseDispatch = 0;

	ux::BatchSource source()
	{
		ux::BatchSource source;
		source.storage = storage;
		source.current = [this] {
			return current;
		};
		source.busy = [this] {
			return busy || otherBusy;
		};
		source.session = [this] {
			return session;
		};
		source.schema = [this] {
			return storage->schema;
		};
		source.capability = [this]() -> std::optional<ux::BatchSource::Limits> {
			return supported ? std::optional{limits} : std::nullopt;
		};
		source.submit = [this](std::span<const ux::BatchSource::Request> requests,
		                       ux::BatchSource::Completion done) {
			++calls;
			CHECK(current && !busy && !completion && !requests.empty());
			if (refusal != cl::Status::Ok)
				return cl::Submission{refusal, {}};
			submitted.clear();
			for (const auto& request : requests) {
				ux::BatchRow row;
				row.id = request.id;
				row.operation = request.operation;
				row.request = QByteArray(reinterpret_cast<const char*>(request.payload.data()),
				                         qsizetype(request.payload.size()));
				submitted.push_back(std::move(row));
			}
			completion = std::move(done);
			busy = true;
			return cl::Submission{cl::Status::Ok, {}};
		};
		return source;
	}

	void attach(ux::DynamicBatch& batch)
	{
		batch.setNotify(
		    [this] {
			    ++notifications;
		    },
		    [this] {
			    return blocked;
		    },
		    [this] {
			    return permitted;
		    },
		    [this] {
			    ++finishes;
		    });
		batch.setSource(source());
	}

	void finish(cl::Status status = cl::Status::Ok, bool values = true)
	{
		CHECK(completion && busy);
		ux::BatchCompletion result;
		result.status = status;
		result.succeeded = status == cl::Status::Ok;
		result.valueStatus = values ? QStringLiteral("Ok") : QStringLiteral("InvalidPayload");
		result.count = result.succeeded && !unchecked ? int(submitted.size()) : 0;
		for (int i = 0; i < result.count; ++i) {
			auto& row = result.rows[std::size_t(i)];
			const auto& input = submitted[std::size_t(i)];
			row.id = input.id;
			row.operation = input.operation;
			const bool accepted = input.operation == cl::Operation::Command;
			row.result = {{QStringLiteral("status"), unsigned(cl::Status::Ok)},
			              {QStringLiteral("dispatch"), 0},
			              {QStringLiteral("endpointStatus"), accepted ? 1 : 0},
			              {QStringLiteral("succeeded"), true},
			              {QStringLiteral("accepted"), accepted},
			              {QStringLiteral("executed"), false},
			              {QStringLiteral("session"), session},
			              {QStringLiteral("valueStatus"),
			               values ? QStringLiteral("Ok") : QStringLiteral("InvalidPayload")}};
			row.hasValue = values && input.operation == cl::Operation::FieldRead;
			if (row.hasValue)
				row.payload = QByteArray(payloadBytes, payloadBytes == 8 ? char(0xff) : char(0));
			// The device refuses this one item and goes on with the others.
			if (i == refuseAt || std::find(refuseAlso.begin(), refuseAlso.end(), i) != refuseAlso.end()) {
				row.result[QStringLiteral("succeeded")] = false;
				row.result[QStringLiteral("accepted")] = false;
				row.result[QStringLiteral("dispatch")] = refuseDispatch;
				row.result[QStringLiteral("endpointStatus")] = refuseDispatch ? 0 : refuseCode;
				row.hasValue = false;
				row.payload.clear();
			}
		}
		auto done = std::exchange(completion, {});
		busy = false;
		*done = std::move(result);
	}
};

ux::BatchRow readRow(Peer& peer, quint32 id = 1)
{
	const auto endpoint = peer.storage->owner.bindField(id);
	CHECK(endpoint);
	ux::BatchRow row;
	row.operation = cl::Operation::FieldRead;
	row.id = id;
	row.session = peer.session;
	row.name = QStringLiteral("device/Serial");
	row.responseType = endpoint.endpoint.responseType();
	row.responseBytes = endpoint.endpoint.responseBytes();
	return row;
}

QVariant role(ux::DynamicBatch& batch, int row, int role)
{
	return batch.model()->data(batch.model()->index(row, 0), role);
}

void orderedOwnedResults()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	QAbstractItemModelTester tester(batch.model(),
	                                QAbstractItemModelTester::FailureReportingMode::Fatal);
	auto row = readRow(peer);
	CHECK(batch.supported() && batch.add(row) && batch.add(row));
	row.operation = cl::Operation::Command;
	row.responseBytes = 0;
	row.responseType = 0;
	char draft[] = "abc";
	row.request = QByteArray::fromRawData(draft, 3);
	CHECK(batch.add(row));
	draft[0] = 'z';
	CHECK(batch.move(2, -1) && batch.move(1, 1));
	CHECK(!batch.move(0, -1) && !batch.move(0, 2) && !batch.remove(9));
	CHECK(batch.count() == 3 && peer.calls == 0);
	CHECK(batch.canExecute() && batch.execute());
	CHECK(peer.calls == 1 && peer.submitted[2].request == QByteArray("abc"));
	// The status line in words (BA-4c).
	CHECK(batch.status() == QStringLiteral("Sending 3 items in one request…") && !batch.attention());
	CHECK(peer.submitted[0].id == peer.submitted[1].id);
	CHECK(batch.pending() && !batch.add(row) && !batch.remove(0) && !batch.move(1, -1) &&
	      !batch.clear() && !batch.select(0));
	// The results are told of the rows they are in: no view makes its rows again.
	QSignalSpy resets(batch.model(), &QAbstractItemModel::modelReset), changes(batch.model(), &QAbstractItemModel::dataChanged);
	const auto before = peer.notifications;
	peer.finish();
	CHECK(batch.pending() && resets.count() == 0 && changes.count() == 0 && peer.notifications == before &&
	      peer.finishes == 0);
	batch.poll();
	CHECK(!batch.pending() && peer.finishes == 1 && resets.count() == 0 && changes.count() >= 1);
	// "Executed 14:02:11 · 3 of 3 done", or the first item not done and why.
	CHECK(batch.status().startsWith(QStringLiteral("Executed ")) && batch.status().contains(QStringLiteral(" of 3 done")) &&
	      batch.attention() == !batch.status().endsWith(QStringLiteral(" \u00b7 3 of 3 done")));
	CHECK(!batch.status().contains(QStringLiteral("Executed at")) && !batch.status().endsWith(QLatin1Char('.')));
	// The Outcome column in words: a read "Read", an accepted Command
	// "Accepted, not confirmed".
	CHECK(role(batch, 0, ux::BatchListModel::OutcomeRole).toString() == QStringLiteral("Read"));
	CHECK(role(batch, 2, ux::BatchListModel::OutcomeRole).toString() == QStringLiteral("Accepted, not confirmed"));
	CHECK(role(batch, 2, ux::BatchListModel::StatusRole)
	          .toString()
	          .contains(QStringLiteral("Accepted")));
	CHECK(!role(batch, 2, ux::BatchListModel::ResultRole)
	           .toMap()
	           .value(QStringLiteral("executed"))
	           .toBool());
	// A read's value is the item's values (BA-4a); it has no response.
	CHECK(batch.select(0) && batch.values()->rowCount() == 1 && batch.responses()->rowCount() == 0);
	CHECK(batch.values()
	          ->data(batch.values()->index(0, 0), ux::ValueModel::ValueRole)
	          .toString() == QStringLiteral("18446744073709551615"));
	CHECK(!batch.values()
	           ->data(batch.values()->index(0, 0), ux::ValueModel::EditableRole)
	           .toBool());
	const auto facts = role(batch, 2, ux::BatchListModel::ResultRole).toMap();
	peer.refusal = cl::Status::QueueFull;
	CHECK(!batch.execute() && !batch.pending() && batch.count() == 3);
	CHECK(role(batch, 2, ux::BatchListModel::ResultRole).toMap() == facts);
	CHECK(role(batch, 0, ux::BatchListModel::HasValueRole).toBool());
	CHECK(batch.status() == QStringLiteral("The device was busy and ran nothing. Execute the Batch again in a moment.") &&
	      batch.attention());
	peer.refusal = cl::Status::Ok;
	peer.permitted = false;
	CHECK(!batch.canExecute() && !batch.execute() && peer.calls == 2);
	CHECK(batch.remove(2) && batch.canExecute()); // A read-only Batch needs no mutation permission.
	CHECK(batch.execute());
	peer.finish(cl::Status::Ok, false);
	batch.poll();
	CHECK(!role(batch, 0, ux::BatchListModel::HasValueRole).toBool());
	CHECK(!role(batch, 0, ux::BatchListModel::ResultRole).toMap().isEmpty());
	CHECK(batch.values()->rowCount() == 0);
}

void boundedAdmissionAndHistory()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	const auto row = readRow(peer);
	peer.limits = {32, 18, 42}; // Exactly two repeated U64 reads in one transfer.
	CHECK(batch.add(row) && batch.add(row) && batch.add(row) && batch.count() == 3 &&
	      batch.transfers().size() == 2 && peer.calls == 0); // A third opens a second transfer (BA-5).
	CHECK(batch.clear());
	peer.limits = {32, 4096, 65536};
	// The Batch holds 1,024 items at most, in transfers of 32.
	CHECK(batch.add(std::vector<ux::BatchRow>(1024, row)) && batch.count() == 1024 && !batch.add(row) &&
	      batch.refusal({&row, 1}) == ux::DynamicBatch::Refusal::Items && batch.transfers().size() == 32);
	// A full Batch takes no copy either (BA-7).
	CHECK(batch.duplicateRefusal(0) == ux::DynamicBatch::Refusal::Items && !batch.duplicate(0) && batch.count() == 1024);
	CHECK(batch.clear());
	for (unsigned i = 0; i < 32; ++i)
		CHECK(batch.add(row));
	CHECK(batch.count() == 32 && batch.transfers().size() == 1);
	CHECK(batch.execute());
	peer.current = false;
	batch.retire();
	CHECK(batch.pending() && !batch.supported() && !batch.clear());
	peer.finish(cl::Status::OutcomeUnknown);
	batch.poll();
	CHECK(!batch.pending() &&
	      batch.status() == QStringLiteral("The reply was lost: items 1-32 have an unknown result.") &&
	      batch.attention() && peer.calls == 1);
	CHECK(role(batch, 0, ux::BatchListModel::StatusRole).toString() == QStringLiteral("Unknown"));
	for (int i = 0; i < batch.count(); ++i) {
		CHECK(role(batch, i, ux::BatchListModel::ResultRole).toMap().isEmpty());
		CHECK(role(batch, i, ux::BatchListModel::HistoricalRole).toBool());
		CHECK(!role(batch, i, ux::BatchListModel::HasValueRole).toBool());
	}
	peer.current = true;
	peer.session = 18;
	batch.setSource(peer.source());
	CHECK(!batch.canExecute() && !batch.execute() &&
	      peer.calls == 1); // Never replay previous-session drafts.
	CHECK(batch.clear() && batch.count() == 0);
	CHECK(batch.add(readRow(peer)));
	CHECK(batch.execute());
	peer.finish();
	peer.current = false;
	batch.retire();
	batch.poll();
	CHECK(!role(batch, 0, ux::BatchListModel::HasValueRole).toBool());
	CHECK(role(batch, 0, ux::BatchListModel::ResultRole)
	          .toMap()
	          .value(QStringLiteral("succeeded"))
	          .toBool());
	// What it read is on show as last read.
	CHECK(batch.values()->rowCount() == 1 && batch.values()->property("stale").toBool());
}

void reentrantDetach()
{
	Peer peer;
	auto batch = std::make_unique<ux::DynamicBatch>();
	peer.attach(*batch);
	CHECK(batch->add(readRow(peer)));
	CHECK(batch->execute());
	peer.finish();
	QObject context;
	QObject::connect(batch->model(), &QAbstractItemModel::dataChanged, &context, [&] {
		batch.reset();
	});
	batch->poll(); // The current call retains its models until the notification returns.
	CHECK(!batch);
	CHECK(peer.finishes == 1);
	ux::DynamicBatch detached;
	peer.attach(detached);
	CHECK(detached.add(readRow(peer)));
	CHECK(detached.execute());
	detached.retire();
	peer.finish();
	detached.poll();
	CHECK(!role(detached, 0, ux::BatchListModel::HasValueRole).toBool());
}

void reentrantInvalidation()
{
	for (bool retire : {false, true}) {
		Peer peer;
		ux::DynamicBatch batch;
		peer.attach(batch);
		CHECK(batch.add(readRow(peer)) && batch.execute());
		peer.finish();
		batch.poll();
		CHECK(role(batch, 0, ux::BatchListModel::HasValueRole).toBool());
		QObject context;
		bool invalidated = false;
		QObject::connect(batch.values(), &QAbstractItemModel::modelAboutToBeReset, &context,
		                 [&] {
			                 if (!std::exchange(invalidated, true)) {
				                 if (retire)
					                 batch.retire();
				                 else
					                 batch.invalidateValues();
			                 }
		                 });
		CHECK(batch.select(0));
		// The connection's end leaves the value on show as last read; a change
		// of the data keeps it, old.
		CHECK(invalidated && role(batch, 0, ux::BatchListModel::HasValueRole).toBool() == !retire);
		CHECK(role(batch, 0, ux::BatchListModel::OldRole).toBool() == !retire);
		CHECK(batch.values()->rowCount() == 1 && batch.values()->property("stale").toBool());
		CHECK(role(batch, 0, ux::BatchListModel::HistoricalRole).toBool() == retire);
		CHECK(!role(batch, 0, ux::BatchListModel::ResultRole).toMap().isEmpty());
	}
}

void externalModelInvalidation()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	const auto row = readRow(peer, 0);
	peer.payloadBytes = row.responseBytes;
	CHECK(batch.add(row) && batch.execute());
	peer.finish();
	batch.poll();
	auto* values = batch.values();
	const auto root = values->index(0, 0);
	CHECK(root.isValid() && values->canFetchMore(root));
	QObject context;
	bool invalidated = false;
	QObject::connect(values, &QAbstractItemModel::rowsAboutToBeInserted, &context, [&] {
		if (!std::exchange(invalidated, true))
			batch.invalidateValues();
		CHECK(!role(batch, 0, ux::BatchListModel::HasValueRole).toBool());
	});
	values->fetchMore(root);
	f::events();
	// Deferred, then the value is kept and old.
	CHECK(invalidated && values->rowCount() > 0 && values->property("stale").toBool());
	CHECK(role(batch, 0, ux::BatchListModel::HasValueRole).toBool() && role(batch, 0, ux::BatchListModel::OldRole).toBool());
	CHECK(!role(batch, 0, ux::BatchListModel::ResultRole).toMap().isEmpty());
}
} // namespace

// A request of another panel in the session (a continuous Watchlist keeps one
// almost always) blocks neither editing the Batch nor running it: the session's
// FIFO orders them.
void busySessionKeepsBatch()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	peer.otherBusy = true;
	auto row = readRow(peer);
	CHECK(batch.add(row) && batch.add(row) && batch.move(1, -1) && batch.remove(1));
	CHECK(batch.canExecute() && batch.execute() && peer.calls == 1);
	peer.finish();
	batch.poll();
	CHECK(!batch.pending());
}

// Several rows at once (BA-1): all in one publication or none, and why not.
void severalRows()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	const auto row = readRow(peer);
	QSignalSpy resets(batch.model(), &QAbstractItemModel::modelReset), inserts(batch.model(), &QAbstractItemModel::rowsInserted);
	CHECK(batch.refusal(std::vector<ux::BatchRow>{row, row}) == ux::DynamicBatch::Refusal::None);
	CHECK(batch.add(std::vector<ux::BatchRow>{row, row}) && batch.count() == 2 && batch.selection() == 1);
	CHECK(resets.count() == 0 && inserts.count() == 1 && inserts[0][1].toInt() == 0 && inserts[0][2].toInt() == 1);  // one change for both
	// Two repeated U64 reads fit one transfer; a third opens another (BA-5),
	// where its request would pass the device's bytes.
	peer.limits = {32, 18, 42};
	CHECK(batch.refusal({&row, 1}) == ux::DynamicBatch::Refusal::None && batch.add(std::vector<ux::BatchRow>{row}) &&
	      batch.count() == 3 && batch.transfers().size() == 2 &&
	      batch.transfers()[0].end == ux::BatchTransfer::End::Request);
	// One read alone passes the request bytes: no transfer takes it.
	peer.limits = {32, 9, 42};
	CHECK(batch.refusal({&row, 1}) == ux::DynamicBatch::Refusal::Bytes && !batch.canAdd(row) && !batch.canExecute());
	CHECK(batch.clear());
	peer.limits = {2, 4096, 65536};
	const std::vector<ux::BatchRow> three{row, row, row};
	CHECK(batch.refusal(three) == ux::DynamicBatch::Refusal::None && batch.add(three) && batch.count() == 3 &&
	      batch.itemLimit() == ux::DynamicBatch::mostItems && batch.transferLimits()->items == 2 &&
	      batch.transfers().size() == 2 && batch.transfers()[0].end == ux::BatchTransfer::End::Items);
	CHECK(batch.refusal(std::vector<ux::BatchRow>(1022, row)) == ux::DynamicBatch::Refusal::Items &&
	      batch.refusal(std::vector<ux::BatchRow>(1021, row)) == ux::DynamicBatch::Refusal::None);
	CHECK(batch.clear());
	auto stranger = row;
	stranger.session = peer.session + 1;
	const std::vector<ux::BatchRow> mixed{row, stranger};
	CHECK(batch.refusal(mixed) == ux::DynamicBatch::Refusal::Session);
	CHECK(batch.add(std::vector<ux::BatchRow>{row}) && batch.execute());
	CHECK(batch.refusal({&row, 1}) == ux::DynamicBatch::Refusal::Busy && !batch.add(std::vector<ux::BatchRow>{row}));
	peer.finish();
	batch.poll();
	CHECK(batch.refusal({}) == ux::DynamicBatch::Refusal::None && !batch.add(std::vector<ux::BatchRow>{}));
	// Items of an earlier connection: nothing joins them until they are cleared.
	peer.session += 1;
	batch.setSource(peer.source());
	const auto fresh = readRow(peer);
	CHECK(batch.count() == 1 && batch.refusal({&fresh, 1}) == ux::DynamicBatch::Refusal::Previous && !batch.canAdd(fresh));
	CHECK(batch.clear() && batch.canAdd(fresh));
}

// A Command's or Service's request as its arguments, for the "+" row's
// right column. Config stands in for a request with many kinds of value;
// Inspect's Request has one. The typed values (BA-2) are gone: values are set
// on the item (BA-4b).
void requestArguments()
{
	namespace ra = ux::request_arguments;
	f::Backing backing;
	const auto& schema = backing.schema;
	const auto* config = schema.findField("device.Config");
	const auto* inspect = schema.findService("device.Inspect");
	CHECK(config && inspect);
	// The inputs, in order, with their types and choices.
	const auto inputs = ra::arguments(schema, config->typeId);
	CHECK(inputs.size() == 7 && inputs[0].name == "serial" && inputs[0].typeText == "u64" && inputs[0].scalar);
	CHECK(inputs[5].name == "mode" && inputs[5].typeText == "enum" && inputs[5].choices == QStringList({"Reverse", "Forward"}) &&
	      inputs[5].codes == QList<qint64>({-7, 12}));
	CHECK(inputs[6].name == "samples" && !inputs[6].scalar && inputs[6].typeText == "u16[300]");
	CHECK(ra::signatureText(schema, inspect->typeId) == "(multiplier: u32)");
	CHECK(ra::signatureText(schema, config->typeId) == "(serial: u64, offset: i64, gain: f32, precise: f64, …)");
	CHECK(ra::valueType(schema, inputs[5].type).enumeration && !ra::valueType(schema, inputs[6].type).valid());
	// A request that takes no input has no arguments.
	const auto* ping = schema.findService("device.Ping");
	CHECK(ping && ra::signatureText(schema, ping->typeId) == "()");
}

// The Batch's steps (UR-1): add, remove, move and Clear held to UndoKinds'
// property - done, undone and redone the same, across a disconnect and a
// device with another session - rows by uid with their places; rows put
// back with no device, or after a reconnect, come back historical; moves of
// one item within two seconds are one step; Execute is never a step, and a
// step waits while a Batch is in flight.
// A Service item of device.Inspect, its request at its initial values.
ux::BatchRow serviceRow(Peer& peer, const std::string& name = "Inspect")
{
	const auto* service = peer.storage->schema.findService("device." + name);
	CHECK(service);
	const auto bound = peer.storage->owner.bindService(service->id);
	CHECK(bound);
	ux::BatchRow row;
	row.operation = cl::Operation::Service;
	row.id = service->id;
	row.session = peer.session;
	row.name = QStringLiteral("device/") + QString::fromStdString(name);
	row.requestType = bound.endpoint.requestType();
	row.responseType = bound.endpoint.responseType();
	row.responseBytes = bound.endpoint.responseBytes();
	row.request = QByteArray(qsizetype(bound.endpoint.requestBytes()), '\0');
	return row;
}

// The selected item's value of that name, its values loaded.
QModelIndex itemValue(ux::DynamicBatch& batch, const QString& name)
{
	auto* values = batch.values();
	const auto root = values->index(0, 0);
	if (values->canFetchMore(root))
		values->fetchMore(root);
	for (int at = 0; at < values->rowCount(root); ++at) {
		const auto index = values->index(at, 0, root);
		if (values->data(index, ux::ValueModel::NameRole).toString() == name)
			return index;
	}
	return {};
}

// A value typed and then typed back to what it was when its cell was entered
// leaves no step; a real change stays one step, and the next cell visit that
// ends where it began adds none either.
void itemValueBackToStart()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	ux::UndoHistory history;
	qint64 now = 0;
	history.setClock([&now] { return now; });
	batch.setHistory(&history);
	CHECK(batch.add(serviceRow(peer)));
	const auto multiplier = itemValue(batch, QStringLiteral("multiplier"));
	CHECK(multiplier.isValid() && batch.canEdit());
	const auto base = history.count();
	CHECK(batch.setScalarText(multiplier, QStringLiteral("7")) && history.count() == base + 1);
	CHECK(batch.setScalarText(multiplier, QStringLiteral("0")) && history.count() == base);
	batch.closeValue();
	CHECK(history.count() == base);
	CHECK(batch.setScalarText(multiplier, QStringLiteral("5")) && history.count() == base + 1);
	batch.closeValue();
	// Entered at 5: 9 then 5 again is no step; 9 then 6 is one.
	CHECK(batch.setScalarText(multiplier, QStringLiteral("9")) && history.count() == base + 2);
	CHECK(batch.setScalarText(multiplier, QStringLiteral("5")) && history.count() == base + 1);
	CHECK(batch.setScalarText(multiplier, QStringLiteral("6")) && history.count() == base + 2);
	batch.closeValue();
	CHECK(history.undo() && history.count() == base + 2);
}

// DE-1: a read item's pane shows, before its run, the structure its value
// will take.
void unreadReadItem()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	CHECK(batch.add(readRow(peer)) && batch.select(0));
	const auto* values = qobject_cast<const ux::ValueModel*>(batch.values());
	CHECK(values && values->shape() && values->rowCount() == 1);
}

// BA-4a: the selected item as Details shows it - its request's values,
// edited live into the item as one step per value, the line from its bytes,
// what Execute sent and what changed since, and Read | Write as one step.
void itemValues()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	ux::UndoHistory history;
	qint64 now = 0;
	history.setClock([&now] { return now; });
	batch.setHistory(&history);
	const auto line = [&batch](int row) { return role(batch, row, ux::BatchListModel::LineRole).toString(); };
	// The status line is never empty: what to do with an empty Batch, then
	// that it has not run, naming what acts until a run (DD-2).
	CHECK(batch.status() == QStringLiteral("Add Fields, Commands and Services; Execute Batch sends them in one request, in order."));
	CHECK(batch.add(serviceRow(peer)));
	CHECK(batch.status() == QStringLiteral("Not executed yet · calls 1 Service"));
	// Before its run the item's outcome is "–", and its response shows its
	// whole structure with "–" in every value.
	CHECK(role(batch, 0, ux::BatchListModel::OutcomeRole).toString() == QStringLiteral("\u2013"));
	CHECK(batch.responses()->property("shape").toBool() && batch.responses()->rowCount() == 1);
	{
		auto* responses = batch.responses();
		const auto root = responses->index(0, 0);
		CHECK(responses->rowCount(root) == 7);
		for (int at = 0; at < responses->rowCount(root); ++at) {
			const auto index = responses->index(at, 0, root);
			if (!responses->data(index, ux::ValueModel::AggregateRole).toBool())
				CHECK(responses->data(index, ux::ValueModel::ValueRole).toString() == QStringLiteral("\u2013"));
		}
	}
	// Its unit and range come with the response's type (VL-3); a default or a
	// step of that type is no part of an answer.
	{
		Peer other;
		ux::DynamicBatch scaled;
		other.attach(scaled);
		CHECK(scaled.add(serviceRow(other, "Scale")));
		auto* responses = scaled.responses();
		const auto result = responses->index(0, 0, responses->index(0, 0));
		CHECK(responses->data(result, ux::ValueModel::NameRole).toString() == QStringLiteral("result") &&
		      responses->data(result, ux::ValueModel::UnitRole).toString() == QStringLiteral("V") &&
		      responses->data(result, ux::ValueModel::LimitsHintRole).toString() == QStringLiteral("Range 0 to 6 V") &&
		      responses->data(result, ux::ValueModel::DefaultTextRole).toString().isEmpty());
	}
	// A new item is shown at once, its line made from its bytes.
	CHECK(batch.selection() == 0 && batch.selectedRow() && line(0) == QStringLiteral("multiplier=0"));
	auto multiplier = itemValue(batch, QStringLiteral("multiplier"));
	CHECK(multiplier.isValid() && batch.canEdit() &&
	      batch.values()->data(multiplier, ux::ValueModel::EditableRole).toBool());
	// Live: a value is in the item as it is typed; its keystrokes are one step.
	CHECK(batch.setScalarText(multiplier, QStringLiteral("7")) && line(0) == QStringLiteral("multiplier=7"));
	CHECK(history.undoText() == QStringLiteral("Set multiplier of item 1"));
	const auto steps = history.count();
	CHECK(batch.setScalarText(multiplier, QStringLiteral("70")) && history.count() == steps);
	CHECK(batch.values()->data(multiplier, ux::ValueModel::EditorTextRole).toString() == QStringLiteral("70"));
	// Text that is no value leaves the item as it was.
	CHECK(!batch.setScalarText(multiplier, QStringLiteral("abc")) && line(0) == QStringLiteral("multiplier=70"));
	// The cell left, the next change is a step of its own.
	batch.closeValue();
	CHECK(batch.setScalarText(multiplier, QStringLiteral("71")) && history.count() == steps + 1);
	CHECK(history.undo() && line(0) == QStringLiteral("multiplier=70"));
	CHECK(history.undo() && line(0) == QStringLiteral("multiplier=0") && batch.selection() == 0);
	CHECK(history.redo() && line(0) == QStringLiteral("multiplier=70"));
	// Bytes of another shape are refused; the right ones go in whole.
	CHECK(!batch.setRequest(0, QByteArray("\x01", 1)) && line(0) == QStringLiteral("multiplier=70"));
	CHECK(batch.setRequest(0, QByteArray::fromHex("05000000")) && line(0) == QStringLiteral("multiplier=5"));
	// Before a run nothing is "changed since".
	CHECK(!role(batch, 0, ux::BatchListModel::ChangedRole).toBool());
	// Execute sends each item as it stands, and keeps what it sent.
	CHECK(batch.execute() && peer.submitted.size() == 1 && peer.submitted[0].request.toHex() == "05000000");
	CHECK(!batch.canEdit());
	// While it runs the item's tables stay as they were, taking no text.
	CHECK(batch.values()->property("shape").toBool() && batch.responses()->property("shape").toBool());
	multiplier = itemValue(batch, QStringLiteral("multiplier"));
	CHECK(batch.values()->data(multiplier, ux::ValueModel::ValueRole).toString() == QStringLiteral("5"));
	CHECK(!batch.values()->data(multiplier, ux::ValueModel::EditableRole).toBool());
	CHECK(!batch.setScalarText(multiplier, QStringLiteral("6")) && !batch.setRequest(0, QByteArray::fromHex("06000000")));
	peer.finish();
	batch.poll();
	f::events();
	CHECK(!role(batch, 0, ux::BatchListModel::ChangedRole).toBool() &&
	      !role(batch, 0, ux::BatchListModel::AtRole).toString().isEmpty());
	CHECK(role(batch, 0, ux::BatchListModel::OutcomeRole).toString() == QStringLiteral("Done"));
	// This fixture's Service returns no value: its response keeps its
	// structure, "–" in every value.
	CHECK(batch.status().endsWith(QStringLiteral(" \u00b7 1 of 1 done")) && batch.responses()->property("shape").toBool());
	// A change after the run: changed since, and the value is marked unsent.
	CHECK(batch.select(0));
	multiplier = itemValue(batch, QStringLiteral("multiplier"));
	CHECK(batch.setScalarText(multiplier, QStringLiteral("6")));
	CHECK(role(batch, 0, ux::BatchListModel::ChangedRole).toBool() &&
	      batch.values()->data(multiplier, ux::ValueModel::UnsentRole).toBool());
	// The outcome says the values changed since the run; a structure with
	// no values has nothing to go stale.
	CHECK(role(batch, 0, ux::BatchListModel::OutcomeRole).toString() == QStringLiteral("Done, changed since"));
	CHECK(!batch.responses()->property("stale").toBool());
	CHECK(batch.setScalarText(multiplier, QStringLiteral("5")) && !role(batch, 0, ux::BatchListModel::ChangedRole).toBool() &&
	      !batch.values()->data(multiplier, ux::ValueModel::UnsentRole).toBool());
	// A read made a write and back: one step each, the same uid, undone whole.
	CHECK(batch.add(readRow(peer)) && batch.selection() == 1 && line(1).isEmpty());
	const auto uid = batch.model()->rows()[1].uid;
	auto write = readRow(peer);
	write.operation = cl::Operation::FieldWrite;
	write.requestType = write.responseType;
	write.request = QByteArray(qsizetype(write.responseBytes), '\0');
	CHECK(batch.replace(1, write, QStringLiteral("Make item 2 a write")));
	CHECK(batch.model()->rows()[1].uid == uid && batch.model()->rows()[1].operation == cl::Operation::FieldWrite &&
	      history.undoText() == QStringLiteral("Make item 2 a write") && batch.canEdit());
	CHECK(history.undo() && batch.model()->rows()[1].operation == cl::Operation::FieldRead &&
	      batch.model()->rows()[1].uid == uid);
	CHECK(history.redo() && batch.model()->rows()[1].operation == cl::Operation::FieldWrite);
	// Items of an earlier connection keep their values and show them, by
	// their own schema: nothing to edit.
	++peer.session;
	batch.setSource(peer.source());
	CHECK(batch.select(0) && !batch.canEdit() && !batch.setRequest(0, QByteArray::fromHex("01000000")));
	multiplier = itemValue(batch, QStringLiteral("multiplier"));
	CHECK(multiplier.isValid() && batch.values()->data(multiplier, ux::ValueModel::ValueRole).toString() == QStringLiteral("5") &&
	      !batch.values()->data(multiplier, ux::ValueModel::EditableRole).toBool() &&
	      !batch.setScalarText(multiplier, QStringLiteral("6")));
}

// VL-3 R2 in the Batch pane: a write item's values that declare a default
// and differ from it, put back as one step; none while the Batch runs.
void itemDefaults()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	ux::UndoHistory history;
	qint64 now = 0;
	history.setClock([&now] { return now; });
	batch.setHistory(&history);
	const auto* config = peer.storage->schema.findField("device.Config");
	CHECK(config);
	const auto bound = peer.storage->owner.bindField(config->id);
	CHECK(bound);
	ux::BatchRow write;
	write.operation = cl::Operation::FieldWrite;
	write.id = config->id;
	write.session = peer.session;
	write.name = QStringLiteral("device/Config");
	write.responseType = bound.endpoint.responseType();
	write.responseBytes = bound.endpoint.responseBytes();
	write.requestType = write.responseType;
	write.request = QByteArray(qsizetype(write.responseBytes), '\0');
	CHECK(batch.add(write) && batch.selection() == 0 && batch.canEdit());
	const auto counts = [&](const char* row, const char* key) {
		return batch.defaultsUnder(QString::fromLatin1(row)).value(QString::fromLatin1(key)).toInt();
	};
	const auto editorText = [&](const char* name) {
		return batch.values()->data(itemValue(batch, QString::fromLatin1(name)), ux::ValueModel::EditorTextRole).toString();
	};
	// Zeros everywhere: limit and gain differ from their defaults, 1 and 1.25.
	CHECK(counts("", "declared") == 2 && counts("", "differing") == 2 && counts("gain", "declared") == 1);
	const auto steps = history.count();
	CHECK(batch.resetDefaultsUnder(QString()) == 2 && history.count() == steps + 1);
	CHECK(history.undoText() == QStringLiteral("Reset 2 values of item 1 to their defaults"));
	CHECK(editorText("limit") == QStringLiteral("1") && editorText("gain") == QStringLiteral("1.25"));
	CHECK(counts("", "differing") == 0 && batch.resetDefaultsUnder(QString()) == 0 && history.count() == steps + 1);
	CHECK(history.undo() && editorText("limit") == QStringLiteral("0") && counts("", "differing") == 2);
	CHECK(history.redo() && editorText("gain") == QStringLiteral("1.25"));
	CHECK(history.undo());
	// Which they are, and what they become (DF-1).
	const auto away = batch.defaultsUnder(QString()).value(QStringLiteral("away")).toList();
	CHECK(away.size() == 2);
	QHash<QString, QVariantMap> byPath;
	for (const auto& value : away)
		byPath.insert(value.toMap().value(QStringLiteral("path")).toString(), value.toMap());
	CHECK(byPath.value(QStringLiteral("gain")).value(QStringLiteral("value")) == QStringLiteral("0") &&
	      byPath.value(QStringLiteral("gain")).value(QStringLiteral("defaultWords")) == QStringLiteral("1.25"));
	// Taken back it is that step, while it is the last one.
	CHECK(counts("", "replaced") == 0 && batch.takeBackDefaults() == 0);
	CHECK(batch.resetDefaultsUnder(QStringLiteral("gain")) == 1 && counts("", "replaced") == 1);
	CHECK(history.undoText() == QStringLiteral("Reset gain of item 1 to its default"));
	CHECK(batch.takeBackDefaults() == 1 && editorText("gain") == QStringLiteral("0") && history.canRedo());
	CHECK(counts("", "replaced") == 0 && batch.takeBackDefaults() == 0);
	CHECK(batch.resetDefaultsUnder(QString()) == 2 && counts("", "replaced") == 2);
	CHECK(batch.setScalarText(itemValue(batch, QStringLiteral("serial")), QStringLiteral("5")) && counts("", "replaced") == 0 &&
	      batch.takeBackDefaults() == 0);
	CHECK(history.undo() && history.undo());
	// With no history it puts the bytes back itself.
	batch.setHistory(nullptr);
	CHECK(batch.resetDefaultsUnder(QString()) == 2 && counts("", "replaced") == 2 && batch.takeBackDefaults() == 2 &&
	      editorText("limit") == QStringLiteral("0") && counts("", "differing") == 2);
	batch.setHistory(&history);
	// While it runs: declared, nothing to put back, and never "all in place".
	CHECK(batch.defaultsUnder(QString()).value(QStringLiteral("known")).toBool());
	CHECK(batch.execute() && counts("", "declared") == 2 && counts("", "differing") == 0 &&
	      batch.resetDefaultsUnder(QString()) == 0);
	CHECK(!batch.defaultsUnder(QString()).value(QStringLiteral("known")).toBool());
	peer.finish();
	batch.poll();
	f::events();
}

void batchUndoKinds()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	ux::UndoHistory history;
	qint64 now = 0;
	history.setClock([&now] { return now; });
	batch.setHistory(&history);
	CHECK(batch.history() == &history);
	const auto rows = [&batch] {
		QStringList all;
		for (const auto& row : batch.model()->rows())
			all << QStringLiteral("%1:%2:%3").arg(row.uid).arg(row.name).arg(int(row.operation));
		return QVariant(all);
	};
	const auto named = [&peer](const char* name) {
		auto row = readRow(peer);
		row.name = QString::fromLatin1(name);
		return row;
	};
	const auto away = [&] {
		peer.current = false;
		batch.retire();
	};
	// A reconnect is a new session, as an admission makes one.
	const auto back = [&] {
		peer.current = true;
		++peer.session;
		batch.setSource(peer.source());
	};
	const auto start = [&] {
		if (!peer.current)
			back();
		CHECK(batch.clear());
		CHECK(batch.add(std::vector<ux::BatchRow>{named("device/A"), named("device/B"), named("device/C")}));
		history.clear();
		now += 10000;
	};
	const auto otherSession = [&] {
		++peer.session;
		batch.setSource(peer.source());
	};
	const auto done = [](const QString& outcome, const QString&) { return outcome == QStringLiteral("done"); };
	std::vector<undo_kinds::Case> cases;
	const auto add = [&](const char* name, std::function<void()> act) {
		cases.push_back({QStringLiteral("batch.items"), QString::fromLatin1(name), &history, start, std::move(act), rows,
		                 away, back, otherSession, done});
	};
	add("add an item", [&] { CHECK(batch.add(named("device/D"))); });
	add("add items", [&] { CHECK(batch.add(std::vector<ux::BatchRow>{named("device/D"), named("device/E")})); });
	add("remove an item", [&] { CHECK(batch.remove(1)); });
	add("move an item twice", [&] {
		CHECK(batch.move(0, 1));
		now += 500;
		CHECK(batch.move(1, 1));
	});
	add("drag an item", [&] { CHECK(batch.moveTo(0, 2)); });
	add("clear", [&] { CHECK(batch.clear()); });
	// A value set in an item (BA-4a): the request comes back. An item of an
	// earlier connection is never changed again: its step is skipped.
	const auto startRequest = [&] {
		if (!peer.current)
			back();
		CHECK(batch.clear());
		CHECK(batch.add(serviceRow(peer)));
		history.clear();
		now += 10000;
	};
	const auto requests = [&batch] {
		QStringList all;
		for (const auto& row : batch.model()->rows())
			all << QStringLiteral("%1:%2:%3").arg(row.uid).arg(QString::fromLatin1(row.request.toHex())).arg(row.line);
		return QVariant(all);
	};
	cases.push_back({QStringLiteral("batch.request"), QStringLiteral("set a value"), &history, startRequest,
	                 [&] { CHECK(batch.setScalarText(itemValue(batch, QStringLiteral("multiplier")), QStringLiteral("9"))); },
	                 requests, {}, {}, otherSession,
	                 [](const QString& outcome, const QString& note) {
		                 return outcome == QStringLiteral("skipped") &&
		                        note == QStringLiteral("the item is from an earlier connection");
	                 }});
	const auto report = undo_kinds::run(QStringLiteral("dynamic_batch"), cases);
	CHECK(report.cases == 7 && report.disconnects == 6 && report.descriptors == 7);

	// The words, each with its serial.
	start();
	CHECK(batch.add(named("device/D")) && batch.lastSerial() == history.undoSerial() &&
	      history.undoText() == QStringLiteral("Add device/D to the Batch"));
	CHECK(batch.add(std::vector<ux::BatchRow>{named("device/E"), named("device/F")}) &&
	      history.undoText() == QStringLiteral("Add 2 items to the Batch"));
	CHECK(batch.remove(0) && history.undoText() == QStringLiteral("Remove device/A from the Batch"));
	CHECK(batch.move(0, 1) && history.undoText() == QStringLiteral("Move device/B to item 2 in the Batch"));
	now += 500;
	// Moved back where it started within two seconds: no step is left.
	const auto steps = history.count();
	CHECK(batch.move(1, -1) && history.count() == steps - 1);
	// A drag (BA-4c): one item to another place, the others closing up, as
	// one step; Undo puts every item back.
	now += 10000;
	{
		const auto order = [&batch] {
			QStringList all;
			for (const auto& row : batch.model()->rows())
				all << row.name;
			return all;
		};
		const auto before = order();
		CHECK(before == QStringList({"device/B", "device/C", "device/D", "device/E", "device/F"}));
		CHECK(!batch.moveTo(0, 0) && !batch.moveTo(0, 5) && !batch.moveTo(-1, 2));
		const auto dragSteps = history.count();
		CHECK(batch.moveTo(0, 2) && history.count() == dragSteps + 1 &&
		      history.undoText() == QStringLiteral("Move device/B to item 3 in the Batch"));
		CHECK(order() == QStringList({"device/C", "device/D", "device/B", "device/E", "device/F"}));
		CHECK(history.undo() && order() == before);
		now += 10000;
		CHECK(batch.moveTo(4, 1) && history.count() == dragSteps + 1 &&
		      order() == QStringList({"device/B", "device/F", "device/C", "device/D", "device/E"}));
		CHECK(history.undo() && order() == before);
		// Duplicate (BA-7): a copy right below, a new uid, not run, current;
		// one step that Undo takes away and Redo puts back in its place.
		now += 10000;
		CHECK(!batch.duplicate(-1) && !batch.duplicate(5));
		CHECK(batch.duplicateRefusal(1) == ux::DynamicBatch::Refusal::None);
		// count() holds the drag's undone step as well, which a new step drops.
		CHECK(history.canRedo());
		CHECK(batch.duplicate(1) && !history.canRedo() &&
		      history.undoText() == QStringLiteral("Duplicate device/C in the Batch") &&
		      batch.lastSerial() == history.undoSerial());
		CHECK(order() == QStringList({"device/B", "device/C", "device/C", "device/D", "device/E", "device/F"}));
		{
			const auto& all = batch.model()->rows();
			CHECK(all[2].uid != all[1].uid && all[2].operation == all[1].operation && all[2].request == all[1].request &&
			      all[2].status == QStringLiteral("Draft") && !all[2].hasValue && all[2].sent.isNull());
		}
		CHECK(batch.selection() == 2);
		CHECK(history.undo() && order() == before);
		CHECK(history.redo() && order() == QStringList({"device/B", "device/C", "device/C", "device/D", "device/E", "device/F"}));
		CHECK(history.undo() && order() == before);
	}
	CHECK(batch.clear() && history.undoText() == QStringLiteral("Clear the Batch") && batch.count() == 0);
	CHECK(history.undo() && batch.count() == 5);
	// Rows put back after a reconnect come back historical: never sent again.
	CHECK(batch.clear());
	away();
	back();
	CHECK(history.undo() && batch.count() == 5 &&
	      role(batch, 0, ux::BatchListModel::HistoricalRole).toBool() && !batch.canExecute());
	// Execute is never a step; a step waits while the Batch is in flight.
	CHECK(batch.clear());
	CHECK(batch.add(named("device/G")));
	const auto serial = history.undoSerial();
	CHECK(batch.canExecute() && batch.execute());
	CHECK(history.undoSerial() == serial && !history.canUndo() &&
	      history.blockedReason() == QStringLiteral("Wait for the Batch to finish.") && !history.undo());
	peer.finish();
	batch.poll();
	f::events();
	CHECK(history.canUndo() && history.blockedReason().isEmpty() && history.undo() && batch.count() == 0);
	// Without a history nothing is recorded.
	batch.setHistory(nullptr);
	CHECK(batch.add(named("device/H")) && batch.lastSerial() == 0);
}

// A Batch longer than one transfer (BA-5): 70 items run as three transfers
// in list order, each with its own state and reply time; a refusal in the
// second stops the run before the third, whose items are not sent, and
// "Execute from" goes on from the refused item in transfers made afresh.
void transfersInOrder()
{
	using T = ux::BatchTransfer;
	using M = ux::BatchListModel;
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	const auto row = readRow(peer);
	CHECK(batch.add(std::vector<ux::BatchRow>(70, row)) && batch.count() == 70 && peer.calls == 0);
	auto shown = batch.transfers();
	CHECK(shown.size() == 3 && shown[0].first == 0 && shown[0].count == 32 && shown[0].end == T::End::Items &&
	      shown[1].first == 32 && shown[1].count == 32 && shown[2].first == 64 && shown[2].count == 6 &&
	      shown[2].end == T::End::Last && shown[0].state == T::State::Draft && shown[0].at == 0);
	// Each item names its transfer, the list's section.
	CHECK(role(batch, 0, M::TransferRole).toInt() == 1 && role(batch, 39, M::TransferRole).toInt() == 2 &&
	      role(batch, 69, M::TransferRole).toInt() == 3);
	CHECK(batch.status() == QStringLiteral("Not executed yet · values from different transfers are read at different moments"));
	// The reply bytes close a transfer before item 32: fifteen U64 reads fill 2 + 15 × 20 bytes.
	peer.limits = {32, 4096, 302};
	shown = batch.transfers();
	CHECK(shown.size() == 5 && shown[0].count == 15 && shown[0].end == T::End::Reply);
	CHECK(batch.select(0) && role(batch, 15, M::TransferRole).toInt() == 2); // any change publishes the sections
	peer.limits = {32, 4096, 65536};
	// The whole Batch: three transfers, one after another; one end.
	CHECK(batch.execute() && batch.pending() && peer.calls == 1 && peer.submitted.size() == 32);
	CHECK(batch.status() == QStringLiteral("Sending transfer 1 of 3…") &&
	      batch.transfers()[0].state == T::State::Sending && batch.transfers()[1].state == T::State::Waiting);
	CHECK(role(batch, 0, M::OutcomeRole).toString() == QStringLiteral("Sending…") &&
	      role(batch, 40, M::OutcomeRole).toString() == QString(QChar(0x2013)) && !role(batch, 40, M::FailedRole).toBool());
	CHECK(!batch.add(row) && !batch.remove(0) && !batch.execute() && !batch.clear());
	peer.finish();
	batch.poll();
	// The next transfer goes on the next turn of the event loop (the session
	// refuses one made inside its own completion); the Batch stays pending.
	CHECK(batch.pending() && peer.calls == 1 && !batch.add(row));
	f::events();
	CHECK(batch.pending() && peer.calls == 2 && peer.submitted.size() == 32 && peer.finishes == 0);
	CHECK(batch.status() == QStringLiteral("Sending transfer 2 of 3…") && batch.transfers()[0].state == T::State::Done &&
	      batch.transfers()[0].at > 0 && batch.transfers()[1].state == T::State::Sending);
	CHECK(role(batch, 0, M::OutcomeRole).toString() == QStringLiteral("Read") &&
	      role(batch, 40, M::OutcomeRole).toString() == QStringLiteral("Sending…"));
	peer.finish();
	batch.poll();
	f::events();
	CHECK(peer.calls == 3 && peer.submitted.size() == 6 && peer.finishes == 0);
	peer.finish();
	batch.poll();
	f::events();
	CHECK(!batch.pending() && peer.finishes == 1 && !batch.attention() &&
	      batch.status().startsWith(QStringLiteral("Executed ")) &&
	      batch.status().contains(QStringLiteral(" in 3 transfers over ")) &&
	      batch.status().contains(QStringLiteral(" · 70 of 70 done")));
	for (const auto& each : batch.transfers())
		CHECK(each.state == T::State::Done && each.at > 0);
	CHECK(batch.resumeFrom() == -1);
	// A refusal in transfer 2 (item 40, the eighth of it): the device goes on
	// within the transfer, the run stops before transfer 3.
	CHECK(batch.execute());
	peer.finish();
	batch.poll();
	f::events();
	peer.refuseAt = 7;
	peer.finish();
	peer.refuseAt = -1;
	batch.poll();
	f::events();
	CHECK(!batch.pending() && peer.calls == 5 && peer.finishes == 2 && batch.attention());
	CHECK(batch.status() ==
	      QStringLiteral("Item 40, device/Serial, was refused: the device does not have it. The run stopped after transfer 2 of 3; items 65-70 were not sent."));
	shown = batch.transfers();
	CHECK(shown[0].state == T::State::Done && shown[1].state == T::State::Stopped && shown[1].at > 0 &&
	      shown[2].state == T::State::NotSent && shown[2].at == 0);
	CHECK(role(batch, 39, M::FailedRole).toBool() && role(batch, 40, M::OutcomeRole).toString() == QStringLiteral("Read"));
	CHECK(role(batch, 64, M::OutcomeRole).toString() == QStringLiteral("Not sent") && role(batch, 64, M::NotSentRole).toBool() &&
	      !role(batch, 64, M::FailedRole).toBool() && !role(batch, 64, M::HasValueRole).toBool());
	// The refused item is the current one; the run goes on from it.
	CHECK(batch.selection() == 39 && batch.resumeFrom() == 39);
	// The items after the refused one in its transfer ran and were checked
	// done: the resume range holds them, and says so before anything is sent.
	// Reading again harms nothing: nothing is asked.
	CHECK(batch.repeatWords(39).isEmpty() && batch.repeatWords(-1).isEmpty());
	CHECK(batch.repeatWords(64).isEmpty());
	// Execute from item 40: items 40-70 in transfers made afresh, the ones
	// before it kept as they ran.
	CHECK(batch.canExecute(39) && batch.execute(39) && peer.calls == 6 && peer.submitted.size() == 31);
	shown = batch.transfers();
	CHECK(shown.size() == 3 && shown[0].state == T::State::Done && shown[1].count == 7 &&
	      shown[1].end == T::End::Resume && shown[1].state == T::State::Stopped && shown[2].first == 39 &&
	      shown[2].count == 31 && shown[2].state == T::State::Sending);
	CHECK(batch.status() == QStringLiteral("Sending transfer 3 of 3…") &&
	      role(batch, 0, M::OutcomeRole).toString() == QStringLiteral("Read") &&
	      role(batch, 39, M::OutcomeRole).toString() == QStringLiteral("Sending…"));
	peer.finish();
	batch.poll();
	CHECK(!batch.pending() && peer.finishes == 3 && batch.status().contains(QStringLiteral(" in 1 transfer over ")) &&
	      batch.status().contains(QStringLiteral(" · 70 of 70 done")) && batch.resumeFrom() == -1);
	// A busy session (its own turn, a queue with no place or no room for so
	// many bytes) is tried again, and the transfer goes once it takes it.
	for (const auto full : {cl::Status::PayloadFull, cl::Status::QueueFull, cl::Status::Busy}) {
		const auto finishesBefore = peer.finishes;
		CHECK(batch.execute());
		peer.refusal = full;
		peer.finish();
		batch.poll();
		const auto triedBefore = peer.calls;
		f::events();
		QTest::qWait(60);
		CHECK(batch.pending() && peer.calls > triedBefore && peer.finishes == finishesBefore &&
		      batch.status() == QStringLiteral("Sending transfer 2 of 3…"));
		peer.refusal = cl::Status::Ok;
		CHECK(QTest::qWaitFor([&] { return peer.busy; }, 1000) && batch.transfers()[1].state == T::State::Sending);
		peer.finish();
		batch.poll();
		f::events();
		peer.finish();
		batch.poll();
		f::events();
		CHECK(!batch.pending() && peer.finishes == finishesBefore + 1 && batch.status().contains(QStringLiteral(" in 3 transfers over ")));
	}
	// A transfer the session refuses outright stops the run before it.
	CHECK(batch.execute());
	peer.refusal = cl::Status::InvalidArgument;
	peer.finish();
	batch.poll();
	f::events();
	peer.refusal = cl::Status::Ok;
	CHECK(batch.repeatWords(32).isEmpty());
	CHECK(!batch.pending() && peer.finishes == 7 && batch.resumeFrom() == 32 &&
	      batch.status().startsWith(QStringLiteral("Stopped before transfer 2 of 3: ")) &&
	      batch.status().endsWith(QStringLiteral(" · items 33-70 not sent")) &&
	      batch.transfers()[1].state == T::State::NotSent);
	// A change of the list forgets the run: its transfers made afresh, no resume.
	CHECK(batch.remove(0) && batch.resumeFrom() == -1 && batch.transfers()[0].state == T::State::Draft &&
	      batch.transfers().size() == 3 && batch.transfers()[2].count == 5);
	// One transfer draws nothing new: its words are a single request's.
	CHECK(batch.clear() && batch.add(std::vector<ux::BatchRow>(3, row)) && batch.transfers().size() == 1 &&
	      batch.status() == QStringLiteral("Not executed yet") && batch.execute() &&
	      batch.status() == QStringLiteral("Sending 3 items in one request…"));
	peer.finish();
	batch.poll();
	CHECK(batch.status().startsWith(QStringLiteral("Executed ")) && batch.status().endsWith(QStringLiteral(" · 3 of 3 done")) &&
	      !batch.status().contains(QStringLiteral("transfer")));
}

// The way on after a stop: what was never sent goes without a question; what
// would repeat a write, a Command or a Service asks first, the unknown ones
// named first.
void wayOn()
{
	using T = ux::BatchTransfer;
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	const auto finish = [&](cl::Status status = cl::Status::Ok) {
		peer.finish(status);
		batch.poll();
		f::events();
	};
	auto write = readRow(peer);
	write.operation = cl::Operation::FieldWrite;
	// No reply in transfer 2 of 6.
	CHECK(batch.add(std::vector<ux::BatchRow>(170, write)) && batch.execute());
	finish();
	finish(cl::Status::OutcomeUnknown);
	const auto shown = batch.transfers();
	CHECK(shown.size() == 6 && shown[1].state == T::State::Stopped && shown[2].state == T::State::NotSent && shown[2].first == 64);
	CHECK(batch.resumeFrom() == 32 && batch.repeatWords(64).isEmpty());
	CHECK(batch.repeatWords(32) == QStringLiteral("Items 33-64 may already have run on the device. Send them again?"));
	CHECK(batch.repeatWords(0) ==
	      QStringLiteral("Items 33-64 may already have run on the device, and items 1-32 already ran. Send them again?"));
	// Execute Batch would send them again too.
	CHECK(batch.repeatWords(-1) == batch.repeatWords(0));
	// One unknown item is named.
	auto command = readRow(peer);
	command.operation = cl::Operation::Command;
	command.name = QStringLiteral("control/Reset");
	CHECK(batch.clear() && batch.add(command) && batch.execute());
	finish(cl::Status::OutcomeUnknown);
	CHECK(batch.repeatWords(-1) == QStringLiteral("Item 1, control/Reset, may already have run on the device. Send it again?"));
	// A run that ended repeats what it did on a press of Execute Batch without
	// asking; "from here" asks.
	CHECK(batch.clear() && batch.add(std::vector<ux::BatchRow>(2, write)) && batch.execute());
	finish();
	CHECK(batch.repeatWords(-1).isEmpty() &&
	      batch.repeatWords(1) == QStringLiteral("Item 2 already ran; executing from item 2 runs it again."));
	// Items with a gap between them are named one by one, not as a range.
	std::vector<ux::BatchRow> gap(5, readRow(peer));
	gap[0] = gap[4] = write;
	CHECK(batch.clear() && batch.add(gap) && batch.execute());
	finish();
	CHECK(batch.repeatWords(0) == QStringLiteral("Items 1 and 5 already ran; executing from item 1 runs them again."));
	// Reads ask nothing, unknown or done.
	CHECK(batch.clear() && batch.add(std::vector<ux::BatchRow>(70, readRow(peer))) && batch.execute());
	finish();
	finish(cl::Status::Timeout);
	CHECK(batch.repeatWords(0).isEmpty() && batch.repeatWords(32).isEmpty() && batch.repeatWords(-1).isEmpty());

	// The words of a stop: one item named, up to three by number, more counted.
	const auto stopped = [&](const ux::BatchRow& row, std::vector<int> refused, int code = 1) {
		CHECK(batch.clear() && batch.add(std::vector<ux::BatchRow>(170, row)) && batch.execute());
		peer.refuseAlso = std::move(refused);
		peer.refuseCode = code;
		finish();
		peer.refuseAlso.clear();
		peer.refuseCode = 1;
		return batch.status();
	};
	const auto rest = QStringLiteral(" The run stopped after transfer 1 of 6; items 33-170 were not sent.");
	CHECK(stopped(write, {4}) ==
	      QStringLiteral("Item 5, device/Serial, was refused: the device does not have it.") + rest);
	CHECK(stopped(write, {4, 5, 6}) == QStringLiteral("Items 5, 6 and 7 were refused.") + rest);
	CHECK(stopped(write, {4, 6, 8, 9}) == QStringLiteral("4 items were not done, the first is item 5.") + rest);
	CHECK(stopped(command, {4}, 7) == QStringLiteral("Item 5, control/Reset, failed on the device.") + rest);
}

// Three kinds of "not done", three words, the reason from the one table: what
// the device did not take is Refused (a read too), what ran and did not
// succeed is Failed, and a refused item changed since is Changed, no failure.
void sameReasons()
{
	using M = ux::BatchListModel;
	using Op = cl::Operation;
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	for (const auto operation : {Op::Command, Op::Service, Op::FieldWrite, Op::FieldRead}) {
		const int first = operation == Op::Command ? 2 : 1;
		const int last = operation == Op::Command ? 7 : operation == Op::FieldWrite ? 5 : 4;
		std::vector<std::pair<int, int>> codes;
		for (int code = first; code <= last; ++code)
			codes.push_back({0, code});
		for (const int dispatch : {4, 5, 6, 7, 8, 9, 12})
			codes.push_back({dispatch, 0});
		for (const auto& [dispatch, code] : codes) {
			auto row = operation == Op::Service ? serviceRow(peer) : readRow(peer);
			row.operation = operation;
			CHECK(batch.clear() || batch.count() == 0);
			CHECK(batch.add(row) && batch.execute());
			peer.refuseAt = 0;
			peer.refuseCode = code;
			peer.refuseDispatch = dispatch;
			peer.finish();
			peer.refuseAt = -1;
			batch.poll();
			f::events();
			const bool ran = dispatch == 0 && ((operation == Op::Service && code == 4) ||
			                                   (operation == Op::Command && code == 7));
			const auto why = ux::status_words::why(operation, std::uint8_t(dispatch), std::uint8_t(code));
			CHECK(!why.isEmpty());
			// The router says so also when it has run and its answer could not be made; and what 12 means nobody here knows, for it is of a device made later.
			const bool open = operation != Op::FieldRead && ((dispatch >= 6 && dispatch <= 8) || dispatch == 12);
			CHECK(role(batch, 0, M::OutcomeRole).toString() ==
			      (ran ? QStringLiteral("Failed") : open ? QStringLiteral("Unknown") : QStringLiteral("Refused")));
			const auto clause = ran    ? QStringLiteral("failed on the device")
			                    : open ? QStringLiteral("may have run: ") + why
			                           : QStringLiteral("was refused: ") + why;
			// From here, and with Execute Batch.
			for (const int from : {0, -1})
				CHECK(batch.repeatWords(from).contains(QStringLiteral("may already have run")) == open);
			const auto told = batch.told();
			CHECK(told.outcome == (open ? ux::Outcome::Unknown : ux::Outcome::Refused) &&
			      told.text == (ran ? QStringLiteral("0 of 1 done · 1 failed") : open ? QStringLiteral("0 of 1 done · 1 not confirmed") : QStringLiteral("0 of 1 done · 1 refused")));
			CHECK(batch.status().endsWith(QStringLiteral(" \u00b7 item 1 ") + clause));
			CHECK(role(batch, 0, M::FailedRole).toBool() && batch.attention());
			// The pane says the words Details says for the same answer.
			CHECK(ux::DynamicBatch::why(batch.model()->rows()[0]).words ==
			      ux::status_words::said(operation, std::uint8_t(dispatch), std::uint8_t(code)));
		}
	}
	// Done, with a reply that could not be read: the Log counts it as the status line does, and doubts it.
	CHECK(batch.clear() && batch.add(serviceRow(peer)) && batch.execute());
	peer.finish(cl::Status::Ok, false);
	batch.poll();
	f::events();
	CHECK(batch.status().contains(QStringLiteral(" · 1 of 1 done")));
	const auto unread = batch.told();
	CHECK(unread.outcome == ux::Outcome::Unknown && unread.text == QStringLiteral("1 of 1 done · 1 with a reply that could not be read"));
	CHECK(unread.items.size() == 1 && unread.items.front().endsWith(QStringLiteral("  called · the reply could not be read")));
	peer.refuseCode = 1;
	peer.refuseDispatch = 0;
	CHECK(batch.clear() && batch.add(serviceRow(peer)) && batch.execute());
	peer.refuseAt = 0;
	peer.finish();
	peer.refuseAt = -1;
	batch.poll();
	f::events();
	CHECK(batch.select(0) && batch.setScalarText(itemValue(batch, QStringLiteral("multiplier")), QStringLiteral("6")));
	CHECK(role(batch, 0, M::OutcomeRole).toString() == QStringLiteral("Changed") && !role(batch, 0, M::FailedRole).toBool());
	const auto at = role(batch, 0, M::AtRole).toString();
	CHECK(batch.model()->index(0, 0).data(batch.model()->roleNames().key("outcomeTip", -1)).toString() ==
	      QStringLiteral("Refused at %1; its values changed since.").arg(at));
}

// The four results: what certainly never left this computer is Not sent (or
// Cancelled), what left and has no checked result is Unknown, a warning and no
// failure; only a write, a Command or a Service may have run.
void fourResults()
{
	using M = ux::BatchListModel;
	using S = cl::Status;
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	const auto tip = [&](int row) {
		return batch.model()->index(row, 0).data(batch.model()->roleNames().key("outcomeTip", -1)).toString();
	};
	const auto unknown = [&](int row) {
		return batch.model()->index(row, 0).data(batch.model()->roleNames().key("unknown", -1)).toBool();
	};
	const auto run = [&](bool mutating, S status, bool unchecked = false) {
		CHECK(batch.clear() || batch.count() == 0);
		CHECK(batch.add(mutating ? serviceRow(peer) : readRow(peer)) && batch.execute());
		peer.unchecked = unchecked;
		peer.finish(status);
		peer.unchecked = false;
		batch.poll();
		f::events();
	};
	// A request that changes the device ends OutcomeUnknown once handed off,
	// so every other status of it was never sent; a read keeps its cause.
	const std::vector<S> turnedAway{S::QueueFull,       S::PayloadFull,      S::NotAdmitted,  S::ReadOnly,
	                                S::Closed,          S::Busy,             S::IdsExhausted, S::InvalidArgument,
	                                S::RecoveryRequired, S::Unsupported};
	const std::vector<S> lost{S::Cancelled, S::Timeout,        S::SessionLost,   S::MalformedReply,
	                          S::CodecError, S::TransportError, S::BufferTooSmall};
	std::vector<std::pair<bool, S>> neverSent, sent{{true, S::OutcomeUnknown}};
	for (const auto status : turnedAway) {
		neverSent.push_back({false, status});
		neverSent.push_back({true, status});
	}
	for (const auto status : lost) {
		neverSent.push_back({true, status});
		sent.push_back({false, status});
	}
	for (const auto& [mutating, status] : neverSent) {
		run(mutating, status);
		CHECK(role(batch, 0, M::OutcomeRole).toString() ==
		      (status == S::Cancelled ? QStringLiteral("Cancelled") : QStringLiteral("Not sent")));
		CHECK(role(batch, 0, M::NotSentRole).toBool() && !role(batch, 0, M::FailedRole).toBool() && !unknown(0));
		CHECK(tip(0) == QStringLiteral("Not sent: ") + ux::status_words::notSentWhy(status) + QLatin1Char('.'));
		CHECK(!batch.status().contains(QStringLiteral("unknown result")) &&
		      !batch.status().contains(QStringLiteral("may have")) && batch.attention());
		CHECK(batch.transfers()[0].state == ux::BatchTransfer::State::NotSent);
		CHECK(batch.repeatWords(0).isEmpty());
	}
	for (const auto& [mutating, status] : sent) {
		run(mutating, status);
		const auto why = !mutating && status == S::OutcomeUnknown ? QStringLiteral("the reply was lost")
		                                                          : ux::status_words::why(status);
		CHECK(role(batch, 0, M::OutcomeRole).toString() == QStringLiteral("Unknown"));
		CHECK(unknown(0) && !role(batch, 0, M::FailedRole).toBool() && !role(batch, 0, M::NotSentRole).toBool());
		CHECK(tip(0) == QStringLiteral("Unknown at %1: %2.").arg(role(batch, 0, M::AtRole).toString(), why));
		CHECK(batch.status().contains(QStringLiteral("item 1 has an unknown result")) && batch.attention());
		CHECK(batch.status().contains(QStringLiteral("may have run")) == mutating);
		CHECK(batch.repeatWords(0).isEmpty() != mutating);
	}
	for (const bool mutating : {false, true}) {
		run(mutating, S::Ok, true);
		CHECK(role(batch, 0, M::OutcomeRole).toString() == QStringLiteral("Unknown") && unknown(0));
		CHECK(tip(0).endsWith(mutating ? QStringLiteral("the reply checked no item, and it may have run.")
		                               : QStringLiteral("the reply checked no item.")));
		CHECK(batch.status().contains(QStringLiteral("item 1 has an unknown result")));
	}
	// The second transfer's reply lost: its items are Unknown and counted
	// apart, the items after it not sent.
	auto write = readRow(peer);
	write.operation = cl::Operation::FieldWrite;
	CHECK(batch.clear() && batch.add(std::vector<ux::BatchRow>(70, write)) && batch.execute());
	peer.finish();
	batch.poll();
	f::events();
	peer.finish(S::OutcomeUnknown);
	batch.poll();
	f::events();
	CHECK(batch.status().startsWith(QStringLiteral("Stopped at transfer 2 of 3: The reply was lost: items 33-64 have an unknown result")));
	CHECK(batch.status().endsWith(QStringLiteral(" \u00b7 items 65-70 not sent")));
	CHECK(batch.remove(69) && batch.status().contains(QStringLiteral(" \u00b7 Items 33-64 have an unknown result")));
}

// A run keeps the value of every item it read. A change made elsewhere makes
// the values old and keeps them; only an item run again loses its own.
void keptValues()
{
	using M = ux::BatchListModel;
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	const auto has = [&](int row) {
		return role(batch, row, M::HasValueRole).toBool();
	};
	const auto old = [&](int row) {
		return role(batch, row, M::OldRole).toBool();
	};
	const auto finish = [&](cl::Status status = cl::Status::Ok) {
		peer.finish(status);
		batch.poll();
		f::events();
	};
	CHECK(batch.add(std::vector<ux::BatchRow>(70, readRow(peer))) && batch.execute());
	finish();
	finish();
	finish();
	CHECK(has(0) && has(32) && has(69) && !old(0) && !old(69));
	// The value read, for the row (DE-1); it stays, old, with the value.
	const auto value = role(batch, 69, M::ValueRole).toString();
	std::printf("read row value '%s' unit '%s'\n", qPrintable(value),
	            qPrintable(role(batch, 69, M::ValueUnitRole).toString()));
	CHECK(!value.isEmpty());
	batch.invalidateValues();
	CHECK(has(0) && has(32) && has(69) && old(0) && old(69));
	CHECK(role(batch, 69, M::ValueRole).toString() == value);
	// Run again from the second transfer: the first keeps its values, old as
	// they were.
	CHECK(batch.execute(32));
	CHECK(has(0) && old(0) && !has(32) && !old(32));
	finish();
	finish();
	CHECK(has(0) && old(0) && has(32) && !old(32) && has(69) && !old(69));
	// A reply lost in the middle: what was read before it stays.
	CHECK(batch.execute());
	finish();
	finish(cl::Status::Timeout);
	CHECK(has(0) && has(31) && !old(0) && !has(32) && role(batch, 32, M::OutcomeRole).toString() == QStringLiteral("Unknown"));
}

// The status line stays true when the list changes after a run.
void statusAfterListChanges()
{
	Peer peer;
	ux::DynamicBatch batch;
	peer.attach(batch);
	const auto run = [&] {
		CHECK(batch.execute());
		peer.finish();
		batch.poll();
		f::events();
	};
	CHECK(batch.add(serviceRow(peer)) && batch.add(serviceRow(peer)));
	CHECK(batch.status() == QStringLiteral("Not executed yet \u00b7 calls 2 Services"));
	run();
	CHECK(batch.status().startsWith(QStringLiteral("Executed ")));
	CHECK(batch.add(serviceRow(peer)));
	CHECK(batch.status() == QStringLiteral("1 of 3 items not executed yet \u00b7 Execute Batch sends all 3: calls 3 Services"));
	CHECK(batch.remove(2));
	CHECK(batch.status() == QStringLiteral("The list changed since the run \u00b7 Execute Batch sends all 2"));
	run();
	CHECK(batch.move(0, 1) && batch.status() == QStringLiteral("The list changed since the run \u00b7 Execute Batch sends all 2"));
	run();
	CHECK(batch.remove(1) && batch.status() == QStringLiteral("The list changed since the run \u00b7 Execute Batch sends it"));
	// Reads alone name nothing that acts.
	CHECK(batch.clear() && batch.add(readRow(peer)));
	run();
	CHECK(batch.add(readRow(peer)));
	CHECK(batch.status() == QStringLiteral("1 of 2 items not executed yet \u00b7 Execute Batch sends all 2"));
	// After a stop: what is still unsent, of what there is.
	CHECK(batch.clear() && batch.add(std::vector<ux::BatchRow>(70, readRow(peer))) && batch.execute());
	peer.refuseAt = 0;
	peer.finish();
	peer.refuseAt = -1;
	batch.poll();
	f::events();
	CHECK(batch.status().endsWith(QStringLiteral(" The run stopped after transfer 1 of 3; items 33-70 were not sent.")));
	CHECK(batch.remove(69));
	CHECK(batch.status() == QStringLiteral("The list changed since the run stopped \u00b7 37 of 69 items not sent"));
}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	requestArguments();
	unreadReadItem();
	itemValues();
	itemDefaults();
	itemValueBackToStart();
	orderedOwnedResults();
	boundedAdmissionAndHistory();
	reentrantDetach();
	reentrantInvalidation();
	externalModelInvalidation();
	busySessionKeepsBatch();
	severalRows();
	transfersInOrder();
	sameReasons();
	statusAfterListChanges();
	fourResults();
	keptValues();
	wayOn();
	batchUndoKinds();
	std::printf("Dynamic Batch checks=%u no_native_callback_signals=1 bounded_items=1024 transfer_items=32\n",
	            f::checks);
}
