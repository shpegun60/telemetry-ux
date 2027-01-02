// One explicit ordered request; Qt owns presentation, the Session owns execution. MIT.
#include "DynamicBatch.hpp"
#include "OwnSchema.hpp"
#include <Telemetry/UX/ScalarEditor.hpp>
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include <Telemetry/UX/SchemaText.hpp>
#include <Telemetry/UX/SentChange.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include <Telemetry/UX/Wording.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QPointer>
#include <QtCore/QTime>
#include <QtCore/QTimer>
#include <algorithm>
#include <initializer_list>
#include <span>
#include <utility>

namespace telemetry::ux {
namespace {
QString operationName(client::Operation op)
{
	switch (op) {
		case client::Operation::FieldRead:
			return QStringLiteral("read");
		case client::Operation::FieldWrite:
			return QStringLiteral("write");
		case client::Operation::Command:
			return QStringLiteral("command");
		case client::Operation::Service:
			return QStringLiteral("service");
		default:
			return {};
	}
}

// As the outcomes count them: 1 a Field, 2 a Command, 3 a Service.
int kindOf(client::Operation op)
{
	return op == client::Operation::Command ? 2 : op == client::Operation::Service ? 3 : 1;
}

// A request in the "+" row's form, "value=2 factor=3", or the value alone.
// With the endpoint's path, each number says the unit its device declares and
// two spaces part the values, as a row shows them (DE-2); without, bare.
QString requestLine(const runtime::RuntimeSchema& schema, TypeId type, const QByteArray& bytes,
                    bool scalarsOnly, const QString& path)
{
	if (type == 0 || bytes.isEmpty() || !schema.valid())
		return {};
	const auto view =
	    schema.view(type, runtime::Input{reinterpret_cast<const std::byte*>(bytes.constData()),
		                                 std::size_t(bytes.size())});
	if (!view)
		return {};
	const auto one = [&schema](const runtime::DynamicValueView& value, const QString& at) {
		const auto* shown = schema.type(value.typeId());
		if (!shown || (shown->kind != TypeKind::Scalar && shown->kind != TypeKind::Enum))
			return schema_text::summaryText(schema, value, at);
		auto words = schema_text::valueText(schema, value).text;
		if (!at.isEmpty() && shown->kind == TypeKind::Scalar &&
		    shown->scalarCode != ScalarCode::Bool) {
			const auto utf8 = at.toUtf8();
			const auto unit =
			    value_limits::facts(schema,
				                    std::string_view(utf8.constData(), std::size_t(utf8.size())))
			        .unit;
			if (!unit.isEmpty())
				words += QLatin1Char(' ') + unit;
		}
		return words;
	};
	const auto* root = schema.type(type);
	if (!root || root->kind != TypeKind::Struct)
		return one(view.value, path);
	QStringList parts;
	const auto members = schema.members(type);
	for (std::uint32_t at = 0; at < members.size(); ++at)
		if (const auto member = view.value.member(at)) {
			const auto* kind = schema.type(member.value.typeId());
			if (scalarsOnly &&
			    !(kind && (kind->kind == TypeKind::Scalar || kind->kind == TypeKind::Enum)))
				continue;
			const auto name = schema_text::text(members[at].name);
			parts << name + QLatin1Char('=') +
			             one(member.value,
						     path.isEmpty() ? QString{} : path + QLatin1Char('.') + name);
		}
	return parts.join(path.isEmpty() ? QStringLiteral(" ") : QStringLiteral("  "));
}

// What a read brought, in words for its row: a scalar's or an enum's value
// with its unit, else the value's summary.
void describeValue(const runtime::RuntimeSchema& schema, BatchRow& row)
{
	row.shown.clear();
	row.unit.clear();
	row.rounded.clear();
	if (!schema.valid() || row.response.isEmpty())
		return;
	const auto view = schema.view(row.responseType,
	                              runtime::Input{reinterpret_cast<const std::byte*>(row.response.constData()),
	                                             std::size_t(row.response.size())});
	if (!view)
		return;
	const auto* type = schema.type(row.responseType);
	if (!type || (type->kind != TypeKind::Scalar && type->kind != TypeKind::Enum)) {
		row.shown = schema_text::summaryText(schema, view.value);
		if (const auto drawn = schema_text::summaryText(schema, view.value, row.name, true, false); drawn != row.shown)
			row.rounded = drawn;
		return;
	}
	row.shown = schema_text::valueText(schema, view.value).text;
	const auto path = row.name.toUtf8();
	const auto facts = value_limits::facts(schema, std::string_view(path.constData(), std::size_t(path.size())));
	row.unit = facts.unit;
	if (type->kind == TypeKind::Scalar)
		if (const auto bits = value_limits::bitsOf(row.shown, type->scalarCode))
			row.rounded = value_limits::rounded(facts, *bits, type->scalarCode);
}
QString batchSaid(const char* text)
{
	return QCoreApplication::translate("DynamicBatch", text);
}

// The status line's words for a run that never left this computer (BA-4c):
// what to do for the statuses that need it, the one table's words for the rest
// (S4-F), and the protocol's term in the developer view.
QString statusText(client::Status status)
{
	const auto sentence = [status]() -> QString {
		if (status == client::Status::QueueFull)
			return batchSaid("The device was busy and ran nothing. Execute the Batch again in a moment.");
		if (status == client::Status::Timeout)
			return batchSaid("Nothing was sent: it waited too long for the connection.");
		if (status == client::Status::Cancelled)
			return batchSaid("The Batch was cancelled before it was sent.");
		if (status == client::Status::Unsupported)
			return batchSaid("This connection has no Batch.");
		return batchSaid("Nothing was sent: %1.").arg(status_words::why(status));
	};
	return Wording::withTerm(sentence(), status_words::term(status));
}

// Two rows or more by their numbers: "5 and 7", "5, 6 and 7", "33-64".
QString numberNames(const std::vector<int>& rows)
{
	const auto number = [](int row) {
		return QStringLiteral("%L1").arg(row + 1);
	};
	if (rows.back() - rows.front() == int(rows.size()) - 1 && rows.size() > 3)
		return number(rows.front()) + QLatin1Char('-') + number(rows.back());
	QString names;
	const auto shown = rows.size() > 4 ? std::size_t(3) : rows.size() - 1;
	for (std::size_t i = 0; i < shown; ++i)
		names += (i ? QStringLiteral(", ") : QString{}) + number(rows[i]);
	return rows.size() > 4 ? batchSaid("%1 and %L2 more").arg(names).arg(int(rows.size() - shown))
	                       : batchSaid("%1 and %2").arg(names, number(rows.back()));
}

// "item 1 has an unknown result", "items 5, 6 and 9 have an unknown result":
// the items by their rows, in order.
QString unknownWords(const std::vector<int>& rows)
{
	if (rows.size() == 1)
		return batchSaid("item %L1 has an unknown result").arg(rows.front() + 1);
	return batchSaid("items %1 have an unknown result").arg(numberNames(rows));
}

QString capitalised(QString text)
{
	if (!text.isEmpty())
		text[0] = text[0].toUpper();
	return text;
}

// The words for a run that left and has no checked result: the reason, the
// items, and for a run that changes the device that it may have run.
QString unknownRunWords(client::Status status, bool mutating, const std::vector<int>& rows)
{
	const auto items = unknownWords(rows);
	if (status == client::Status::OutcomeUnknown && mutating)
		return Wording::withTerm(
		    batchSaid("The reply was lost: %1 and may have run. Check the device before executing again.").arg(items),
		    status_words::term(status));
	const auto why = status == client::Status::OutcomeUnknown ? batchSaid("The reply was lost")
	                 : status == client::Status::Ok ? batchSaid("The reply checked no item")
	                 : status == client::Status::Timeout ? batchSaid("No reply in time")
	                 : status == client::Status::Cancelled ? batchSaid("The Batch was cancelled")
	                                                       : capitalised(status_words::why(status));
	const auto sentence = status == client::Status::Ok && mutating ? batchSaid("%1: %2 and may have run.")
	                                                               : batchSaid("%1: %2.");
	return Wording::withTerm(sentence.arg(why, items), status_words::term(status));
}

// A checked item outcome counts as done.
bool itemDone(const QVariantMap& result)
{
	return result.value(QStringLiteral("succeeded")).toBool() || result.value(QStringLiteral("executed")).toBool() ||
	       result.value(QStringLiteral("accepted")).toBool();
}

QString itemText(client::Operation operation, const QVariantMap& result)
{
	if (result.value(QStringLiteral("accepted")).toBool())
		return QStringLiteral("Accepted - execution is not confirmed");
	if (result.value(QStringLiteral("executed")).toBool())
		return QStringLiteral("Executed");
	if (result.value(QStringLiteral("succeeded")).toBool())
		return QStringLiteral("Completed");
	if (result.value(QStringLiteral("dispatch")).toUInt() != 0)
		return QStringLiteral("Dispatch refused");
	const auto code = result.value(QStringLiteral("endpointStatus")).toUInt();
	const auto name = [code](std::initializer_list<const char*> names) {
		return code < names.size() ? QString::fromLatin1(*(names.begin() + code))
		                           : QStringLiteral("Endpoint refused");
	};
	if (operation == client::Operation::Service)
		return name({"Ok", "InvalidArgument", "Unavailable", "Busy", "Failed"});
	if (operation == client::Operation::FieldWrite)
		return name({"Applied", "NotFound", "ReadOnly", "InvalidValue", "Busy", "Unavailable"});
	if (operation == client::Operation::Command)
		return name({"Executed", "Accepted", "NotFound", "Unavailable", "ArgumentCountMismatch",
		             "InvalidValue", "Busy", "Failed"});
	return QStringLiteral("Read refused");
}

// Sent, and answered by nothing the device checked.
bool unknown(const BatchRow& row)
{
	return !row.historical && row.status == QStringLiteral("Unknown");
}

// Answered, and it may have run all the same (the router's 6 to 8).
bool answeredInDoubt(const BatchRow& row)
{
	return !row.historical && status_words::mayHaveRun(row.operation, std::uint8_t(row.result.value(QStringLiteral("dispatch")).toUInt()));
}

// Whether a row's outcome is a failure (BA-4c): a refusal of the device, a
// failure there, or an unreadable value. A draft, an item being sent, an item
// done and one with an unknown result are not.
bool failed(const BatchRow& row)
{
	const auto& result = row.result;
	if (result.isEmpty())
		return false;
	const auto valueStatus = result.value(QStringLiteral("valueStatus")).toString();
	if (valueStatus == QStringLiteral("InvalidPayload"))
		return true;
	if (result.value(QStringLiteral("accepted")).toBool() || result.value(QStringLiteral("executed")).toBool() ||
	    result.value(QStringLiteral("succeeded")).toBool())
		return false;
	if (result.value(QStringLiteral("dispatch")).toUInt() != 0)
		return true;
	const auto code = result.value(QStringLiteral("endpointStatus")).toUInt();
	if (row.operation == client::Operation::Command)
		return code > 1;
	if (row.operation == client::Operation::Service || row.operation == client::Operation::FieldWrite)
		return code != 0;
	return true;
}

// The Outcome column's words (Details layout §8): "–" before a run, the
// kind's word when done, the failure's in short; ", changed since" when the
// values changed after the run.
QString outcomeWords(const BatchRow& row)
{
	// Left from before the link ended: whether it was sent (DE-5).
	if (row.historical && row.status != QStringLiteral("NotSent") && row.sent.isNull())
		return batchSaid("Not sent");
	if (row.historical && row.status == QStringLiteral("Unknown"))
		return batchSaid("No answer");
	// A run stopped before its transfer (BA-5), or one that never left.
	if (row.status == QStringLiteral("NotSent"))
		return row.lost == client::Status::Cancelled ? batchSaid("Cancelled") : batchSaid("Not sent");
	if (row.status == QStringLiteral("Draft") || row.status == QStringLiteral("Waiting") || row.sent.isNull())
		return QString(QChar(0x2013));
	if (row.status == QStringLiteral("Pending"))
		return batchSaid("Sending…");
	QString word;
	const auto& result = row.result;
	if (result.isEmpty()) {
		word = batchSaid("Unknown");
	} else if (failed(row)) {
		// Its values changed since: the failure is not theirs, and the tooltip
		// says which it was.
		if (row.sent != row.request)
			return batchSaid("Changed");
		return DynamicBatch::why(row).outcome;
	} else if (result.value(QStringLiteral("accepted")).toBool()) {
		word = batchSaid("Accepted, not confirmed");
	} else {
		switch (row.operation) {
			case client::Operation::FieldRead:
				word = batchSaid("Read");
				break;
			case client::Operation::FieldWrite:
				word = batchSaid("Written");
				break;
			case client::Operation::Command:
				word = batchSaid("Executed");
				break;
			default:
				word = batchSaid("Done");
				break;
		}
	}
	return row.sent != row.request ? batchSaid("%1, changed since").arg(word) : word;
}
} // namespace

bool DynamicBatch::itemFailed(const BatchRow& row)
{
	return failed(row);
}

bool DynamicBatch::itemUnknown(const BatchRow& row)
{
	return row.status == QStringLiteral("Unknown");
}

DynamicBatch::Why DynamicBatch::why(const BatchRow& row)
{
	Why out;
	const auto& result = row.result;
	if (result.isEmpty()) {
		// The run failed as a whole. A read says only why; a write, a Command
		// or a Service that left says it may have run.
		const bool read = row.operation == client::Operation::FieldRead;
		if (itemUnknown(row)) {
			out.sentence = batchSaid("has an unknown result");
			out.outcome = batchSaid("Unknown");
			if (row.lost == client::Status::Ok)
				out.words = read ? batchSaid("the reply checked no item")
				                 : batchSaid("the reply checked no item, and it may have run");
			else if (read && row.lost == client::Status::OutcomeUnknown)
				out.words = Wording::withTerm(batchSaid("the reply was lost"), status_words::term(row.lost));
			else
				out.words = status_words::said(row.lost);
		} else {
			out.sentence = batchSaid("was not sent");
			out.outcome = batchSaid("Not sent");
			if (row.lost != client::Status::Ok)
				out.words = Wording::withTerm(status_words::notSentWhy(row.lost), status_words::term(row.lost));
		}
		return out;
	}
	const auto valueStatus = result.value(QStringLiteral("valueStatus")).toString();
	if (valueStatus == QStringLiteral("InvalidPayload")) {
		out.words = batchSaid("the reply could not be read");
		out.sentence = batchSaid("returned a value that could not be read");
		out.outcome = batchSaid("Unreadable");
		return out;
	}
	// The reason from the one table (S4-F), the same as Details says.
	const auto status = static_cast<client::Status>(result.value(QStringLiteral("status")).toUInt());
	const auto dispatch = std::uint8_t(result.value(QStringLiteral("dispatch")).toUInt());
	const auto code = std::uint8_t(result.value(QStringLiteral("endpointStatus")).toUInt());
	const bool ran = status == client::Status::Ok && status_words::ranAndFailed(row.operation, dispatch, code);
	const bool open = status == client::Status::Ok && status_words::mayHaveRun(row.operation, dispatch);
	const auto reason = status_words::why(status, row.operation, dispatch, code);
	out.words = status_words::said(status, row.operation, dispatch, code);
	out.refused = status == client::Status::Ok && !ran && !open;
	if (open) {
		out.sentence = batchSaid("may have run: %1").arg(reason);
		out.outcome = batchSaid("Unknown");
	} else if (!out.refused) {
		out.sentence = ran ? batchSaid("failed on the device") : batchSaid("failed: %1").arg(reason);
		out.outcome = batchSaid("Failed");
	} else {
		out.sentence = batchSaid("was refused: %1").arg(reason);
		out.outcome = batchSaid("Refused");
	}
	return out;
}

int BatchListModel::rowCount(const QModelIndex& parent) const
{
	return parent.isValid() ? 0 : int(rows_.size());
}

QVariant BatchListModel::data(const QModelIndex& index, int role) const
{
	if (index.model() != this || index.column() != 0 || index.row() < 0 ||
	    index.row() >= int(rows_.size()))
		return {};
	const auto& row = rows_[std::size_t(index.row())];
	switch (role) {
		case Qt::DisplayRole:
		case NameRole:
			return row.name;
		case OperationRole:
			return operationName(row.operation);
		case EndpointIdRole:
			return row.id;
		case StatusRole:
			return row.status;
		case HasValueRole:
			return row.hasValue && (!valueGuard_ || valueGuard_());
		case HistoricalRole:
			return row.historical;
		case ResultRole:
			return row.result;
		case LineRole:
			return row.line;
		case ChangedRole:
			return !row.sent.isNull() && row.sent != row.request;
		case AtRole:
			return row.at;
		case UidRole:
			return QString::number(row.uid);
		case FailedRole:
			// Changed since it failed: the item no longer looks refused.
			return failed(row) && (row.sent.isNull() || row.sent == row.request);
		case OutcomeTipRole: {
			if (row.historical)
				return QString{};
			if (row.status == QStringLiteral("NotSent"))
				return row.lost == client::Status::Ok
				           ? QString{}
				           : batchSaid("Not sent: %1.").arg(DynamicBatch::why(row).words);
			if (!unknown(row) && !failed(row))
				return QString{};
			const auto why = DynamicBatch::why(row);
			if (failed(row) && !row.sent.isNull() && row.sent != row.request)
				return batchSaid("%1 at %2; its values changed since.").arg(why.outcome, row.at);
			return batchSaid("%1 at %2: %3.").arg(why.outcome, row.at, why.words);
		}
		case ValueRole:
		case RoundedRole:
		case ValueUnitRole:
			if (row.operation != client::Operation::FieldRead || !row.hasValue || row.historical)
				return QString{};
			return role == ValueRole ? row.shown : role == RoundedRole ? row.rounded : row.unit;
		case UnknownRole:
			return unknown(row);
		case OldRole:
			return row.old && !row.historical;
		case OutcomeRole:
			return outcomeWords(row);
		case TransferRole:
			return std::size_t(index.row()) < transfers_.size() ? transfers_[std::size_t(index.row())] : 1;
		case NotSentRole:
			return !row.historical && row.status == QStringLiteral("NotSent");
		default:
			return {};
	}
}

QHash<int, QByteArray> BatchListModel::roleNames() const
{
	return {{NameRole, "name"},       {OperationRole, "operation"}, {EndpointIdRole, "endpointId"},
	        {StatusRole, "status"},   {HasValueRole, "hasValue"},   {HistoricalRole, "historical"},
	        {ResultRole, "result"},    {LineRole, "line"},           {ChangedRole, "changed"},
	        {AtRole, "at"},            {UidRole, "uid"},             {FailedRole, "failed"},
	        {OutcomeRole, "outcome"},  {TransferRole, "transfer"},   {NotSentRole, "notSent"},
	        {UnknownRole, "unknown"},   {OldRole, "old"},
	        {ValueRole, "value"},      {ValueUnitRole, "valueUnit"}, {RoundedRole, "rounded"},
	        {OutcomeTipRole, "outcomeTip"}};
}

void BatchListModel::setTransfers(std::vector<int> transfers)
{
	if (changing_ || transfers == transfers_)
		return;
	// The rows whose transfer moved, as one range.
	int first = -1, last = -1;
	const auto count = int(rows_.size());
	for (int at = 0; at < count; ++at) {
		const auto was = std::size_t(at) < transfers_.size() ? transfers_[std::size_t(at)] : 1;
		const auto now = std::size_t(at) < transfers.size() ? transfers[std::size_t(at)] : 1;
		if (was != now) {
			if (first < 0)
				first = at;
			last = at;
		}
	}
	transfers_ = std::move(transfers);
	if (first < 0)
		return;
	changing_ = true;
	Q_EMIT dataChanged(index(first, 0), index(last, 0), {TransferRole});
	changing_ = false;
}

bool BatchListModel::changing() const noexcept
{
	return changing_;
}

const std::vector<BatchRow>& BatchListModel::rows() const noexcept
{
	return rows_;
}

void BatchListModel::replace(std::vector<BatchRow> rows)
{
	if (changing_)
		return;
	changing_ = true;
	const auto same = [](const BatchRow& a, const BatchRow& b) { return a.uid == b.uid; };
	// What stays at either end; between them is all that came, went or moved.
	const auto head = std::mismatch(rows_.begin(), rows_.end(), rows.begin(), rows.end(), same).first - rows_.begin();
	const auto most = std::ptrdiff_t(std::min(rows_.size(), rows.size())) - head;
	std::ptrdiff_t tail = 0;
	while (tail < most && same(rows_[rows_.size() - 1 - std::size_t(tail)], rows[rows.size() - 1 - std::size_t(tail)]))
		++tail;
	const auto was = rows_.begin() + head, wasEnd = rows_.end() - tail;
	const auto now = rows.begin() + head, nowEnd = rows.end() - tail;
	const int first = int(head), gone = int(wasEnd - was), come = int(nowEnd - now);
	const bool down = gone == come && gone > 1 && same(*was, *(nowEnd - 1)) && std::equal(was + 1, wasEnd, now, nowEnd - 1, same);
	const bool up = !down && gone == come && gone > 1 && same(*(wasEnd - 1), *now) && std::equal(was, wasEnd - 1, now + 1, nowEnd, same);
	if (down || up) {
		beginMoveRows({}, down ? first : first + gone - 1, down ? first : first + gone - 1, {}, down ? first + gone : first);
		if (down)
			std::rotate(was, was + 1, wasEnd);
		else
			std::rotate(was, wasEnd - 1, wasEnd);
		endMoveRows();
	} else {
		if (gone) {
			beginRemoveRows({}, first, first + gone - 1);
			rows_.erase(was, wasEnd);
			endRemoveRows();
		}
		if (come) {
			beginInsertRows({}, first, first + come - 1);
			rows_.insert(rows_.begin() + head, now, nowEnd);
			endInsertRows();
		}
	}
	// The same rows as before, or so it seems: those with something else in them.
	int from = -1, to = -1;
	for (std::size_t at = 0; at < rows.size() && at < rows_.size(); ++at)
		if (rows_[at] != rows[at]) {
			rows_[at] = std::move(rows[at]);
			from = from < 0 ? int(at) : from;
			to = int(at);
		}
	if (from >= 0)
		Q_EMIT dataChanged(index(from, 0), index(to, 0));
	changing_ = false;
}

void BatchListModel::update(int row, BatchRow value)
{
	if (changing_ || row < 0 || row >= int(rows_.size()))
		return;
	changing_ = true;
	rows_[std::size_t(row)] = std::move(value);
	const auto at = index(row, 0);
	Q_EMIT dataChanged(at, at);
	changing_ = false;
}

void BatchListModel::setValueGuard(std::function<bool()> guard)
{
	valueGuard_ = std::move(guard);
}

struct DynamicBatch::Impl : std::enable_shared_from_this<DynamicBatch::Impl> {
	// One transfer in flight: its rows as sent, by uid, and the transfer's
	// place in the run's list.
	struct Request {
		std::shared_ptr<void> storage;
		quint32 session = 0;
		std::vector<BatchRow> rows;
		std::vector<quint64> uids;
		int transfer = 0;
		std::optional<BatchCompletion> completion;
	};
	// A run (BA-5): the list as it ran, by uid; its transfers - those an
	// "Execute from" kept of the run before it, then its own from first; the
	// one in flight; when it started; and the row a stop would go on from.
	struct Run {
		std::vector<quint64> uids;
		std::vector<BatchTransfer> transfers;
		int first = 0, current = -1, resume = -1;
		qint64 started = 0;
	};

