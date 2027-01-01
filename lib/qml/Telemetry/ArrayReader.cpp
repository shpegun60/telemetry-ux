/*
 * @file ArrayReader.cpp
 * @brief Reads a session's arrays, each whole and once for everyone.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ArrayReader.hpp"
#include <Telemetry/UX/NumberArrays.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include <Telemetry/UX/WatchSource.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QLocale>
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

// Nothing is wrong with the request: there is no room for it this moment.
bool full(client::Status status)
{
	return status == client::Status::QueueFull || status == client::Status::PayloadFull || status == client::Status::Busy;
}

std::uint64_t bitsAt(const QByteArray& bytes, qsizetype at, std::uint32_t width)
{
	std::uint64_t bits = 0;
	for (std::uint32_t byte = 0; byte < width; ++byte)
		bits |= std::uint64_t(static_cast<unsigned char>(bytes[at + qsizetype(byte)])) << (8 * byte);
	return bits;
}
} // namespace

ArrayReader::ArrayReader(TelemetrySession& session)
    : session_(session), turns_([this](const void* line, std::vector<LineTurn>& out) {
	      int shortest = -1;
	      for (const auto& entry : std::as_const(entries_))
		      if (const int interval = entry.interval(); interval >= 0)
			      shortest = shortest < 0 ? interval : std::min(shortest, interval);
	      const auto* connection = session_.connection();
	      if (!session_.connected() || connection->storage().get() != line || (shortest < 0 && !out_))
		      return;
	      const bool now = out_ || queued_ || !timer_.isActive();
	      out.push_back({now ? 0 : LineTurns::nowNs() + qint64(timer_.remainingTime()) * 1000000, shortest, 0, 0});
      })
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

int ArrayReader::Entry::interval() const
{
	int shortest = -1;
	for (const auto& array : arrays)
		if (array && array->active())
			shortest = shortest < 0 ? array->interval() : std::min(shortest, array->interval());
	return shortest;
}

const TelemetryArray::State& ArrayReader::state(const QString& path)
{
	return entries_[path].state;
}

// Asks for what is due; wakes for what is due next.
void ArrayReader::look()
{
	const QPointer<ArrayReader> alive(this);
	const auto storage = session_.connected() ? session_.connection()->storage() : nullptr;
	// Asked of a connection that is gone: its answer is dropped, and it is asked again.
	if (out_ && out_->storage != storage) {
		out_.reset();
		freeMs_ = 0;
	}
	for (auto& entry : entries_)
		if (entry.asked && entry.asked != out_) {
			entry.asked.reset();
			entry.begunMs = 0;
		}
	// The one that has waited longest goes first, so that none is left out.
	auto paths = entries_.keys();
	std::sort(paths.begin(), paths.end(),
	          [this](const QString& one, const QString& other) { return entries_[one].begunMs < entries_[other].begunMs; });
	if (!session_.connected()) {
		for (const auto& path : std::as_const(paths)) {
			const auto at = entries_.find(path);
			if (at == entries_.end())
				continue;
			at->begunMs = 0;
			at->state.available = false;
			at->state.status = Status::NoDevice;
			at->state.problem = session_.absence();
			tell(path);
			if (!alive)
				return;
		}
		return;
	}
	// A close that waits for the line to go quiet: nothing new is asked.
	if (!storage || readsHeld(session_.connection()))
		return;
	const auto now = nowMs();
	qint64 next = -1;
	const auto wake = [&next](qint64 after) { next = next < 0 ? after : std::min(next, after); };
	for (const auto& path : std::as_const(paths)) {
		const auto at = entries_.find(path);
		if (at == entries_.end() || at->asked)
			continue;
		const int interval = at->interval();
		if (interval < 0) {
			// Nobody wants it now. A device is there again, whatever was said of the one before.
			if (at->state.status == Status::NoDevice) {
				at->state.status = Status::Idle;
				at->state.problem.clear();
				tell(path);
			}
		} else if (const auto due = std::max(at->begunMs ? at->begunMs + interval : now, freeMs_); due > now) {
			wake(due - now);
		} else if (!known(path, *at, storage)) {
			// It names no array. Said again at its pace: another device may have one there.
			at->begunMs = now;
			wake(interval);
			tell(path);
		} else {
			// Nothing is wrong any more; the numbers come with the answer.
			if (at->state.status != Status::Ok && at->state.status != Status::Failed) {
				at->state.status = Status::Waiting;
				at->state.problem.clear();
			}
			if (!out_) {
				ask(path, *at, storage);
				if (!at->asked)
					wake(interval);
			}
			tell(path);
		}
		if (!alive)
			return;
	}
	if (next >= 0)
		timer_.start(int(std::max<qint64>(1, next)));
}

bool ArrayReader::known(const QString& path, Entry& entry, const Storage& storage) const
{
	const auto refuse = [&entry](const QString& why) {
		entry.state.available = false;
		entry.state.status = Status::NoSuchPath;
		entry.state.problem = why;
		return false;
	};
	const auto endpoint = session_.connection()->endpoint(path);
	if (!endpoint)
		return refuse(said("This device has no %1.").arg(path));
	if (endpoint.category() != descriptor::Category::Field)
		return refuse(said("%1 is called, not read.").arg(path));
	const auto utf8 = path.toUtf8();
	const std::string_view name(utf8.constData(), std::size_t(utf8.size()));
	const auto& schema = storage->schema;
	const auto target = schema.resolvePath(name);
	const auto* type = target ? schema.type(target.value.handle.leafType()) : nullptr;
	if (!number_arrays::elementOf(schema, type)) {
		const auto* row = type && type->kind == TypeKind::Array ? schema.type(type->relatedTypeId) : nullptr;
		if (number_arrays::elementOf(schema, row))
			return refuse(said("%1 is a matrix of %2 rows. Each row is an array: %1[0].").arg(path, QLocale().toString(type->elementCount)));
		return refuse(said("%1 is no array of numbers.").arg(path));
	}
	if (!(target.value.endpoint->capabilities & static_cast<std::uint8_t>(descriptor::Capability::Readable)))
		return refuse(said("%1 can be written, not read.").arg(path));
	const auto facts = value_limits::facts(schema, name);
	entry.state.unit = facts.unit;
	entry.state.low = facts.range ? QVariant(value_limits::numberOf(facts.low, facts.number)) : QVariant{};
	entry.state.high = facts.range ? QVariant(value_limits::numberOf(facts.high, facts.number)) : QVariant{};
	entry.type = type->id;
	return true;
}

void ArrayReader::ask(const QString& path, Entry& entry, const Storage& storage)
{
	const auto reply = std::make_shared<Reply>();
	reply->to = this;
	reply->path = path;
	reply->type = entry.type;
	reply->storage = storage;
	reply->begunMs = nowMs();
	const auto submitted =
	    session_.connection()->endpoint(path).read([reply](const integration::dynamic::DynamicResult& result) noexcept {
		    reply->at = QDateTime::currentDateTime();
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
	if (submitted) {
		entry.begunMs = reply->begunMs;
		entry.asked = out_ = reply;
	} else if (!full(submitted.status)) {
		entry.begunMs = reply->begunMs;
		entry.state.available = false;
		entry.state.status = Status::Failed;
		entry.state.problem = said("Couldn't read: %1.").arg(status_words::why(submitted.status));
	}
}

void ArrayReader::answered(const std::shared_ptr<Reply>& reply)
{
	// Of a connection before this one, and given up already.
	if (out_ != reply)
		return;
	out_.reset();
	const auto storage = session_.connected() ? session_.connection()->storage() : nullptr;
	// It had the line this long, whatever came of it.
	const auto now = nowMs();
	freeMs_ = reply->storage == storage ? now + (now - reply->begunMs) : 0;
	later();
	const auto at = entries_.find(reply->path);
	if (at == entries_.end() || at->asked != reply)
		return;
	at->asked.reset();
	// Another admission's answer is no number of this device's.
	if (reply->storage != storage)
		return;
	const auto* type = storage ? storage->schema.type(reply->type) : nullptr;
	const auto* element = storage ? number_arrays::elementOf(storage->schema, type) : nullptr;
	if (reply->held && element && reply->bytes.size() == qsizetype(type->elementCount) * qsizetype(element->wireBytes)) {
		QList<double> values(type->elementCount);
		for (qsizetype index = 0; index < values.size(); ++index)
			values[index] = value_limits::numberOf(bitsAt(reply->bytes, index * qsizetype(element->wireBytes), element->wireBytes),
			                                       element->scalarCode);
		at->state.values = std::move(values);
		at->state.bytes = reply->bytes;
		at->state.width = element->wireBytes;
		at->state.code = element->scalarCode;
		at->state.readAt = reply->at;
		at->state.available = true;
		at->state.status = Status::Ok;
		at->state.problem.clear();
		++at->state.reading;
	} else {
		at->state.available = false;
		at->state.status = Status::Failed;
		const auto& operation = reply->operation;
		const auto why = status_words::why(operation.status, operation.operation, operation.dispatch, operation.endpointStatus);
		at->state.problem = why.isEmpty() ? said("The device's answer could not be read.") : said("Couldn't read: %1.").arg(why);
	}
	tell(reply->path);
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
			array->active() ? array->take(state) : array->rest(state);
		if (!alive)
			return;
	}
}

} // namespace telemetry::ux
