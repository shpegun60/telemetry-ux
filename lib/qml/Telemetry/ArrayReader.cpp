/*
 * @file ArrayReader.cpp
 * @brief Reads a session's arrays, each whole and once for everyone.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ArrayReader.hpp"
#include <Telemetry/UX/StatusWords.hpp>
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include <Telemetry/UX/WatchSource.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <algorithm>
#include <utility>

namespace telemetry::ux {
namespace {
QString said(const char* text)
{
	return QCoreApplication::translate("TelemetryArray", text);
}

// Since the first asking, never 0: 0 is "not asked yet".
qint64 nowMs()
{
	static const QElapsedTimer clock = [] {
		QElapsedTimer begun;
		begun.start();
		return begun;
	}();
	return clock.elapsed() + 1;
}

// The numbers' own type when this is an array of them; null when it is not.
const runtime::RuntimeType* elementOf(const runtime::RuntimeSchema& schema, const runtime::RuntimeType* type)
{
	const auto* element = type && type->kind == TypeKind::Array ? schema.type(type->relatedTypeId) : nullptr;
	if (element && element->kind == TypeKind::Enum)
		element = schema.type(element->relatedTypeId);
	return element && element->kind == TypeKind::Scalar && element->wireBytes ? element : nullptr;
}

std::uint64_t bitsAt(const QByteArray& bytes, qsizetype at, std::uint32_t width)
{
	std::uint64_t bits = 0;
	for (std::uint32_t byte = 0; byte < width; ++byte)
		bits |= std::uint64_t(static_cast<unsigned char>(bytes[at + qsizetype(byte)])) << (8 * byte);
	return bits;
}
} // namespace

ArrayReader::ArrayReader(TelemetrySession& session) : session_(session)
{
	timer_.setSingleShot(true);
	timer_.setTimerType(Qt::PreciseTimer);
	connect(&timer_, &QTimer::timeout, this, [this] { look(); });
	connect(&session_, &TelemetrySession::stateChanged, this, [this] { later(); });
	// A new admission is a new device: what was asked of the one before is not waited for.
	connect(session_.connection(), &integration::qt::ConnectionSession::admissionChanged, this, [this] { later(); });
}

TelemetryArray::State ArrayReader::add(TelemetryArray& array)
{
	auto& entry = entries_[array.path()];
	entry.arrays.append(&array);
	later();
	return entry.state;
}

void ArrayReader::remove(TelemetryArray& array)
{
	const auto at = entries_.find(array.path());
	if (at == entries_.end())
		return;
	at->arrays.removeAll(&array);
	if (at->arrays.isEmpty())
		entries_.erase(at);
}

void ArrayReader::later()
{
	if (std::exchange(queued_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		queued_ = false;
		look();
	});
}

// Asks for what is due; wakes for what is due next.
void ArrayReader::look()
{
	const QPointer<ArrayReader> alive(this);
	const auto paths = entries_.keys();
	if (!session_.connected()) {
		for (const auto& path : paths) {
			const auto at = entries_.find(path);
			if (at == entries_.end())
				continue;
			at->asked.reset();
			at->begunMs = 0;
			at->state.available = false;
			at->state.status = Status::NoDevice;
			at->state.problem = said("No device is connected.");
			tell(path);
			if (!alive)
				return;
		}
		return;
	}
	// A close that waits for the line to go quiet: nothing new is asked.
	if (readsHeld(session_.connection()))
		return;
	const auto now = nowMs();
	const auto storage = session_.connection()->storage();
	for (auto& entry : entries_)
		if (entry.asked && entry.asked->storage != storage) {
			// Asked of a connection that is gone: its answer is dropped, and this asked again.
			entry.asked.reset();
			entry.begunMs = 0;
		}
	qint64 next = -1;
	const auto wake = [&next](qint64 after) { next = next < 0 ? after : std::min(next, after); };
	for (const auto& path : paths) {
		auto at = entries_.find(path);
		if (at == entries_.end() || at->asked)
			continue;
		int interval = 0;
		for (const auto& array : std::as_const(at->arrays))
			if (array)
				interval = interval ? std::min(interval, array->interval()) : array->interval();
		const auto due = at->begunMs ? at->begunMs + interval : now;
		if (due > now) {
			wake(due - now);
			continue;
		}
		at->begunMs = now;
		ask(path, *at);
		// Refused: it names no array, or the queue is full. Asked again at its pace.
		if (!at->asked)
			wake(interval);
		tell(path);
		if (!alive)
			return;
	}
	if (next >= 0)
		timer_.start(int(std::max<qint64>(1, next)));
}

void ArrayReader::ask(const QString& path, Entry& entry)
{
	const auto storage = session_.connection()->storage();
	const auto endpoint = session_.connection()->endpoint(path);
	const auto refuse = [&entry](const QString& why, Status status = Status::NoSuchPath) {
		entry.state.available = false;
		entry.state.status = status;
		entry.state.problem = why;
	};
	if (!storage || !endpoint)
		return refuse(said("This device has no %1.").arg(path));
	if (endpoint.category() != descriptor::Category::Field)
		return refuse(said("%1 is called, not read.").arg(path));
	const auto utf8 = path.toUtf8();
	const std::string_view name(utf8.constData(), std::size_t(utf8.size()));
	const auto found = storage->schema.limits(name);
	const auto* type = found ? storage->schema.type(found.value.type) : nullptr;
	if (!elementOf(storage->schema, type))
		return refuse(said("%1 is no array of numbers.").arg(path));
	const auto facts = value_limits::facts(storage->schema, name);
	entry.state.unit = facts.unit;
	entry.state.low = facts.range ? QVariant(value_limits::numberOf(facts.low, facts.number)) : QVariant{};
	entry.state.high = facts.range ? QVariant(value_limits::numberOf(facts.high, facts.number)) : QVariant{};
	const auto reply = std::make_shared<Reply>();
	reply->to = this;
	reply->path = path;
	reply->type = type->id;
	reply->storage = storage;
	const auto submitted = endpoint.read([reply](const integration::dynamic::DynamicResult& result) noexcept {
		reply->operation = result.operation;
		reply->operation.payload = {};
		if (result.hasValue())
			if (const auto bytes = result.value.bytes()) {
				reply->bytes = QByteArray(reinterpret_cast<const char*>(bytes.value.data()), qsizetype(bytes.value.size()));
				reply->held = true;
			}
		// The session is in the middle of its work: taken after it.
		if (reply->to)
			QTimer::singleShot(0, reply->to.data(), [reply] { reply->to->answered(reply); });
	});
	if (!submitted)
		return refuse(status_words::why(submitted.status), Status::Failed);
	entry.asked = reply;
	// Nothing is wrong any more; the numbers come with the answer.
	if (entry.state.status != Status::Ok && entry.state.status != Status::Failed) {
		entry.state.status = Status::Waiting;
		entry.state.problem.clear();
	}
}

void ArrayReader::answered(const std::shared_ptr<Reply>& reply)
{
	const auto at = entries_.find(reply->path);
	if (at == entries_.end() || at->asked != reply)
		return;
	at->asked.reset();
	const auto storage = session_.connected() ? session_.connection()->storage() : nullptr;
	if (reply->storage != storage) {
		// Another admission's answer is no number of this device's.
		later();
		return;
	}
	const auto* type = storage ? storage->schema.type(reply->type) : nullptr;
	const auto* element = storage ? elementOf(storage->schema, type) : nullptr;
	if (reply->held && element && reply->bytes.size() == qsizetype(type->elementCount) * qsizetype(element->wireBytes)) {
		QList<double> values(type->elementCount);
		for (qsizetype index = 0; index < values.size(); ++index)
			values[index] = value_limits::numberOf(bitsAt(reply->bytes, index * qsizetype(element->wireBytes), element->wireBytes),
			                                       element->scalarCode);
		at->state.values = std::move(values);
		at->state.available = true;
		at->state.status = Status::Ok;
		at->state.problem.clear();
		++at->state.reading;
	} else {
		at->state.available = false;
		at->state.status = Status::Failed;
		const auto& operation = reply->operation;
		const auto why = status_words::why(operation.status, operation.operation, operation.dispatch, operation.endpointStatus);
		at->state.problem = why.isEmpty() ? said("The device's answer could not be read.") : why;
	}
	const QPointer<ArrayReader> alive(this);
	tell(reply->path);
	if (alive)
		later();
}

// A handler of one may destroy another, move it or end the session.
void ArrayReader::tell(const QString& path)
{
	const auto at = entries_.constFind(path);
	if (at == entries_.cend())
		return;
	const QPointer<ArrayReader> alive(this);
	const auto state = at->state;
	const auto arrays = at->arrays;
	for (const auto& array : arrays) {
		if (array && array->reader_ == alive && array->path_ == path)
			array->take(state);
		if (!alive)
			return;
	}
}

} // namespace telemetry::ux