	BatchSource source;
	BatchListModel model;
	ValueModel responses;
	QObject deferredContext;
	std::array<std::byte, 65536> responseMemory{};
	integration::inspector::SnapshotStore snapshot;
	std::shared_ptr<Request> request;
	std::function<void()> notify, finished;
	std::function<bool()> blocked, allowed;
	// The history the Batch's steps go to, the target they put rows back
	// through, the next row's uid, and the last step's serial.
	QPointer<UndoHistory> history;
	std::unique_ptr<UndoFunctions> target;
	quint64 nextUid = 1;
	// The device's schema kept for its items, and the session it is of.
	std::shared_ptr<const OwnSchema> own;
	quint32 ownSession = 0;
	int lastSerial = 0;
	int selected = -1;
	// A transfer that changes the device is being sent: the next "data
	// changed" is its own, and leaves the values of the run as they are.
	bool ownChange = false;
	bool publishing = false, invalidationPending = false, pendingHistorical = false,
	     invalidationQueued = false, retired = true;
	// The status line: empty while there is nothing to say (BA-4c).
	QString status;
	// The status line asks for attention: a run that failed, an item not done.
	bool attention = false;
	// The selected item's request (BA-4a): its bytes as a store, an editor's
	// draft over them, and its values as Details shows them. A value's steps
	// merge while its cell stays open: editSerial moves when it is left.
	std::array<std::byte, 4096> requestMemory{}, draftMemory{}, commitMemory{};
	integration::inspector::SnapshotStore requestStore;
	integration::workbench::RequestEditor editor{draftMemory, commitMemory};
	ValueModel values;
	int editSerial = 0;
	// The last run, kept while the list is as it ran (BA-5).
	std::optional<Run> run;

	Impl()
	    : snapshot(responseMemory, {this, +[](const void* p) noexcept {
		                                const auto& state = *static_cast<const Impl*>(p);
		                                return state.current() && !state.invalidationPending;
	                                }}),
	      requestStore(requestMemory, {this, +[](const void* p) noexcept {
		                               const auto& state = *static_cast<const Impl*>(p);
		                               return state.current() && !state.invalidationPending;
	                               }})
	{
		model.setValueGuard([this] {
			return current() && !invalidationPending;
		});
	}

	bool current() const
	{
		return !retired && source.storage && source.current && source.current();
	}

	bool editable() const
	{
		// A busy session (another panel's request, a polling Watchlist) is no
		// reason to refuse: the FIFO orders requests and reports QueueFull.
		return current() && !request && !publishing && !invalidationPending && !model.changing() &&
		       !responses.changing() && !values.changing() && (!blocked || !blocked());
	}

	bool permitted() const
	{
		return allowed && allowed();
	}

	void signal()
	{
		// Each row's transfer, for the list's sections (BA-5).
		publishTransfers();
		if (notify)
			notify();
		// Whether a step can be taken may have changed with the request.
		if (history)
			history->refresh();
	}

	// What one transfer takes: the device's capability within this library's
	// one request (32 items, 4,096 request bytes, a 64 KiB reply).
	std::optional<BatchSource::Limits> limits() const
	{
		const auto limits = current() && source.capability ? source.capability() : std::nullopt;
		if (!limits)
			return std::nullopt;
		return BatchSource::Limits{std::min(32u, limits->items), std::min(4096u, limits->requestBytes),
		                           std::min(unsigned(responseMemory.size()), limits->replyBytes)};
	}

	// An item's bytes in a transfer: 8 request bytes and 12 reply bytes of
	// its own beside its payloads, after the transfer's 2 of each.
	static quint64 requestBytes(const BatchRow& row)
	{
		return 8 + quint64(row.request.size());
	}
	static quint64 replyBytes(const BatchRow& row)
	{
		return 12 + quint64(row.responseBytes);
	}
	// Whether an item goes in a transfer at all, alone.
	static bool fits(const BatchRow& row, const BatchSource::Limits& limits)
	{
		return limits.items > 0 && 2 + requestBytes(row) <= limits.requestBytes &&
		       2 + replyBytes(row) <= limits.replyBytes;
	}

	// The rows from on as consecutive transfers in list order: one closes
	// when the next item would pass the item limit, the request bytes or the
	// reply bytes. An item that fits no transfer goes alone (it is refused
	// before it joins).
	static std::vector<BatchTransfer> split(const std::vector<BatchRow>& rows, int from,
	                                        const BatchSource::Limits& limits)
	{
		std::vector<BatchTransfer> out;
		BatchTransfer open;
		open.first = from;
		quint64 tx = 2, rx = 2;
		for (int at = from; at < int(rows.size()); ++at) {
			const auto& row = rows[std::size_t(at)];
			auto end = BatchTransfer::End::Last;
			if (open.count > 0) {
				if (unsigned(open.count) + 1 > limits.items)
					end = BatchTransfer::End::Items;
				else if (tx + requestBytes(row) > limits.requestBytes)
					end = BatchTransfer::End::Request;
				else if (rx + replyBytes(row) > limits.replyBytes)
					end = BatchTransfer::End::Reply;
			}
			if (end != BatchTransfer::End::Last) {
				open.end = end;
				out.push_back(open);
				open = BatchTransfer{};
				open.first = at;
				tx = rx = 2;
			}
			++open.count;
			tx += requestBytes(row);
			rx += replyBytes(row);
		}
		if (open.count > 0)
			out.push_back(open);
		return out;
	}

	std::vector<quint64> uids() const
	{
		std::vector<quint64> out;
		out.reserve(model.rows().size());
		for (const auto& row : model.rows())
			out.push_back(row.uid);
		return out;
	}

	// The last run's transfers while the list is as it ran; else those
	// Execute would make now.
	std::vector<BatchTransfer> shown() const
	{
		if (run && run->uids == uids())
			return run->transfers;
		const auto limits = this->limits();
		return limits ? split(model.rows(), 0, *limits) : std::vector<BatchTransfer>{};
	}

	void publishTransfers()
	{
		if (model.changing())
			return;
		std::vector<int> of(model.rows().size(), 1);
		const auto transfers = shown();
		for (std::size_t at = 0; at < transfers.size(); ++at)
			for (int row = transfers[at].first; row < transfers[at].first + transfers[at].count; ++row)
				if (row >= 0 && std::size_t(row) < of.size())
					of[std::size_t(row)] = int(at) + 1;
		model.setTransfers(std::move(of));
	}

	// Sends the run's transfer at: its rows as they stand, which then say
	// they are being sent. The request is not changed when it is refused.
	client::Submission send(int at)
	{
		auto& transfer = run->transfers[std::size_t(at)];
		auto request = std::make_shared<Request>();
		request->storage = source.storage;
		request->session = source.session();
		request->transfer = at;
		const auto& held = model.rows();
		std::array<BatchSource::Request, 32> inputs{};
		const auto count = std::min(transfer.count, int(inputs.size()));
		for (int i = 0; i < count; ++i) {
			const auto& row = held[std::size_t(transfer.first + i)];
			request->rows.push_back(row);
			request->uids.push_back(row.uid);
		}
		for (std::size_t i = 0; i < request->rows.size(); ++i) {
			const auto& row = request->rows[i];
			inputs[i] = {row.operation, row.id,
			             {reinterpret_cast<const std::byte*>(row.request.constData()), std::size_t(row.request.size())}};
		}
		request->rows.shrink_to_fit();
		this->request = request;
		ownChange = std::any_of(request->rows.begin(), request->rows.end(), [](const BatchRow& row) {
			return row.operation != client::Operation::FieldRead;
		});
		const auto submitted =
		    source.submit(std::span{inputs}.first(request->rows.size()), BatchSource::Completion{request, &request->completion});
		if (!submitted) {
			ownChange = false;
			this->request.reset();
			return submitted;
		}
		run->current = at;
		transfer.state = BatchTransfer::State::Sending;
		const auto time = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
		auto rows = model.rows();
		for (int i = 0; i < count; ++i) {
			auto& row = rows[std::size_t(transfer.first + i)];
			row.sent = row.request.isNull() ? QByteArray("") : row.request;
			row.at = time;
			row.status = QStringLiteral("Pending");
			row.old = false;
			row.result.clear();
			row.response.clear();
			row.hasValue = false;
		}
		model.replace(std::move(rows));
		return submitted;
	}

	// "items 65-70", "item 70".
	static QString itemsWords(int first, int last)
	{
		return first == last ? batchSaid("item %L1").arg(first + 1) : batchSaid("items %L1-%L2").arg(first + 1).arg(last + 1);
	}

	// The list is not what ran any more: the words of the run go, as when an
	// item is added. Words about an earlier connection stay.
	void changedList()
	{
		const auto& rows = model.rows();
		if (std::any_of(rows.begin(), rows.end(), [](const BatchRow& row) { return row.historical; }))
			return;
		status.clear();
		attention = false;
	}

	// A run stopped after (or before) the transfer at: the transfers after it
	// are not sent, nor their items. The words: what stopped it, then the
	// items left; the row to go on from.
	void stop(int at, const QString& why, int resume, bool sentence = false)
	{
		auto rows = model.rows();
		int first = -1, last = -1;
		for (std::size_t later = std::size_t(at) + 1; later < run->transfers.size(); ++later) {
			auto& transfer = run->transfers[later];
			transfer.state = BatchTransfer::State::NotSent;
			for (int row = transfer.first; row < transfer.first + transfer.count && row < int(rows.size()); ++row) {
				auto& item = rows[std::size_t(row)];
				item.status = QStringLiteral("NotSent");
				item.old = false;
				item.lost = client::Status::Ok;
				item.sent = QByteArray();
				item.result.clear();
				item.response.clear();
				item.hasValue = false;
				if (first < 0)
					first = row;
				last = row;
			}
		}
		model.replace(std::move(rows));
		run->resume = resume;
		if (first < 0)
			status = why;
		else if (!sentence)
			status = why + batchSaid(" · %1 not sent").arg(itemsWords(first, last));
		else
			status = why + QLatin1Char(' ') +
			         (first == last ? batchSaid("The run stopped after transfer %L1 of %L2; item %L3 was not sent.")
			                              .arg(at + 1)
			                              .arg(int(run->transfers.size()))
			                              .arg(first + 1)
			                        : batchSaid("The run stopped after transfer %L1 of %L2; items %L3-%L4 were not sent.")
			                              .arg(at + 1)
			                              .arg(int(run->transfers.size()))
			                              .arg(first + 1)
			                              .arg(last + 1));
		attention = true;
	}

	// The run's transfer at, sent on the next turn of the event loop: the
	// session refuses a request made from inside its own completion (Busy).
	// While it says Busy, or its queue is full, it is tried again for up to
	// two seconds; then the run stops before it. Until it goes, a placeholder
	// keeps the Batch pending.
	void queueSend(int at)
	{
		auto placeholder = std::make_shared<Request>();
		placeholder->storage = source.storage;
		placeholder->session = source.session ? source.session() : 0;
		placeholder->transfer = at;
		request = placeholder;
		scheduleSend(at, placeholder, QDateTime::currentMSecsSinceEpoch() + 2000, 0);
	}

	// The item with this uid made current on the next turn, as a click makes
	// it, while it is still held and nothing else runs.
	void selectLater(quint64 uid)
	{
		const auto weak = weak_from_this();
		QTimer::singleShot(0, &deferredContext, [weak, uid] {
			const auto p = weak.lock();
			if (!p || p->request || p->publishing || p->model.changing() || p->responses.changing() ||
			    p->values.changing())
				return;
			const auto& rows = p->model.rows();
			const auto found = std::find_if(rows.begin(), rows.end(), [uid](const BatchRow& row) { return row.uid == uid; });
			if (found == rows.end())
				return;
			p->publishing = true;
			p->selected = int(found - rows.begin());
			p->showItem();
			p->finishPublication();
			p->signal();
		});
	}

	void scheduleSend(int at, std::shared_ptr<Request> placeholder, qint64 deadline, int delay)
	{
		const auto weak = weak_from_this();
		QTimer::singleShot(delay, &deferredContext, [weak, at, placeholder = std::move(placeholder), deadline] {
			if (const auto p = weak.lock())
				p->trySend(at, placeholder, deadline);
		});
	}

	void trySend(int at, const std::shared_ptr<Request>& placeholder, qint64 deadline)
	{
		// Something since (a stop, a reset) took its place.
		if (request != placeholder || !run || at <= 0 || at >= int(run->transfers.size()))
			return;
		if (publishing || model.changing() || responses.changing() || values.changing()) {
			scheduleSend(at, placeholder, deadline, 10);
			return;
		}
		const int total = int(run->transfers.size());
		publishing = true;
		bool ended = true;
		if (!current() || placeholder->storage != source.storage || !source.session ||
		    source.session() != placeholder->session) {
			request.reset();
			stop(at - 1, batchSaid("Stopped after transfer %L1 of %L2: the connection ended").arg(at).arg(total), -1);
		} else if (const auto sent = send(at); sent) {
			ended = false;
		} else if (status_words::passes(sent.status) &&
		           QDateTime::currentMSecsSinceEpoch() < deadline) {
			request = placeholder;
			finishPublication();
			scheduleSend(at, placeholder, deadline, 20);
			return;
		} else {
			request.reset();
			stop(at - 1,
			     batchSaid("Stopped before transfer %L1 of %L2: %3").arg(at + 1).arg(total).arg(statusText(sent.status)),
			     run->transfers[std::size_t(at)].first);
		}
		if (ended)
			showItem();
		finishPublication();
		signal();
		if (ended && finished)
			finished();
	}

	// A row as a "batch.items" fragment: its place and the row itself.
	static QVariantMap fragment(int at, const BatchRow& row)
	{
		return {{QStringLiteral("at"), at}, {QStringLiteral("row"), QVariant::fromValue(row)}};
	}

	static QString key(const BatchRow& row)
	{
		return QString::number(row.uid);
	}

	int record(const QString& text, QVariantMap before, QVariantMap after, const QString& mergeKey = {})
	{
		lastSerial = 0;
		if (!history || !target)
			return 0;
		QVector<UndoPart> parts;
		parts.push_back(UndoPart{target.get(), QStringLiteral("batch.items"), std::move(before), std::move(after)});
		lastSerial = history->record(text, std::move(parts), mergeKey);
		return lastSerial;
	}

	// Rows added at the end, from first on, as one step.
	void recordAdded(std::size_t first)
	{
		const auto& rows = model.rows();
		QVariantMap after;
		for (auto at = first; at < rows.size(); ++at)
			after.insert(key(rows[at]), fragment(int(at), rows[at]));
		const auto count = rows.size() - first;
		record(count == 1 ? QCoreApplication::translate("DynamicBatch", "Add %1 to the Batch").arg(rows[first].name)
		                  : QCoreApplication::translate("DynamicBatch", "Add %L1 items to the Batch").arg(count),
		       {}, std::move(after));
	}

	// A row's request changed in place (BA-4a): the line follows, and with
	// words one "batch.request" step, merged by mergeKey while it stays.
	bool putRequest(int at, const QByteArray& bytes, const QString& words, const QString& mergeKey)
	{
		if (!rowEditable(at) || !source.schema)
			return false;
		auto row = model.rows()[std::size_t(at)];
		if (row.request == bytes)
			return true;
		const auto schema = source.schema();
		if (row.requestType != 0 &&
		    !schema.view(row.requestType, runtime::Input{reinterpret_cast<const std::byte*>(bytes.constData()),
		                                                 std::size_t(bytes.size())}))
			return false;
		const auto before = row.request;
		row.request = bytes;
		row.line = requestLine(schema, row.requestType, bytes, false, row.name);
		const auto uid = key(row);
		publishing = true;
		model.update(at, std::move(row));
		finishPublication();
		if (at == selected)
			staleResponse();
		if (!words.isEmpty() && history && target) {
			QVector<UndoPart> parts;
			parts.push_back(UndoPart{target.get(), QStringLiteral("batch.request"),
			                         {{uid, QVariantMap{{QStringLiteral("request"), before}}}},
			                         {{uid, QVariantMap{{QStringLiteral("request"), bytes}}}}});
			lastSerial = history->record(words, std::move(parts), mergeKey, 0);
		}
		signal();
		return true;
	}

	// The last reset to the defaults: its item, that item's bytes before and
	// after, how many values and the step it is (0: none was recorded).
	struct Given {
		decltype(BatchRow::uid) uid{};
		QByteArray before, after;
		int count = 0, serial = 0;
	} given;
	// How many values it replaced and can still be put back: until anything else
	// changes or the Batch runs.
	int defaultsReplaced() const
	{
		if (given.count == 0 || selected < 0 || selected >= int(model.rows().size()))
			return 0;
		const auto& row = model.rows()[std::size_t(selected)];
		if (row.uid != given.uid || row.request != given.after || !rowEditable(selected))
			return 0;
		return given.serial == 0 || (history && history->undoSerial() == given.serial) ? given.count : 0;
	}

	// A "batch.request" step's requests back by uid; the item is selected.
	UndoOutcome applyRequest(const QVariantMap& state, const QStringList& keys)
	{
		if (!undoBlocked().isEmpty())
			return {UndoOutcome::Kind::Blocked, {}};
		int applied = 0;
		QStringList notes;
		for (const auto& uid : keys) {
			const auto& rows = model.rows();
			const auto found = std::find_if(rows.begin(), rows.end(), [&uid](const BatchRow& row) { return key(row) == uid; });
			if (found == rows.end()) {
				notes << QCoreApplication::translate("DynamicBatch", "the item is no longer in the Batch");
				continue;
			}
			const auto at = int(found - rows.begin());
			if (!rowEditable(at)) {
				notes << QCoreApplication::translate("DynamicBatch", "the item is from an earlier connection");
				continue;
			}
			if (!putRequest(at, state.value(uid).toMap().value(QStringLiteral("request")).toByteArray(), {}, {}))
				continue;
			selected = at;
			++applied;
		}
		if (applied > 0) {
			showItem();
			signal();
		}
		const auto note = notes.join(QStringLiteral("; "));
		if (applied == 0)
			return {UndoOutcome::Kind::Skipped, note};
		return {note.isEmpty() ? UndoOutcome::Kind::Done : UndoOutcome::Kind::Partial, note};
	}

	// Why a step on the Batch waits now: a Batch request is in flight.
	QString undoBlocked() const
	{
		if (request)
			return QCoreApplication::translate("DynamicBatch", "Wait for the Batch to finish.");
		if (publishing || model.changing() || responses.changing() || values.changing())
			return QCoreApplication::translate("DynamicBatch", "The Batch is changing; try again in a moment.");
		return {};
	}

	// A step's rows back by uid: those it says are gone, taken out; those it
	// says are there, moved to their places when held, put back when not -
	// whatever the connection: a row of another session, or with no session,
	// comes back historical, never to be sent again.
	UndoOutcome apply(const QVariantMap& state, const QStringList& keys)
	{
		if (!undoBlocked().isEmpty())
			return {UndoOutcome::Kind::Blocked, {}};
		auto rows = model.rows();
		const auto find = [&rows](const QString& uid) {
			return std::find_if(rows.begin(), rows.end(), [&uid](const BatchRow& row) { return key(row) == uid; });
		};
		int applied = 0;
		QStringList gone;
		QVector<QPair<int, BatchRow>> in;
		for (const auto& uid : keys) {
			const auto held = find(uid);
			if (!state.contains(uid)) {
				if (held != rows.end()) {
					rows.erase(held);
					++applied;
				} else {
					gone << uid;
				}
				continue;
			}
			const auto fragment = state.value(uid).toMap();
			auto row = fragment.value(QStringLiteral("row")).value<BatchRow>();
			if (held != rows.end()) {
				// Held: moved, with what it holds now - unless the step made it
				// another operation (Read | Write), which puts the row back whole.
				const auto stepped = std::move(row);
				row = *held;
				if (stepped.operation != row.operation) {
					const bool historical = row.historical;
					row = stepped;
					row.historical = historical;
				}
				rows.erase(held);
			} else {
				const bool session = current() && source.session && row.session == source.session();
				row.historical = row.historical || !session;
				if (row.historical)
					setAside(row);
			}
			in.push_back({fragment.value(QStringLiteral("at")).toInt(), std::move(row)});
		}
		if (rows.size() + std::size_t(in.size()) > std::size_t(DynamicBatch::mostItems))
			return {UndoOutcome::Kind::Skipped,
			        QCoreApplication::translate("DynamicBatch", "the Batch holds %L1 items at most").arg(DynamicBatch::mostItems)};
		std::sort(in.begin(), in.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		for (auto& [at, row] : in) {
			rows.insert(rows.begin() + std::clamp(at, 0, int(rows.size())), std::move(row));
			++applied;
		}
		if (applied > 0) {
			publishing = true;
			selected = -1;
			responses.clear();
			clearItem();
			snapshot.invalidate();
			model.replace(std::move(rows));
			changedList();
			finishPublication();
			signal();
		}
		const auto note = gone.isEmpty() ? QString{}
		                  : gone.size() == 1
		                      ? QCoreApplication::translate("DynamicBatch", "1 item is no longer in the Batch")
		                      : QCoreApplication::translate("DynamicBatch", "%L1 items are no longer in the Batch")
		                            .arg(gone.size());
		if (applied == 0)
			return {UndoOutcome::Kind::Skipped, note};
		return {note.isEmpty() ? UndoOutcome::Kind::Done : UndoOutcome::Kind::Partial, note};
	}

	// The Batch from row on goes in transfers: at most mostItems in all, and
	// every item small enough for a transfer of its own.
	bool budgets(int from = 0) const
	{
		const auto limits = this->limits();
		const auto& rows = model.rows();
		if (!limits || rows.size() > std::size_t(DynamicBatch::mostItems))
			return false;
		for (auto at = std::size_t(std::max(0, from)); at < rows.size(); ++at)
			if (!fits(rows[at], *limits))
				return false;
		return true;
	}

	// The candidates beside the items held (BA-5): Items past mostItems,
	// Bytes for an item no transfer of this device takes, else None; Session
	// when the device says nothing of its limits.
	DynamicBatch::Refusal budget(const BatchRow* candidates, qsizetype count) const
	{
		const auto limits = this->limits();
		if (!limits)
			return DynamicBatch::Refusal::Session;
		if (model.rows().size() + std::size_t(count) > std::size_t(DynamicBatch::mostItems))
			return DynamicBatch::Refusal::Items;
		for (qsizetype at = 0; at < count; ++at)
			if (!fits(candidates[at], *limits))
				return DynamicBatch::Refusal::Bytes;
		return DynamicBatch::Refusal::None;
	}

	void clearItem()
	{
		values.clear();
		editor.clear();
		requestStore.invalidate();
	}

	// An item that may change now: not while the Batch runs, never one of an
	// earlier connection.
	bool rowEditable(int at) const
	{
		return !publishing && rowChangeable(at);
	}

	// The same, while a publication of the Batch's own is under way.
	bool rowChangeable(int at) const
	{
		if (!current() || request || invalidationPending || at < 0 || at >= int(model.rows().size()))
			return false;
		const auto& row = model.rows()[std::size_t(at)];
		return !row.historical && source.session && row.session == source.session();
	}

	static descriptor::Category categoryOf(const BatchRow& row)
	{
		return row.operation == client::Operation::Command   ? descriptor::Category::Command
		       : row.operation == client::Operation::Service ? descriptor::Category::Service
		                                                     : descriptor::Category::Field;
	}

	// The device's schema in this program's own memory, once a session: what
	// its items are shown from after the session is gone.
	std::shared_ptr<const OwnSchema> ownSchema()
	{
		if (!source.session || !source.schema)
			return {};
		if (!own || ownSession != source.session()) {
			own = OwnSchema::of(source.schema());
			ownSession = source.session();
		}
		return own;
	}

	// An item whose connection ended: no value of the device any more, but
	// what its last run brought stays for its pane.
	static void setAside(BatchRow& row)
	{
		if (row.hasValue)
			row.answer = std::move(row.response);
		row.response.clear();
		row.hasValue = row.old = false;
		row.historical = true;
	}

	// An item of an earlier connection, from its own schema: what was to be
	// sent, and what came back, muted, with when that was. Nothing in it takes
	// text.
	void showEarlier(const BatchRow& row)
	{
		if (!row.schema)
			return;
		const auto& schema = row.schema->schema;
		const auto kept = [own = row.schema] { return own->schema; };
		const bool read = row.operation == client::Operation::FieldRead;
		const bool field = read || row.operation == client::Operation::FieldWrite;
		const auto from = row.answer.isEmpty() ? QString{} : batchSaid("From the run at %1.").arg(row.at);
		const auto type = read ? row.responseType : row.requestType;
		if (schema.type(type)) {
			const auto section = field ? ValueModel::Section::Value : ValueModel::Section::Request;
			values.setSchemaMetadata(schema);
			values.setLimits(kept, row.name, false);
			values.setSection(section);
			values.setTyped(!read);
			values.resetShape(schema, type, section, texts(schema, row, type, read ? row.answer : row.request, true));
			if (read && !from.isEmpty())
				values.setStale(true, from);
		}
		if (row.operation == client::Operation::Service && schema.type(row.responseType)) {
			responses.setSchemaMetadata(schema);
			responses.setReplyLimits(kept, false);
			responses.resetShape(schema, row.responseType, ValueModel::Section::Response,
			                     texts(schema, row, row.responseType, row.answer, true));
			if (!from.isEmpty())
				responses.setStale(true, from);
		}
	}

	// The selected item as Details shows it: a request's values (editable
	// while the item may change), the value a read returned, and a Service's
	// response.
	void showItem()
	{
		clearItem();
		showResponse();
		if (invalidationPending || selected < 0 || selected >= int(model.rows().size()))
			return;
		const auto& row = model.rows()[std::size_t(selected)];
		if (row.historical) {
			showEarlier(row);
			return;
		}
		if (!current() || !source.session || row.session != source.session() || !source.schema)
			return;
		const auto schema = source.schema();
		values.setSchemaMetadata(schema);
		// The device's range, unit and default for the item's values (VL-1).
		values.setLimits([this] { return current() && source.schema ? source.schema() : runtime::RuntimeSchema{}; },
		                 row.name, false);
		// A Field's value keeps its root row, a write's too; a Command's
		// and a Service's request is a section's.
		const bool field = row.operation == client::Operation::FieldRead ||
		                   row.operation == client::Operation::FieldWrite;
		values.setSection(field ? ValueModel::Section::Value : ValueModel::Section::Request);
		values.setTyped(row.operation != client::Operation::FieldRead);
		if (row.operation == client::Operation::FieldRead) {
			// The value read is the item's values; it has no response. Without
			// one, the structure it will have, "\u2013" in every value.
			if (row.hasValue && snapshot.isCurrent()) {
				responses.clear();
				values.resetSnapshot(snapshot);
				showOld();
			} else if (schema.type(row.responseType)) {
				values.resetShape(schema, row.responseType, ValueModel::Section::Value);
			}
			return;
		}
		if (row.requestType == 0 || std::size_t(row.request.size()) > requestMemory.size())
			return;
		if (requestStore.admit(schema, row.session) != integration::inspector::ModelStatus::Ok ||
		    requestStore.selectEndpoint(row.id, row.requestType, categoryOf(row)) !=
		        integration::inspector::ModelStatus::Ok)
			return;
		const auto identity = requestStore.snapshotInfo();
		const client::Input bytes{reinterpret_cast<const std::byte*>(row.request.constData()),
		                          std::size_t(row.request.size())};
		if (requestStore.publish(bytes, identity.admission, identity.revision) !=
		    integration::inspector::ModelStatus::Ok)
			return;
		if (rowChangeable(selected) && editor.begin(requestStore) == runtime::Status::Ok)
			values.resetDraft(editor);
		else
			values.resetSnapshot(requestStore);
		// What was sent last, for the unsent marks; before that, what a write
		// started from.
		if (const auto& from = row.sent.isNull() ? row.start : row.sent; !from.isNull())
			values.setBaseline(texts(schema, row, row.requestType, from));
	}

	// The values in an item's bytes by path, as the values model writes them:
	// the request it was sent with, or what its run brought. As an editor
	// holds them, or as a table shows them ("Idle (0)").
	static QHash<QString, QString> texts(const runtime::RuntimeSchema& schema, const BatchRow& row, quint32 type,
	                                     const QByteArray& payload, bool shown = false)
	{
		if (payload.isEmpty())
			return {};
		std::vector<std::byte> memory(std::size_t(payload.size()));
		integration::inspector::SnapshotStore store{memory};
		if (store.admit(schema, row.session) != integration::inspector::ModelStatus::Ok ||
		    store.selectEndpoint(row.id, type, categoryOf(row)) != integration::inspector::ModelStatus::Ok)
			return {};
		const auto identity = store.snapshotInfo();
		const client::Input bytes{reinterpret_cast<const std::byte*>(payload.constData()), std::size_t(payload.size())};
		if (store.publish(bytes, identity.admission, identity.revision) != integration::inspector::ModelStatus::Ok)
			return {};
		ValueModel sentValues;
		sentValues.resetSnapshot(store);
		if (shown)
			return sentValues.allTexts();
		// Every row a person may have opened: the first 128 of each level.
		QVector<QModelIndex> stack{QModelIndex{}};
		while (!stack.isEmpty()) {
			const auto parent = stack.takeLast();
			if (parent.isValid() && sentValues.canFetchMore(parent))
				sentValues.fetchMore(parent);
			for (int at = 0, count = sentValues.rowCount(parent); at < count; ++at)
				stack.push_back(sentValues.index(at, 0, parent));
		}
		return sentValues.texts();
	}

	void showResponse()
	{
		responses.clear();
		snapshot.invalidate();
		if (invalidationPending || !current() || selected < 0 ||
		    selected >= int(model.rows().size()))
			return;
		const auto& row = model.rows()[std::size_t(selected)];
		if (row.historical || row.session != source.session() || !source.schema)
			return;
		const auto schema = source.schema();
		// The types by their names: a reply keeps the one its shape had (BA-9).
		responses.setSchemaMetadata(schema);
		// The device's unit and range for the answer, by its type (VL-3).
		responses.setReplyLimits([this] { return current() && source.schema ? source.schema() : runtime::RuntimeSchema{}; }, false);
		if (!row.hasValue) {
			// A Service's response before its run: its structure with "–".
			if (row.operation == client::Operation::Service && schema.type(row.responseType))
				responses.resetShape(schema, row.responseType, ValueModel::Section::Response);
			return;
		}
		if (snapshot.admit(schema, row.session) != integration::inspector::ModelStatus::Ok)
			return;
		const auto category = row.operation == client::Operation::Service
		                          ? descriptor::Category::Service
		                          : descriptor::Category::Field;
		if (snapshot.selectEndpoint(row.id, row.responseType, category) !=
		    integration::inspector::ModelStatus::Ok)
			return;
		const auto identity = snapshot.snapshotInfo();
		const auto bytes =
		    client::Input{reinterpret_cast<const std::byte*>(row.response.constData()),
		                  std::size_t(row.response.size())};
		if (snapshot.publish(bytes, identity.admission, identity.revision) ==
		    integration::inspector::ModelStatus::Ok)
			responses.resetSnapshot(snapshot);
		staleResponse();
	}

	// The selected item's read value, old: muted, with the note under it.
	void showOld()
	{
		if (selected < 0 || selected >= int(model.rows().size()))
			return;
		const auto& row = model.rows()[std::size_t(selected)];
		if (row.operation == client::Operation::FieldRead) {
			const bool old = row.old && row.hasValue && !values.shape();
			values.setStale(old, old ? batchSaid("From the run at %1; the device may have changed since.").arg(row.at)
			                         : QString{});
		}
		staleResponse();
	}

	// A Service's response from a run whose request, or the device, changed
	// since: muted, with the note under it.
	void staleResponse()
	{
		if (selected < 0 || selected >= int(model.rows().size()))
			return;
		const auto& row = model.rows()[std::size_t(selected)];
		const bool shown = row.operation == client::Operation::Service && row.hasValue && !row.sent.isNull() &&
		                   responses.rowCount() > 0 && !responses.shape();
		const bool changed = shown && row.sent != row.request;
		const bool old = shown && !changed && row.old;
		responses.setStale(changed || old,
		                   changed ? batchSaid("From the run at %1; the values changed since.").arg(row.at)
		                   : old   ? batchSaid("From the run at %1; the device may have changed since.").arg(row.at)
		                           : QString{});
	}

	void deferInvalidation()
	{
		if (invalidationQueued)
			return;
		invalidationQueued = true;
		const auto weak = weak_from_this();
		QMetaObject::invokeMethod(
		    &deferredContext,
		    [weak] {
			    if (const auto p = weak.lock()) {
				    p->invalidationQueued = false;
				    if (p->publishing || p->model.changing() || p->responses.changing() || p->values.changing()) {
					    p->deferInvalidation();
					    return;
				    }
				    p->finishPublication();
			    }
		    },
		    Qt::QueuedConnection);
	}

	void finishPublication()
	{
		publishing = false;
		if (std::exchange(invalidationPending, false))
			invalidate(std::exchange(pendingHistorical, false));
	}

	void invalidate(bool historical)
	{
		if (publishing || model.changing() || responses.changing() || values.changing()) {
			invalidationPending = true;
			pendingHistorical |= historical;
			deferInvalidation();
			return;
		}
		const auto holds = [](const BatchRow& row) {
			return row.hasValue || !row.response.isEmpty();
		};
		if (std::none_of(model.rows().begin(), model.rows().end(), [&](const auto& row) {
			    return historical ? holds(row) || !row.historical : holds(row) && !row.old;
		    }))
			return;
		publishing = true;
		auto rows = model.rows();
		for (auto& row : rows) {
			if (historical)
				setAside(row);
			else if (holds(row))
				row.old = true;
		}
		if (historical) {
			responses.clear();
			clearItem();
			snapshot.invalidate();
		}
		model.replace(std::move(rows));
		if (historical) {
			showItem();
		} else {
			// A pane the change caught half made is made again.
			if (values.rowCount() == 0)
				showItem();
			else
				showOld();
		}
		// Items of an earlier connection, said on the status line (BA-4c).
		if (historical && !request && !attention) {
			status = batchSaid("These items were added before the connection dropped and are not sent on another one. Clear them to start a new Batch.");
			attention = false;
		}
		finishPublication();
		signal();
	}
};

DynamicBatch::DynamicBatch() : d(std::make_shared<Impl>())
{
	const std::weak_ptr<Impl> weak = d;
	d->target = std::make_unique<UndoFunctions>(
	    [weak](const QString& kind, const QVariantMap& state, const QStringList& keys) {
		    const auto p = weak.lock();
		    if (!p)
			    return UndoOutcome{UndoOutcome::Kind::Skipped, {}};
		    return kind == QStringLiteral("batch.request") ? p->applyRequest(state, keys) : p->apply(state, keys);
	    },
	    [weak] {
		    const auto p = weak.lock();
		    return p ? p->undoBlocked() : QString{};
	    });
}

void DynamicBatch::setHistory(UndoHistory* history)
{
	d->history = history;
}

UndoHistory* DynamicBatch::history() const
{
	return d->history;
}

int DynamicBatch::lastSerial() const
{
	return d->lastSerial;
}

DynamicBatch::~DynamicBatch() = default;

void DynamicBatch::setNotify(std::function<void()> notify, std::function<bool()> blocked,
                             std::function<bool()> allowed, std::function<void()> finished)
{
	d->notify = std::move(notify);
	d->blocked = std::move(blocked);
	d->allowed = std::move(allowed);
	d->finished = std::move(finished);
}

void DynamicBatch::setSource(BatchSource source)
{
	auto p = d;
	p->invalidate(true);
	p->ownChange = false;
	p->own.reset();
	p->source = std::move(source);
	p->retired = false;
	p->signal();
}

void DynamicBatch::retire()
{
	auto p = d;
	if (p->retired)
		return;
	p->retired = true;
	p->invalidate(true);
}

void DynamicBatch::invalidateValues()
{
	auto p = d;
	// The run's own write, Command or Service: each value it read is the one at
	// its place in the sequence.
	if (std::exchange(p->ownChange, false))
		return;
	p->invalidate(false);
}

bool DynamicBatch::supported() const
{
	return d->current() && d->source.capability && d->source.capability().has_value();
}

runtime::RuntimeSchema DynamicBatch::schema() const
{
	return d->current() && d->source.schema ? d->source.schema() : runtime::RuntimeSchema{};
}

bool DynamicBatch::pending() const
{
	return bool(d->request);
}

bool DynamicBatch::active() const
{
	return pending() || d->publishing || d->model.changing() || d->responses.changing() || d->values.changing();
}

bool DynamicBatch::canAdd(const BatchRow& row) const
{
	return refusal({&row, 1}) == Refusal::None;
}

bool DynamicBatch::add(BatchRow row)
{
	auto p = d;
	if (!canAdd(row))
		return false;
	row.request = QByteArray(row.request.constData(), row.request.size());
	if (row.line.isEmpty())
		row.line = requestLine(schema(), row.requestType, row.request, false, row.name);
	row.uid = p->nextUid++;
	row.schema = p->ownSchema();
	p->lastSerial = 0;
	p->publishing = true;
	auto rows = p->model.rows();
	const auto first = rows.size();
	rows.push_back(std::move(row));
	p->selected = int(rows.size()) - 1;
	p->responses.clear();
	p->clearItem();
	p->snapshot.invalidate();
	p->model.replace(std::move(rows));
	p->showItem();
	// The Batch as it is now has not run: the status line says so.
	p->status.clear();
	p->attention = false;
	p->finishPublication();
	p->recordAdded(first);
	p->signal();
	return true;
}

DynamicBatch::Refusal DynamicBatch::refusal(std::span<const BatchRow> rows) const
{
	if (!d->editable())
		return Refusal::Busy;
	if (!d->source.session)
		return Refusal::Session;
	const auto session = d->source.session();
	for (const auto& row : rows)
		if (row.session != session)
			return Refusal::Session;
	// Items of an earlier connection are never sent again; until they are
	// cleared nothing joins them, or the Batch could not be executed.
	for (const auto& row : d->model.rows())
		if (row.session != session)
			return Refusal::Previous;
	for (const auto& row : rows)
		if (row.operation != client::Operation::FieldRead && !d->permitted())
			return Refusal::Permission;
	return d->budget(rows.data(), qsizetype(rows.size()));
}

int DynamicBatch::itemLimit() const
{
	return d->limits() ? mostItems : 0;
}

std::optional<BatchSource::Limits> DynamicBatch::transferLimits() const
{
	return d->limits();
}

std::vector<BatchTransfer> DynamicBatch::transfers() const
{
	return d->shown();
}

int DynamicBatch::resumeFrom() const
{
	const auto& run = d->run;
	return run && !d->request && run->resume >= 0 && run->resume < count() && run->uids == d->uids() ? run->resume : -1;
}

namespace {
bool changes(const BatchRow& row)
{
	return row.operation != client::Operation::FieldRead;
}
// It may have run, and it did.
bool open(const BatchRow& row)
{
	return changes(row) && (unknown(row) || answeredInDoubt(row));
}
bool ranThere(const BatchRow& row)
{
	return changes(row) && !row.result.isEmpty() &&
	       (itemDone(row.result) || status_words::ranAndFailed(row.operation, std::uint8_t(row.result.value(QStringLiteral("dispatch")).toUInt()),
	                                                           std::uint8_t(row.result.value(QStringLiteral("endpointStatus")).toUInt())));
}
} // namespace

QString DynamicBatch::repeatWords(int from, bool asking) const
{
	const auto with = [asking](const QString& why, const char* question) { return asking ? why + QLatin1Char(' ') + batchSaid(question) : why; };
	const auto& rows = d->model.rows();
	// Execute Batch asks only about a run that did not end, or whose end is not
	// known: an item that changes the device and may have run, or items a stop
	// left unsent.
	if (from == -1) {
		if (std::none_of(rows.begin(), rows.end(), [&](const BatchRow& row) {
			    return row.status == QStringLiteral("NotSent") || open(row);
		    }))
			return {};
		from = 0;
	}
	if (from < 0 || from >= int(rows.size()))
		return {};
	// What a repeat can harm: a write, a Command or a Service that may have run
	// or did. A read repeats nothing but a read.
	std::vector<int> may, ran;
	for (int at = from; at < int(rows.size()); ++at) {
		const auto& row = rows[std::size_t(at)];
		if (open(row))
			may.push_back(at);
		else if (ranThere(row))
			ran.push_back(at);
	}
	if (may.empty()) {
		if (ran.empty())
			return {};
		return ran.size() == 1
		           ? batchSaid("Item %L1 already ran; executing from item %L2 runs it again.").arg(ran.front() + 1).arg(from + 1)
		           : batchSaid("Items %1 already ran; executing from item %L2 runs them again.").arg(numberNames(ran)).arg(from + 1);
	}
	// The unknown first.
	if (ran.empty())
		return may.size() == 1
		           ? with(batchSaid("Item %L1, %2, may already have run on the device.")
		                      .arg(may.front() + 1)
		                      .arg(rows[std::size_t(may.front())].name),
		                  "Send it again?")
		           : with(batchSaid("Items %1 may already have run on the device.").arg(numberNames(may)), "Send them again?");
	const auto first = may.size() == 1 ? batchSaid("Item %L1, %2, may already have run on the device")
	                                         .arg(may.front() + 1)
	                                         .arg(rows[std::size_t(may.front())].name)
	                                   : batchSaid("Items %1 may already have run on the device").arg(numberNames(may));
	return with(ran.size() == 1 ? batchSaid("%1, and item %L2 already ran.").arg(first).arg(ran.front() + 1)
	                            : batchSaid("%1, and items %2 already ran.").arg(first, numberNames(ran)),
	            "Send them again?");
}

QList<std::pair<int, QString>> DynamicBatch::changesFrom(int from, bool unasked) const
{
	QList<std::pair<int, QString>> out;
	const auto& rows = d->model.rows();
	for (int at = std::max(from, 0); at < int(rows.size()); ++at)
		if (const auto& row = rows[std::size_t(at)]; changes(row) && !(unasked && (open(row) || ranThere(row))))
			out.emplace_back(kindOf(row.operation), row.name);
	return out;
}

bool DynamicBatch::add(std::vector<BatchRow> rows)
{
	auto p = d;
	if (rows.empty() || refusal(rows) != Refusal::None)
		return false;
	p->lastSerial = 0;
	p->publishing = true;
	auto all = p->model.rows();
	const auto first = all.size();
	for (auto& row : rows) {
		row.request = QByteArray(row.request.constData(), row.request.size());
		if (row.line.isEmpty())
			row.line = requestLine(schema(), row.requestType, row.request, false, row.name);
		row.uid = p->nextUid++;
		row.schema = p->ownSchema();
		all.push_back(std::move(row));
	}
	p->selected = int(all.size()) - 1;
	p->responses.clear();
	p->clearItem();
	p->snapshot.invalidate();
	p->model.replace(std::move(all));
	p->showItem();
	p->status.clear();
	p->attention = false;
	p->finishPublication();
	p->recordAdded(first);
	p->signal();
	return true;
}

bool DynamicBatch::remove(int row)
{
	auto p = d;
	if (!p->editable() || row < 0 || row >= count())
		return false;
	p->lastSerial = 0;
	p->publishing = true;
	auto rows = p->model.rows();
	const auto taken = rows[std::size_t(row)];
	rows.erase(rows.begin() + row);
	p->selected = -1;
	p->responses.clear();
	p->clearItem();
	p->snapshot.invalidate();
	p->model.replace(std::move(rows));
	p->changedList();
	p->finishPublication();
	p->record(QCoreApplication::translate("DynamicBatch", "Remove %1 from the Batch").arg(taken.name),
	          {{Impl::key(taken), Impl::fragment(row, taken)}}, {});
	p->signal();
	return true;
}

bool DynamicBatch::removeMany(const QList<quint64>& uids, const QString& words)
{
	auto p = d;
	if (!p->editable() || uids.isEmpty())
		return false;
	QVariantMap before;
	std::vector<BatchRow> kept;
	const auto& held = p->model.rows();
	for (std::size_t at = 0; at < held.size(); ++at) {
		if (uids.contains(held[at].uid))
			before.insert(Impl::key(held[at]), Impl::fragment(int(at), held[at]));
		else
			kept.push_back(held[at]);
	}
	if (before.isEmpty())
		return false;
	p->lastSerial = 0;
	p->publishing = true;
	p->selected = -1;
	p->responses.clear();
	p->clearItem();
	p->snapshot.invalidate();
	p->model.replace(std::move(kept));
	p->changedList();
	p->finishPublication();
	p->record(words, std::move(before), {});
	p->signal();
	return true;
}

bool DynamicBatch::move(int row, int delta)
{
	if (delta != -1 && delta != 1)
		return false;
	return moveTo(row, row + delta);
}

bool DynamicBatch::moveTo(int row, int to)
{
	auto p = d;
	if (!p->editable() || row < 0 || row >= count() || to < 0 || to >= count() || to == row)
		return false;
	p->lastSerial = 0;
	p->publishing = true;
	auto rows = p->model.rows();
	const auto moved = rows[std::size_t(row)];
	rows.erase(rows.begin() + row);
	rows.insert(rows.begin() + to, moved);
	// The selection follows its item; the items between close up.
	if (p->selected == row)
		p->selected = to;
	else if (row < to && p->selected > row && p->selected <= to)
		--p->selected;
	else if (to < row && p->selected >= to && p->selected < row)
		++p->selected;
	p->model.replace(std::move(rows));
	p->changedList();
	p->finishPublication();
	// One item moved again within two seconds is one step; back where it
	// started, none. Only the moved item's place is kept: putting it back
	// moves the others back too.
	p->record(QCoreApplication::translate("DynamicBatch", "Move %1 to item %L2 in the Batch").arg(moved.name).arg(to + 1),
	          {{Impl::key(moved), Impl::fragment(row, moved)}}, {{Impl::key(moved), Impl::fragment(to, moved)}},
	          QStringLiteral("batch.move:") + Impl::key(moved));
	p->signal();
	return true;
}

DynamicBatch::Refusal DynamicBatch::duplicateRefusal(int row) const
{
	if (!d->editable())
		return Refusal::Busy;
	if (row < 0 || row >= count())
		return Refusal::Items;
	const auto& rows = d->model.rows();
	return refusal(std::span<const BatchRow>(&rows[std::size_t(row)], 1));
}

bool DynamicBatch::duplicate(int row)
{
	auto p = d;
	if (duplicateRefusal(row) != Refusal::None)
		return false;
	p->lastSerial = 0;
	p->publishing = true;
	auto rows = p->model.rows();
	// The item as it would be added: its request and line kept, nothing of a
	// run - not sent, no reply, no outcome.
	BatchRow copy = rows[std::size_t(row)];
	copy.uid = p->nextUid++;
	copy.status = QStringLiteral("Draft");
	copy.old = false;
	copy.response.clear();
	copy.answer.clear();
	copy.result.clear();
	copy.hasValue = false;
	copy.sent = QByteArray{};
	copy.at.clear();
	copy.request = QByteArray(copy.request.constData(), copy.request.size());
	const int at = row + 1;
	rows.insert(rows.begin() + at, copy);
	p->selected = at;
	p->responses.clear();
	p->clearItem();
	p->snapshot.invalidate();
	p->model.replace(std::move(rows));
	p->showItem();
	p->status.clear();
	p->attention = false;
	p->finishPublication();
	p->record(QCoreApplication::translate("DynamicBatch", "Duplicate %1 in the Batch").arg(copy.name), {},
	          {{Impl::key(copy), Impl::fragment(at, copy)}});
	p->signal();
	return true;
}

bool DynamicBatch::clear()
{
	auto p = d;
	if (p->request || p->publishing || p->model.changing() || p->responses.changing() || p->values.changing() ||
	    (p->blocked && p->blocked()))
		return false;
	p->lastSerial = 0;
	QVariantMap before;
	const auto& held = p->model.rows();
	for (std::size_t at = 0; at < held.size(); ++at)
		before.insert(Impl::key(held[at]), Impl::fragment(int(at), held[at]));
	p->publishing = true;
	p->selected = -1;
	p->responses.clear();
	p->clearItem();
	p->snapshot.invalidate();
	p->model.replace({});
	p->status.clear();
	p->attention = false;
	p->run.reset();
	p->finishPublication();
	if (!before.isEmpty())
		p->record(QCoreApplication::translate("DynamicBatch", "Clear the Batch"), std::move(before), {});
	p->signal();
	return true;
}

bool DynamicBatch::select(int row)
{
	auto p = d;
	if (p->request || p->publishing || p->model.changing() || p->responses.changing() || p->values.changing() || row < 0 ||
	    row >= count())
		return false;
	p->publishing = true;
	p->selected = row;
	p->showItem();
	p->finishPublication();
	p->signal();
	return true;
}

bool DynamicBatch::canExecute(int from) const
{
	const auto p = d;
	if (!p->editable() || from < 0 || from >= count() || !p->budgets(from) || !p->source.submit || !p->source.session)
		return false;
	const auto& rows = p->model.rows();
	for (auto at = std::size_t(from); at < rows.size(); ++at) {
		const auto& row = rows[at];
		if (row.session != p->source.session() || row.historical ||
		    (row.operation != client::Operation::FieldRead && !p->permitted()))
			return false;
	}
	// The items before it, kept as they ran, must be of this connection too.
	for (auto at = std::size_t(0); at < std::size_t(from); ++at)
		if (rows[at].session != p->source.session() || rows[at].historical)
			return false;
	return true;
}

bool DynamicBatch::execute(int from)
{
	auto p = d;
	if (!canExecute(from))
		return false;
	// Every value is held to its device's range before anything is sent: all
	// or nothing, the first item outside made current (VL-3b X1, the owner's
	// answer of 12 December 2026). Nothing went out, so no Log line.
	if (const auto schema = p->source.schema ? p->source.schema() : runtime::RuntimeSchema{}; schema.valid()) {
		const auto& rows = p->model.rows();
		for (auto at = std::size_t(from); at < rows.size(); ++at) {
			const auto& row = rows[at];
			if (row.request.isEmpty() || row.requestType == 0)
				continue;
			const auto outside = value_limits::firstOutside(
			    schema, row.name, row.requestType,
			    std::span<const std::byte>(reinterpret_cast<const std::byte*>(row.request.constData()),
			                               std::size_t(row.request.size())));
			if (!outside.found)
				continue;
			// The whole path: the item's, then the member's in it.
			const auto path = outside.row.isEmpty() ? row.name
			                  : outside.row.startsWith(QLatin1Char('[')) ? row.name + outside.row
			                                                           : row.name + QLatin1Char('.') + outside.row;
			p->status = QCoreApplication::translate("DynamicBatch", "Nothing was sent: item %1, %2 = %3. %4")
			                .arg(int(at) + 1)
			                .arg(path, outside.text, outside.refusal);
			p->attention = true;
			select(int(at));
			p->signal();
			return false;
		}
	}
	p->given = {};
	// The run's transfers: from the whole list's first item, made afresh; from
	// a later one, those shown before it kept - the one it falls in cut short
	// there - and the rest made afresh (BA-5).
	Impl::Run run;
	run.uids = p->uids();
	if (from > 0)
		for (auto kept : p->shown()) {
			if (kept.first >= from)
				break;
			if (kept.first + kept.count > from) {
				kept.count = from - kept.first;
				kept.end = BatchTransfer::End::Resume;
			}
			run.transfers.push_back(kept);
		}
	run.first = int(run.transfers.size());
	for (auto transfer : Impl::split(p->model.rows(), from, *p->limits())) {
		transfer.state = BatchTransfer::State::Waiting;
		run.transfers.push_back(transfer);
	}
	run.started = QDateTime::currentMSecsSinceEpoch();
	const auto previous = std::exchange(p->run, run);
	p->publishing = true;
	// The selected item's tables stay as they were while the Batch runs.
	const auto valuesShown = p->values.shownTexts();
	const auto responsesShown = p->responses.shownTexts();
	const bool valuesHeld = p->values.rowCount() > 0;
	// The items from on wait for their transfers; nothing is left of their last run.
	const auto before = p->model.rows();
	auto rows = before;
	for (auto at = std::size_t(from); at < rows.size(); ++at) {
		auto& row = rows[at];
		row.status = QStringLiteral("Waiting");
		row.old = false;
		row.sent = QByteArray();
		row.at.clear();
		row.result.clear();
		row.response.clear();
		row.hasValue = false;
	}
	p->model.replace(std::move(rows));
	const auto submitted = p->send(run.first);
	if (!submitted) {
		// Refused at once: the items stay as they were.
		p->model.replace(before);
		p->run = previous;
		p->status = statusText(submitted.status);
		p->attention = true;
		p->finishPublication();
		p->signal();
		return false;
	}
	p->responses.clear();
	p->clearItem();
	p->snapshot.invalidate();
	if (p->selected >= 0 && p->selected < int(p->model.rows().size())) {
		const auto& row = p->model.rows()[std::size_t(p->selected)];
		const auto schema = p->source.schema ? p->source.schema() : runtime::RuntimeSchema{};
		const bool field = row.operation == client::Operation::FieldRead ||
		                   row.operation == client::Operation::FieldWrite;
		const auto type = row.operation == client::Operation::FieldRead ? row.responseType : row.requestType;
		p->values.setTyped(row.operation != client::Operation::FieldRead);
		if (valuesHeld && schema.type(type))
			p->values.resetShape(schema, type, field ? ValueModel::Section::Value : ValueModel::Section::Request,
			                     valuesShown);
		if (row.operation == client::Operation::Service && schema.type(row.responseType))
			p->responses.resetShape(schema, row.responseType, ValueModel::Section::Response, responsesShown);
	}
	const auto sending = p->run->transfers[std::size_t(p->run->first)].count;
	p->status = p->run->transfers.size() > 1
	                ? batchSaid("Sending transfer %L1 of %L2…").arg(p->run->first + 1).arg(p->run->transfers.size())
	            : sending == 1 ? batchSaid("Sending 1 item in one request…")
	                           : batchSaid("Sending %L1 items in one request…").arg(sending);
	p->attention = false;
	p->finishPublication();
	p->signal();
	return true;
}

void DynamicBatch::poll()
{
	auto p = d;
	if (p->publishing || p->model.changing() || p->responses.changing() || p->values.changing())
		return;
	if (!p->request || !p->request->completion || !p->run)
		return;
	const auto request = p->request;
	const auto completion = std::move(*request->completion);
	p->publishing = true;
	const bool current = p->current() && p->source.storage == request->storage &&
	                     p->source.session && p->source.session() == request->session;
	auto& run = *p->run;
	const int at = request->transfer;
	const int total = int(run.transfers.size());
	auto& transfer = run.transfers[std::size_t(at)];
	const auto& sent = request->rows;
	bool checked = completion.count == int(sent.size());
	for (std::size_t i = 0; checked && i < sent.size(); ++i)
		checked = completion.rows[i].id == sent[i].id &&
		          completion.rows[i].operation == sent[i].operation;
	// A transfer with anything but reads changes the device. With no checked
	// outcome, what certainly never left is Not sent; the rest is Unknown.
	const bool mutating = std::any_of(sent.begin(), sent.end(), [](const BatchRow& row) {
		return row.operation != client::Operation::FieldRead;
	});
	const bool neverLeft = status_words::neverSent(completion.status, mutating);
	std::vector<int> lost;
	// The transfer's items in the list, found by uid; the others stay.
	auto rows = p->model.rows();
	for (std::size_t i = 0; i < sent.size(); ++i) {
		const auto place = std::size_t(transfer.first) + i;
		if (place >= rows.size() || rows[place].uid != request->uids[i])
			continue;
		auto& row = rows[place];
		row.response.clear();
		row.hasValue = false;
		row.result.clear();
		row.historical = !current;
		if (checked) {
			const auto& result = completion.rows[i];
			row.result = result.result;
			row.status = itemText(row.operation, row.result);
			const auto valueStatus = row.result.value(QStringLiteral("valueStatus")).toString();
			if (valueStatus == QStringLiteral("InvalidPayload"))
				row.status += QStringLiteral(" - invalid response value");
			else if (!current || valueStatus == QStringLiteral("Stale"))
				row.status += QStringLiteral(" - value is stale");
			if (current && result.hasValue) {
				row.response = result.payload;
				row.hasValue = true;
				if (row.operation == client::Operation::FieldRead)
					describeValue(p->source.schema ? p->source.schema() : runtime::RuntimeSchema{}, row);
			} else if (result.hasValue) {
				row.answer = result.payload;
			}
			row.lost = client::Status::Ok;
		} else {
			row.lost = completion.status;
			if (neverLeft) {
				row.status = QStringLiteral("NotSent");
				row.sent = QByteArray();
			} else {
				row.status = QStringLiteral("Unknown");
				lost.push_back(int(place));
			}
		}
	}
	const qint64 ended_ = completion.at > 0 ? completion.at : QDateTime::currentMSecsSinceEpoch();
	transfer.at = neverLeft ? 0 : ended_;
	p->model.replace(std::move(rows));
	p->request.reset();
	const bool whole = completion.status == client::Status::Ok && completion.succeeded && checked;
	// The transfer's first item not done: a refusal stops the run before the
	// next transfer (BA-5), which is not sent.
	int failedAt = -1;
	for (int row = transfer.first; row < transfer.first + transfer.count && row < p->model.rowCount(); ++row)
		if (failed(p->model.rows()[std::size_t(row)])) {
			failedAt = row;
			break;
		}
	const bool more = at + 1 < total;
	const bool stopping = more && (!whole || failedAt >= 0 || !current);
	transfer.state = neverLeft ? BatchTransfer::State::NotSent
	                 : !whole || stopping ? BatchTransfer::State::Stopped
	                                      : BatchTransfer::State::Done;
	const auto wholeWords = neverLeft ? statusText(completion.status)
	                        : whole   ? QString{}
	                                  : unknownRunWords(completion.status, mutating, lost);
	// Items with an unknown result, from this run or one before it, when the
	// words above do not name them.
	std::vector<int> unknownRows;
	if (whole)
		for (std::size_t i = 0; i < p->model.rows().size(); ++i)
			if (unknown(p->model.rows()[i]))
				unknownRows.push_back(int(i));
	// Whether the run ended here, and whether its words are said already.
	bool ended = true, said = stopping;
	if (stopping) {
		if (!current) {
			p->stop(at, batchSaid("Stopped after transfer %L1 of %L2: the connection ended").arg(at + 1).arg(total), -1);
		} else if (!whole) {
			p->stop(at, batchSaid("Stopped at transfer %L1 of %L2: %3").arg(at + 1).arg(total).arg(wholeWords),
			        transfer.first);
		} else {
			// What was not done in the transfer: one item named, two or three
			// of a kind by number, more counted.
			const auto& held = p->model.rows();
			std::vector<int> notDone;
			bool refused = true, ranThere = true;
			for (int row = transfer.first; row < transfer.first + transfer.count && row < int(held.size()); ++row)
				if (failed(held[std::size_t(row)])) {
					notDone.push_back(row);
					const auto outcome = why(held[std::size_t(row)]);
					refused = refused && outcome.refused;
					ranThere = ranThere && outcome.outcome == batchSaid("Failed");
				}
			const auto& row = held[std::size_t(failedAt)];
			const auto said = notDone.size() == 1 ? batchSaid("Item %L1, %2, %3.").arg(failedAt + 1).arg(row.name, why(row).sentence)
			                  : notDone.size() <= 3 && refused ? batchSaid("Items %1 were refused.").arg(numberNames(notDone))
			                  : notDone.size() <= 3 && ranThere ? batchSaid("Items %1 failed on the device.").arg(numberNames(notDone))
			                      : batchSaid("%L1 items were not done, the first is item %L2.")
			                            .arg(int(notDone.size()))
			                            .arg(failedAt + 1);
			p->stop(at, said, failedAt, true);
			// The refused item becomes the current one, its pane showing why:
			// on the next turn, as a click would choose it, never inside the
			// completion's publication.
			p->selectLater(p->model.rows()[std::size_t(failedAt)].uid);
		}
	} else if (more) {
		// The next transfer goes on the next turn of the event loop: the
		// session refuses a request made from inside its own completion
		// (Busy). Until then the Batch stays pending.
		p->queueSend(at + 1);
		said = true;
		ended = false;
		p->status = batchSaid("Sending transfer %L1 of %L2…").arg(at + 2).arg(total);
		p->attention = false;
	}
	// The values the item pane showed while it ran, for the cells that
	// changed: once its item's transfer is in, or the run is over. Between
	// transfers an item still waiting keeps its pane as Execute left it.
	// A stop that makes its refused item current leaves the pane to that
	// choice, on the next turn: never the waiting item's definition first.
	const bool selectedHere = p->selected >= transfer.first && p->selected < transfer.first + transfer.count;
	const bool choosing = stopping && current && whole && failedAt >= 0;
	if ((ended && !choosing) || selectedHere) {
		p->values.noteUpdate();
		p->responses.noteUpdate();
		p->showItem();
		p->values.dropUpdate();
		p->responses.dropUpdate();
	}
	if (said) {
		// Under way, or stopped: said above.
	} else if (total > 1) {
		// "Executed 14:02:11 in 3 transfers over 27 ms · 70 of 70 done · values
		// from different transfers are up to 21 ms apart" (BA-5).
		const auto& held = p->model.rows();
		int done = 0, first = -1;
		for (std::size_t i = 0; i < held.size(); ++i)
			if (itemDone(held[i].result))
				++done;
			else if (first < 0 && !held[i].result.isEmpty())
				first = int(i);
		qint64 low = 0, high = 0;
		for (const auto& each : run.transfers)
			if (each.at > 0) {
				low = low == 0 ? each.at : std::min(low, each.at);
				high = std::max(high, each.at);
			}
		const int ran = total - run.first;
		const auto end = QDateTime::fromMSecsSinceEpoch(ended_).toString(QStringLiteral("HH:mm:ss"));
		const auto over = std::max<qint64>(0, ended_ - run.started);
		QStringList parts{ran == 1 ? batchSaid("Executed %1 in 1 transfer over %L2 ms").arg(end).arg(over)
		                           : batchSaid("Executed %1 in %L2 transfers over %L3 ms").arg(end).arg(ran).arg(over),
		                  batchSaid("%L1 of %L2 done").arg(done).arg(int(held.size()))};
		if (!whole)
			parts << wholeWords;
		if (high > low)
			parts << batchSaid("values from different transfers are up to %L1 ms apart").arg(high - low);
		if (first >= 0)
			parts << batchSaid("item %L1 %2").arg(first + 1).arg(why(held[std::size_t(first)]).sentence);
		if (!unknownRows.empty())
			parts << unknownWords(unknownRows);
		p->status = parts.join(QStringLiteral(" · "));
		p->attention = !whole || first >= 0 || !unknownRows.empty();
	} else if (whole) {
		const auto& held = p->model.rows();
		int done = 0, first = -1;
		for (std::size_t i = 0; i < held.size(); ++i)
			if (itemDone(held[i].result))
				++done;
			else if (first < 0 && !held[i].result.isEmpty())
				first = int(i);
		const auto time = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
		p->status = batchSaid("Executed %1 · %L2 of %L3 done").arg(time).arg(done).arg(int(held.size()));
		if (first >= 0)
			p->status += batchSaid(" · item %L1 %2").arg(first + 1).arg(why(held[std::size_t(first)]).sentence);
		if (completion.valueStatus == QStringLiteral("InvalidPayload"))
			p->status += batchSaid(" · some values in the reply could not be read");
		if (!unknownRows.empty())
			p->status += QStringLiteral(" \u00b7 ") + unknownWords(unknownRows);
		p->attention = first >= 0 || !unknownRows.empty();
	} else {
		p->status = wholeWords;
		p->attention = true;
	}
	p->finishPublication();
	p->signal();
	// The run's end, once: not between its transfers.
	if (ended && p->finished)
		p->finished();
}

int DynamicBatch::count() const
{
	return int(d->model.rows().size());
}

int DynamicBatch::selection() const
{
	return d->selected;
}

QString DynamicBatch::status() const
{
	// Never empty: what to do with an empty Batch, and that it has not run.
	if (!d->status.isEmpty())
		return d->status;
	const auto& rows = d->model.rows();
	if (rows.empty())
		return batchSaid("Add Fields, Commands and Services; Execute Batch sends them in one request, in order.");
	// Until a run, and after the list changed, what acts is named (DD-2): a
	// drop may wait an hour for Execute.
	const auto total = int(rows.size());
	int commands = 0, services = 0, unsent = 0, stopped = 0, ran = 0;
	for (const auto& row : rows) {
		commands += row.operation == client::Operation::Command;
		services += row.operation == client::Operation::Service;
		const bool notSent = row.status == QStringLiteral("NotSent");
		stopped += notSent;
		unsent += notSent || row.sent.isNull();
		ran += !notSent && !row.sent.isNull();
	}
	QStringList acting;
	if (commands)
		acting << (commands == 1 ? batchSaid("runs 1 Command") : batchSaid("runs %L1 Commands").arg(commands));
	if (services)
		acting << (services == 1 ? batchSaid("calls 1 Service") : batchSaid("calls %L1 Services").arg(services));
	const auto sends = total == 1 ? batchSaid("Execute Batch sends it") : batchSaid("Execute Batch sends all %L1").arg(total);
	QStringList parts;
	std::vector<int> lost;
	for (std::size_t i = 0; i < rows.size(); ++i)
		if (unknown(rows[i]))
			lost.push_back(int(i));
	if (stopped > 0) {
		parts << batchSaid("The list changed since the run stopped")
		      << batchSaid("%L1 of %L2 items not sent").arg(unsent).arg(total);
	} else if (ran > 0 && unsent > 0) {
		parts << batchSaid("%L1 of %L2 items not executed yet").arg(unsent).arg(total);
		parts << (acting.isEmpty() ? sends : sends + QStringLiteral(": ") + acting.join(QStringLiteral(", ")));
	} else if (ran > 0) {
		parts << batchSaid("The list changed since the run") << sends;
	} else {
		parts << batchSaid("Not executed yet") << acting;
	}
	if (!lost.empty())
		parts << capitalised(unknownWords(lost));
	// Not one instant (BA-5): said before a run, and with items still to run.
	if (d->shown().size() > 1 && stopped == 0 && (ran == 0 || unsent > 0))
		parts << batchSaid("values from different transfers are read at different moments");
	return parts.join(QStringLiteral(" \u00b7 "));
}

bool DynamicBatch::attention() const
{
	return d->attention;
}

DynamicBatch::Told DynamicBatch::told() const
{
	Told out;
	if (!d->run || d->run->first >= int(d->run->transfers.size()))
		return out;
	const auto& rows = d->model.rows();
	const auto from = std::size_t(d->run->transfers[std::size_t(d->run->first)].first);
	const auto current = schema();
	// Without units, as the Log has every value: what was sent, as the "+" row takes it.
	const auto plain = [&current](const BatchRow& row, quint32 type, const QByteArray& bytes) {
		return requestLine(current.valid() || !row.schema ? current : row.schema->schema, type, bytes, false, {});
	};
	int done = 0, accepted = 0, unread = 0, refused = 0, failedThere = 0, lost = 0, unsent = 0;
	for (auto at = from; at < rows.size(); ++at) {
		const auto& row = rows[at];
		out.changes = out.changes || row.operation != client::Operation::FieldRead;
		if (pending())
			continue;
		auto line = row.name;
		if (const auto sent = plain(row, row.requestType, row.request); !sent.isEmpty())
			line += (row.operation == client::Operation::FieldWrite && !sent.contains(QLatin1Char('=')) ? QStringLiteral(" = ") : QStringLiteral(" ")) + sent;
		QString words;
		bool sent = false, noReply = false;
		const auto code = [&row](const char* of) { return std::uint8_t(row.result.value(QLatin1StringView(of)).toUInt()); };
		if (itemDone(row.result) && row.result.value(QStringLiteral("valueStatus")) == QStringLiteral("InvalidPayload")) {
			// Done, as the status line counts it, and what came of it is not known.
			++done;
			++unread;
			sent = true;
			words = row.operation == client::Operation::FieldRead ? batchSaid("read · the reply could not be read")
			                                                      : batchSaid("called · the reply could not be read");
		} else if (failed(row)) {
			const auto end = status_words::notDone(static_cast<client::Status>(code("status")), row.operation, code("dispatch"), code("endpointStatus"), row.name);
			++(end.outcome == Outcome::Unknown                                                         ? lost
			   : status_words::ranAndFailed(row.operation, code("dispatch"), code("endpointStatus")) ? failedThere
			                                                                                          : refused);
			sent = end.outcome == Outcome::Unknown;
			noReply = client::Status(code("status")) == client::Status::OutcomeUnknown;
			words = end.words;
		} else if (row.status == QStringLiteral("Unknown")) {
			++lost;
			sent = noReply = true;
			words = batchSaid("not confirmed · %1").arg(why(row).words);
		} else if (!itemDone(row.result)) {
			++unsent;
			const auto reason = row.lost == client::Status::Ok ? QString{} : why(row).words;
			words = reason.isEmpty() ? batchSaid("not sent") : batchSaid("not sent · %1").arg(reason);
		} else {
			++done;
			sent = true;
			if (row.result.value(QStringLiteral("accepted")).toBool()) {
				++accepted;
				words = batchSaid("accepted · not confirmed finished");
			} else if (row.operation == client::Operation::FieldRead) {
				words = row.shown.isEmpty() ? batchSaid("read") : batchSaid("read %1").arg(row.shown);
			} else if (row.operation == client::Operation::Service) {
				if (const auto answer = plain(row, row.responseType, row.response); !answer.isEmpty())
					line += QStringLiteral(" → ") + answer;
				words = batchSaid("called");
			} else {
				words = row.operation == client::Operation::Command ? batchSaid("executed") : batchSaid("written");
			}
		}
		if (sent && row.operation != client::Operation::FieldRead)
			out.sent << sent_change::map(kindOf(row.operation), row.name, line.mid(row.name.size()).trimmed(), noReply);
		out.items << line + QStringLiteral("  ") + words;
	}
	const auto count = int(rows.size() - from);
	if (pending()) {
		out.text = count == 1 ? batchSaid("sending 1 item…") : batchSaid("sending %L1 items…").arg(count);
		return out;
	}
	QStringList parts{batchSaid("%L1 of %L2 done").arg(done).arg(count)};
	const auto say = [&parts](int number, const QString& words) {
		if (number > 0)
			parts << words.arg(number);
	};
	say(accepted, batchSaid("%L1 accepted, not confirmed finished"));
	say(unread, batchSaid("%L1 with a reply that could not be read"));
	say(refused, batchSaid("%L1 refused"));
	say(failedThere, batchSaid("%L1 failed"));
	say(lost, batchSaid("%L1 not confirmed"));
	say(unsent, batchSaid("%L1 not sent"));
	out.text = parts.join(QStringLiteral(" · "));
	out.outcome = refused + failedThere + unsent > 0 ? Outcome::Refused
	              : lost + unread > 0                ? Outcome::Unknown
	              : accepted > 0                     ? Outcome::Accepted
	                                                 : Outcome::Done;
	return out;
}

QString DynamicBatch::responseEndpoint() const
{
	return d->selected >= 0 && d->selected < count()
	           ? d->model.rows()[std::size_t(d->selected)].name
	           : QString{};
}

BatchListModel* DynamicBatch::model() const
{
	return &d->model;
}

ValueModel* DynamicBatch::responses() const
{
	return &d->responses;
}

ValueModel* DynamicBatch::values() const
{
	return &d->values;
}

const BatchRow* DynamicBatch::selectedRow() const
{
	return d->selected >= 0 && d->selected < count() ? &d->model.rows()[std::size_t(d->selected)] : nullptr;
}

bool DynamicBatch::canEdit() const
{
	return d->rowEditable(d->selected) && d->editor.current();
}

bool DynamicBatch::setScalarText(const QModelIndex& index, const QString& text)
{
	auto p = d;
	if (!canEdit())
		return false;
	const auto node = p->values.node(index);
	if (!node)
		return false;
	const auto info = p->editor.info(node.value);
	if (!info)
		return false;
	bool parsed = false;
	const auto status = detail::setScalarText(p->editor, node.value, info.value.code, text, parsed);
	if (!parsed || status != runtime::Status::Ok)
		return false;
	std::array<std::byte, 4096> out{};
	const auto copied = p->editor.copyDraft(out);
	if (!copied)
		return false;
	const QByteArray bytes(reinterpret_cast<const char*>(out.data()), qsizetype(copied.value));
	p->values.updateScalar(index);
	p->given = {};
	const auto at = p->selected;
	const auto uid = p->model.rows()[std::size_t(at)].uid;
	const auto name = p->values.data(index, ValueModel::NameRole).toString();
	return p->putRequest(at, bytes,
	                     QCoreApplication::translate("DynamicBatch", "Set %1 of item %L2").arg(name).arg(at + 1),
	                     QStringLiteral("batch.request/%1/%2/%3").arg(uid).arg(index.internalId()).arg(p->editSerial));
}

void DynamicBatch::closeValue()
{
	++d->editSerial;
}

QVariantMap DynamicBatch::defaultsUnder(const QString& row) const
{
	const auto* item = selectedRow();
	// A read takes nothing.
	if (!item || item->requestType == 0)
		return ValueModel::Defaults{}.map(0);
	auto found = d->values.defaultsUnder(row);
	if (!canEdit()) {
		found.known = false;
		found.away.clear();
	}
	return found.map(d->defaultsReplaced());
}

int DynamicBatch::resetDefaultsUnder(const QString& row)
{
	auto p = d;
	const auto* item = selectedRow();
	if (!canEdit() || !item || item->requestType == 0)
		return 0;
	QVector<QPersistentModelIndex> set;
	for (const auto& value : p->values.defaultsUnder(row).away) {
		const auto index = p->values.indexOfPath(value.path);
		const auto node = p->values.node(index);
		if (!node)
			continue;
		const auto info = p->editor.info(node.value);
		if (!info)
			continue;
		bool parsed = false;
		if (detail::setScalarText(p->editor, node.value, info.value.code, value.defaultText, parsed) == runtime::Status::Ok &&
		    parsed)
			set.append(QPersistentModelIndex(index));
	}
	if (set.isEmpty())
		return 0;
	std::array<std::byte, 4096> out{};
	const auto copied = p->editor.copyDraft(out);
	if (!copied)
		return 0;
	const QByteArray bytes(reinterpret_cast<const char*>(out.data()), qsizetype(copied.value));
	for (const auto& index : std::as_const(set))
		p->values.updateScalar(index);
	const auto at = p->selected;
	const auto& held = p->model.rows()[std::size_t(at)];
	const auto uid = held.uid;
	const auto before = QByteArray(held.request.constData(), held.request.size());
	const auto words = set.size() == 1
	    ? QCoreApplication::translate("DynamicBatch", "Reset %1 of item %L2 to its default")
	          .arg(p->values.data(set.front(), ValueModel::NameRole).toString()).arg(at + 1)
	    : QCoreApplication::translate("DynamicBatch", "Reset %Ln values of item %L1 to their defaults", "", int(set.size()))
	          .arg(at + 1);
	p->lastSerial = 0;
	if (!p->putRequest(at, bytes, words, QStringLiteral("batch.request/%1/defaults/%2").arg(uid).arg(++p->editSerial)))
		return 0;
	p->given = {uid, before, bytes, int(set.size()), p->lastSerial};
	return int(set.size());
}

int DynamicBatch::takeBackDefaults()
{
	auto p = d;
	const int count = p->defaultsReplaced();
	if (count == 0 || !canEdit())
		return 0;
	const auto given = std::exchange(p->given, {});
	if (given.serial != 0)
		return p->history->undo() ? count : 0;
	if (!p->putRequest(p->selected, given.before, {}, {}))
		return 0;
	p->showItem();
	p->signal();
	return count;
}

bool DynamicBatch::setRequest(int row, const QByteArray& bytes)
{
	auto p = d;
	if (!p->rowEditable(row))
		return false;
	const auto uid = p->model.rows()[std::size_t(row)].uid;
	if (!p->putRequest(row, bytes,
	                   QCoreApplication::translate("DynamicBatch", "Set the values of item %L1").arg(row + 1),
	                   QStringLiteral("batch.request/%1/all/%2").arg(uid).arg(++p->editSerial)))
		return false;
	if (p->selected == row)
		p->showItem();
	p->signal();
	return true;
}

bool DynamicBatch::replace(int row, BatchRow value, const QString& words)
{
	auto p = d;
	if (!p->rowEditable(row))
		return false;
	const auto before = p->model.rows()[std::size_t(row)];
	value.uid = before.uid;
	value.request = QByteArray(value.request.constData(), value.request.size());
	value.line = requestLine(schema(), value.requestType, value.request, false, value.name);
	value.schema = p->ownSchema();
	p->publishing = true;
	p->model.update(row, value);
	p->selected = row;
	p->showItem();
	p->finishPublication();
	p->record(words, {{Impl::key(before), Impl::fragment(row, before)}}, {{Impl::key(value), Impl::fragment(row, value)}});
	p->signal();
	return true;
}

QString DynamicBatch::lineOf(const runtime::RuntimeSchema& schema, TypeId type, const QByteArray& bytes, bool scalarsOnly)
{
	return requestLine(schema, type, bytes, scalarsOnly, {});
}
} // namespace telemetry::ux
