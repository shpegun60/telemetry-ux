/*
 * @file ValueReader.cpp
 * @brief The one typed reader behind everything that shows a session's values.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "ValueReader.hpp"
#include <Telemetry/UX/StatusWords.hpp>
#include <wire/ReadManyWire.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <algorithm>
#include <cstring>
#include <utility>

namespace telemetry::ux {
namespace {
QString said(const char* text)
{
	return QCoreApplication::translate("TelemetryField", text);
}

WatchKey keyOf(const WatchFrameRow& row)
{
	return WatchKey{row.id} | WatchKey{row.leaf} << 32;
}

// Why a row has no value, "" when it has one.
QString failureOf(const WatchFrame& frame, const WatchFrameRow& row)
{
	if (row.value.size && row.value.size == row.value.type.width)
		return {};
	const auto why = status_words::why(client::Status(frame.native.client), client::Operation::FieldRead,
	                                   std::uint8_t(frame.native.dispatch), std::uint8_t(frame.native.endpoint));
	if (!why.isEmpty())
		return why;
	using Item = protocol::encoded::read_many::ItemStatus;
	const auto item = frame.operation == WatchOperation::ReadMany ? Item(row.itemStatus) : Item::Ok;
	return item == Item::Unavailable ? said("The device has no value of it now.")
	       : item == Item::ReadError ? said("The device could not read it.")
	                                 : said("The device gave no value.");
}

// The client's queue is full, or a panel's own operation holds it: it passes.
bool passes(client::Status status)
{
	return status == client::Status::QueueFull || status == client::Status::PayloadFull || status == client::Status::Busy;
}
constexpr int soonMs = 10;
} // namespace

// The values polled at one interval.
class ValueReader::Lane final : public ReadingTurn {
public:
	Lane(ValueReader& reader, int interval) : reader_(reader), interval_(interval), list_(&reader)
	{
		list_.setPushAllowed(false);
		list_.setNotify(
		    [this] {
			    // Stopped by a read that failed while the device is there: begun
			    // again at its pace.
			    if (begun_ && !list_.active() && !resting_) {
				    resting_ = true;
				    QTimer::singleShot(std::max(soonMs, interval_), &reader_, &ValueReader::later);
			    }
		    },
		    [] { return false; });
		list_.setCompletionObserver([this](const WatchFrame& frame) {
			reader_.arrived(frame);
			// Last: what shows it there may end all of this.
			reader_.host_.read(frame);
		});
		reader_.host_.add(*this);
	}

	~Lane() override
	{
		reader_.host_.remove(*this);
		// Whatever is still on its way ends without this.
		list_.setNotify({}, {});
		list_.setCompletionObserver({});
	}

	// Polls these and no others; false when it has to be asked again.
	bool hold(const QHash<WatchKey, WatchEntry>& wanted)
	{
		const auto held = list_.held();
		QSet<WatchKey> gone;
		for (const auto key : held)
			if (!wanted.contains(key))
				gone.insert(key);
		if (!gone.isEmpty() && list_.removeMany(gone).isEmpty())
			return false;
		QVector<WatchEntry> added;
		for (auto it = wanted.cbegin(); it != wanted.cend(); ++it)
			if (!held.contains(it.key()))
				added.append(it.value());
		if (!added.isEmpty() && list_.addEntries(added).value(QStringLiteral("status")).toString() != QStringLiteral("ok"))
			return false;
		if (list_.active() || !list_.count())
			return true;
		begun_ = resting_ = false;
		list_.setInterval(std::min(interval_, 60000));
		return begun_ = list_.begin(true);
	}

	void attach(WatchlistSource source) override
	{
		begun_ = false;
		list_.setSource(std::move(source));
	}

	void detach() override
	{
		begun_ = false;
		list_.retire(true);
	}

	void poll() override
	{
		list_.poll();
	}

	bool pending() const override
	{
		return list_.pending();
	}

	QSet<WatchKey> reads() const override
	{
		return list_.held();
	}

	quint64 revision() const override
	{
		return list_.membership();
	}

private:
	ValueReader& reader_;
	const int interval_;
	DynamicWatchlist list_;
	bool begun_ = false, resting_ = false;
};

ValueReader::ValueReader(ReadingHost& host) : host_(host)
{
	using Session = integration::qt::ConnectionSession;
	connect(host_.session(), &Session::stateChanged, this, &ValueReader::later);
	connect(host_.session(), &Session::admissionChanged, this, &ValueReader::later);
	later();
}

ValueReader::~ValueReader() = default;

ValueState ValueReader::add(const QString& path, ValueClient& client)
{
	auto& watched = watched_[path];
	watched.clients.append(&client);
	// Known already, it is told at once; new, in the next turn.
	later();
	return watched.state;
}

void ValueReader::remove(const QString& path, ValueClient& client)
{
	const auto at = watched_.find(path);
	if (at == watched_.end())
		return;
	at->clients.removeOne(&client);
	if (at->clients.isEmpty())
		watched_.erase(at);
	later();
}

void ValueReader::add(ReadingClient& client)
{
	clients_.append(Client{&client, {}, false});
	later();
}

void ValueReader::remove(ReadingClient& client)
{
	clients_.removeIf([&client](const Client& each) { return each.client == &client; });
	later();
}

void ValueReader::setInterval(int milliseconds)
{
	interval_ = milliseconds;
	later();
}

void ValueReader::allow(bool changes)
{
	allowed_ = changes;
	for (auto& watched : watched_)
		watched.changed = true;
	later();
}

void ValueReader::share(std::function<int(WatchKey)> polled)
{
	polled_ = std::move(polled);
	later();
}

// Once per turn of the event loop, however many elements a page makes at once.
void ValueReader::later()
{
	if (std::exchange(queued_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		queued_ = false;
		sync();
	});
}

// The readings of a whole reply at once.
void ValueReader::lookLater()
{
	if (std::exchange(lookQueued_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		lookQueued_ = false;
		const QPointer<ValueReader> alive(this);
		deliver();
		if (alive)
			look();
	});
}

QString ValueReader::refusal(const QString& path)
{
	return device_ ? on(path).refusal : QString{};
}

const PathValue& ValueReader::on(const QString& path)
{
	const auto at = values_.constFind(path);
	return at != values_.cend() ? *at : *values_.insert(path, pathValue(device_->schema, leaves_, path));
}

std::shared_ptr<integration::qt::ConnectionStorage> ValueReader::connected() const
{
	const auto* session = host_.session();
	return session && session->ready() ? session->storage() : nullptr;
}

void ValueReader::follow(std::shared_ptr<integration::qt::ConnectionStorage> device)
{
	// Numbered over the descriptor of the device that goes.
	leaves_.clear();
	device_ = std::move(device);
	source_ = device_ ? WatchSourceSnapshot{device_->inspector.session(), device_->schema.fingerprint(), device_->schema.generation()}
	                  : WatchSourceSnapshot{};
	values_.clear();
	byKey_.clear();
	for (auto& each : clients_)
		each.stale |= !std::exchange(each.keys, {}).isEmpty();
	for (auto it = watched_.begin(); it != watched_.end(); ++it) {
		// A write whose answer will not come now, and one that was never sent.
		const bool sent = sent_ && it.key() == writing_;
		if (sent || it.key() == writing_ || std::any_of(writes_.cbegin(), writes_.cend(), [&it](const Write& write) {
			    return write.path == it.key();
		    })) {
			it->state.writeOutcome = sent ? Outcome::Unknown : Outcome::Refused;
			it->state.writeOutcomeText = sent ? said("The connection ended before the device confirmed it.")
			                              : said("The connection ended before it was sent.");
		}
		it->good = false;
		it->failure.clear();
		it->begunNs = it->awaitedNs = 0;
		it->taken.reset();
		it->changed = true;
	}
	const auto unsent = std::exchange(writes_, {});
	const auto onWay = std::exchange(onWay_, std::nullopt);
	const bool sent = std::exchange(sent_, false);
	writing_.clear();
	if (onWay)
		tell(*onWay, sent ? Outcome::Unknown : Outcome::Refused,
		     sent ? said("not confirmed · the connection ended; it may have been written") : said("not sent · the connection ended"));
	for (const auto& write : unsent)
		tell(write, Outcome::Refused, said("not sent · the connection ended"));
}

// Each value at the shortest interval anyone asks for.
QHash<WatchKey, int> ValueReader::paces()
{
	QHash<WatchKey, int> paces;
	const auto ask = [&paces](WatchKey key, int interval) {
		const auto at = paces.find(key);
		if (at == paces.end())
			paces.insert(key, interval);
		else
			*at = std::min(*at, interval);
	};
	byKey_.clear();
	for (auto it = watched_.cbegin(); it != watched_.cend(); ++it) {
		const auto& value = on(it.key());
		if (!value)
			continue;
		byKey_.insert(value.key(), it.key());
		for (const auto* client : it->clients)
			ask(value.key(), client->wantedInterval() > 0 ? client->wantedInterval() : interval_);
	}
	for (const auto& each : std::as_const(clients_)) {
		const auto paths = each.client->wantedPaths();
		for (const auto& path : paths)
			if (const auto& value = on(path))
				ask(value.key(), std::max(1, each.client->wantedInterval()));
	}
	return paces;
}

// What each lane polls is what is wanted at its interval and nobody else polls
// as often.
void ValueReader::sync()
{
	const QPointer<ValueReader> alive(this);
	if (auto device = connected(); device != device_) {
		// What came of the one before is still that one's.
		deliver();
		if (!alive)
			return;
		follow(std::move(device));
		for (qsizetype at = 0; alive && at < clients_.size(); ++at)
			if (std::exchange(clients_[at].stale, false))
				clients_[at].client->placed({});
		if (!alive)
			return;
	}
	if (!device_) {
		lanes_.clear();
		look();
		return;
	}
	std::map<int, QHash<WatchKey, WatchEntry>> wanted;
	QSet<WatchKey> placed;
	const auto paces = this->paces();
	const auto into = [&](const PathValue& value) {
		if (!value || placed.contains(value.key()))
			return;
		placed.insert(value.key());
		const auto pace = paces.value(value.key());
		const auto others = polled_ ? polled_(value.key()) : -1;
		if (others < 0 || others > pace)
			wanted[pace].insert(value.key(), value.entry);
	};
	for (auto it = watched_.cbegin(); it != watched_.cend(); ++it)
		into(on(it.key()));
	for (const auto& each : std::as_const(clients_)) {
		const auto paths = each.client->wantedPaths();
		for (const auto& path : paths)
			into(on(path));
	}
	std::erase_if(lanes_, [&wanted](const auto& lane) { return !wanted.contains(lane.first); });
	bool again = false;
	for (const auto& [interval, entries] : wanted) {
		auto& lane = lanes_[interval];
		if (!lane)
			lane = std::make_unique<Lane>(*this, interval);
		again |= !lane->hold(entries);
	}
	// In the middle of a change of its own.
	if (again)
		QTimer::singleShot(soonMs, this, &ValueReader::later);
	for (qsizetype at = 0; at < clients_.size(); ++at) {
		QList<WatchKey> keys;
		QList<PathValue> values;
		const auto paths = clients_[at].client->wantedPaths();
		for (const auto& path : paths)
			if (const auto& value = on(path); value && !keys.contains(value.key())) {
				keys.append(value.key());
				values.append(value);
			}
		if (keys == clients_[at].keys)
			continue;
		clients_[at].keys = keys;
		clients_[at].client->placed(values);
		if (!alive)
			return;
	}
	sendNext();
	if (alive)
		look();
}

void ValueReader::look()
{
	QStringList changed;
	for (auto it = watched_.begin(); it != watched_.end(); ++it)
		if (it->changed)
			changed.append(it.key());
	const QPointer<ValueReader> alive(this);
	for (const auto& path : std::as_const(changed)) {
		publish(path);
		if (!alive)
			return;
	}
}

void ValueReader::publish(const QString& path)
{
	const auto at = watched_.find(path);
	if (at == watched_.end())
		return;
	at->changed = false;
	auto& state = at->state;
	const PathValue none;
	const auto& value = device_ ? on(path) : none;
	const bool named = device_ && value;
	state.available = named && at->good;
	state.status = !device_ ? Status::NoDevice : !value ? Status::NoSuchPath : at->good ? Status::Ok : at->begunNs ? Status::Failed : Status::Waiting;
	state.problem = !device_ ? said("No device is connected.") : !value ? value.refusal : at->good ? QString{} : at->failure;
	state.writable = named && allowed_ && value.writable;
	if (device_) {
		const auto& facts = value.facts;
		state.unit = facts.unit;
		state.low = facts.range ? QVariant(value_limits::numberOf(facts.low, facts.number)) : QVariant{};
		state.high = facts.range ? QVariant(value_limits::numberOf(facts.high, facts.number)) : QVariant{};
	}
	if (state.available) {
		const auto now = shown(value, at->reading);
		state.text = now.text;
		state.value = now.value;
		state.outOfRange = now.outOfRange;
	}
	const auto waiting = std::find_if(writes_.cbegin(), writes_.cend(), [&path](const Write& write) { return write.path == path; });
	const bool queued = waiting != writes_.cend(), sent = !path.isEmpty() && writing_ == path;
	state.writing = queued || sent || at->awaitedNs;
	state.wanted = queued ? waiting->value : sent ? writingValue_ : at->taken.value_or(state.value);
	// Those told may do anything to the others: destroy one, move one to another
	// path - whose value this is not - or end the session, and this with it.
	const QPointer<ValueReader> alive(this);
	const auto now = state;
	const auto clients = at->clients;
	for (auto* client : clients) {
		const auto still = watched_.constFind(path);
		if (still == watched_.cend())
			return;
		if (still->clients.contains(client))
			client->take(now);
		if (!alive)
			return;
	}
}

void ValueReader::take(WatchKey key, const WatchValueBits& value, const QString& failure, qint64 begunNs)
{
	const auto paths = byKey_.values(key);
	for (const auto& path : paths) {
		const auto at = watched_.find(path);
		if (at == watched_.end() || begunNs < at->begunNs)
			continue;
		at->begunNs = begunNs;
		at->good = failure.isEmpty();
		at->failure = failure;
		if (at->good)
			at->reading = value;
		if (at->awaitedNs && begunNs >= at->awaitedNs) {
			at->awaitedNs = 0;
			at->taken.reset();
		}
		at->changed = true;
		lookLater();
	}
}

// A read ended, a lane's or another's.
void ValueReader::arrived(const WatchFrame& frame)
{
	if (!device_ || frame.source.nativeSession != source_.nativeSession || frame.source.fingerprint != source_.fingerprint ||
	    frame.source.schemaGeneration != source_.schemaGeneration)
		return;
	const auto last = frame.rows.cbegin() + std::clamp<std::ptrdiff_t>(frame.count, 0, std::ssize(frame.rows));
	for (auto row = frame.rows.cbegin(); row != last; ++row) {
		const auto failure = failureOf(frame, *row);
		// Cut short by a change of the list, not refused.
		if (failure.isEmpty() || frame.phase != WatchCompletionPhase::Drained)
			take(keyOf(*row), row->value, failure, frame.startedNs);
	}
	for (const auto& each : std::as_const(clients_))
		if (std::any_of(frame.rows.cbegin(), last, [&each](const WatchFrameRow& row) { return each.keys.contains(keyOf(row)); })) {
			frames_.append(frame);
			lookLater();
			break;
		}
}

// The frames since the last turn, in their order, to everyone who has a row.
void ValueReader::deliver()
{
	const QPointer<ValueReader> alive(this);
	const auto frames = std::exchange(frames_, {});
	for (const auto& frame : frames)
		for (qsizetype at = 0; alive && at < clients_.size(); ++at)
			if (!clients_[at].keys.isEmpty())
				clients_[at].client->arrived(frame);
}

QString ValueReader::write(const QString& path, const QVariant& value)
{
	// As the session is now, not as it was when last looked at.
	const QPointer<ValueReader> alive(this);
	if (connected() != device_)
		sync();
	if (!alive)
		return {};
	const auto at = watched_.find(path);
	if (at == watched_.end())
		return said("No device is connected.");
	// Kept with the path: the next reading leaves it said.
	const auto refused = [&](const QString& why) {
		at->state.writeOutcome = Outcome::Refused;
		at->state.writeOutcomeText = why;
		if (device_)
			tell({path, {}, {}, value.toString(), ++written_, {}}, Outcome::Refused, status_words::because(said("not sent"), why, path));
		return why;
	};
	if (!device_)
		return refused(said("No device is connected."));
	const auto& target = on(path);
	if (!target)
		return refused(target.refusal);
	if (!allowed_)
		return refused(said("This program does not change the device."));
	if (!target.writable)
		return refused(!target.writeRefusal.isEmpty() ? target.writeRefusal : said("%1 is read-only.").arg(path));
	const auto bits = asked(target, value);
	if (!bits.refusal.isEmpty())
		return refused(bits.refusal);
	// The newest of several to one path is the one that matters.
	const auto wanted = shown(target, bits.bits);
	Write write{path, bits.bits, wanted.value, wanted.text, 0, {}};
	const auto waiting = std::find_if(writes_.begin(), writes_.end(), [&path](const Write& each) { return each.path == path; });
	if (waiting != writes_.end()) {
		write.number = waiting->number;
		*waiting = write;
	} else {
		write.number = ++written_;
		writes_.append(write);
	}
	at->state.writeOutcome = Outcome::None;
	at->state.writeOutcomeText.clear();
	// Sent from a turn of its own: this may be one of the session's.
	later();
	publish(path);
	return {};
}

// One at a time. A value inside a struct or an array is written with all of its
// Field, as it was read just before.
void ValueReader::sendNext()
{
	if (!device_ || !writing_.isEmpty() || writes_.isEmpty())
		return;
	auto write = writes_.takeFirst();
	if (!write.begun.isValid()) {
		write.begun.start();
		tell(write, Outcome::None, said("writing…"));
	}
	writing_ = write.path;
	writingValue_ = write.value;
	onWay_ = write;
	const auto& value = on(write.path);
	if (watch_key::isWhole(value.key())) {
		send(write, {});
		return;
	}
	const bool asked = readField(watch_key::field(value.key()), [this, write](const QByteArray& bytes, const QString& failure, qint64) {
		if (writing_ != write.path)
			return;
		if (failure.isEmpty())
			send(write, bytes);
		else
			written(write, Outcome::Refused, said("%1 could not be read first: %2").arg(write.path, failure), "not sent");
	});
	if (!asked) {
		writing_.clear();
		onWay_.reset();
		writes_.prepend(write);
		QTimer::singleShot(soonMs, this, &ValueReader::later);
	}
}

// An answer, kept until the session has done its work.
struct ValueReader::Reply {
	QPointer<ValueReader> to;
	std::shared_ptr<integration::qt::ConnectionStorage> device;
	client::Status status = client::Status::Ok;
	std::uint8_t dispatch = 0, endpoint = 0;
	QByteArray bytes;
	qint64 begunNs = 0;
	[[nodiscard]] bool good() const
	{
		return to && to->device_ == device;
	}
};

void ValueReader::send(const Write& write, const QByteArray& field)
{
	const auto& value = on(write.path);
	auto bytes = field;
	const QByteArray bits(reinterpret_cast<const char*>(write.bits.bytes.data()), write.bits.size);
	if (bytes.isEmpty())
		bytes = bits;
	else if (qsizetype(value.offset) + bits.size() <= bytes.size())
		std::memcpy(bytes.data() + value.offset, bits.constData(), std::size_t(bits.size()));
	else {
		// An answer shorter than the value's place in it: nothing of it was set, and
		// nothing is sent or said to be done.
		written(write, Outcome::Refused, said("The device's answer could not be read."), "not sent");
		return;
	}
	// The device has it already: there is nothing to send.
	if (!field.isEmpty() && bytes == field) {
		written(write, Outcome::Done, {});
		return;
	}
	const auto reply = std::make_shared<Reply>();
	reply->to = this;
	reply->device = device_;
	const QPointer<ValueReader> alive(this);
	const auto submitted = host_.write(
	    watch_key::field(value.key()), bytes, [reply, write](client::Status status, std::uint8_t dispatch, std::uint8_t endpoint) {
		    reply->status = status;
		    reply->dispatch = dispatch;
		    reply->endpoint = endpoint;
		    if (reply->to)
			    QTimer::singleShot(0, reply->to.data(), [reply, write] {
				    if (!reply->good())
					    return;
				    const auto why = status_words::why(reply->status, client::Operation::FieldWrite, reply->dispatch, reply->endpoint);
				    reply->to->written(write,
				                       why.isEmpty()                                       ? Outcome::Done
				                       : reply->status == client::Status::OutcomeUnknown ? Outcome::Unknown
				                                                                           : Outcome::Refused,
				                       why, reply->status == client::Status::Ok ? "refused" : "not sent");
			    });
	    });
	if (submitted) {
		// Another may be told of it meanwhile, and end this.
		if (alive)
			sent_ = true;
		return;
	}
	if (passes(submitted.status)) {
		writing_.clear();
		onWay_.reset();
		// Unless a newer one of that path waits already: that goes in its place.
		const auto newer = std::find_if(writes_.begin(), writes_.end(), [&write](const Write& each) { return each.path == write.path; });
		if (newer == writes_.end()) {
			writes_.prepend(write);
		} else {
			newer->number = write.number;
			newer->begun = write.begun;
		}
		QTimer::singleShot(soonMs, this, &ValueReader::later);
		return;
	}
	written(write, Outcome::Refused, status_words::why(submitted.status), "not sent");
}

void ValueReader::tellWrites(std::function<void(const WriteNews& news)> hear)
{
	hear_ = std::move(hear);
}

void ValueReader::tell(const Write& write, Outcome outcome, const QString& words) const
{
	if (hear_)
		hear_({write.number, write.path, write.text, outcome, words, write.begun.isValid() ? write.begun.elapsed() : 0});
}

// Made or refused, what the device has now is read: until then the value goes on
// being the one before, and the control stands where it was put.
void ValueReader::written(const Write& write, Outcome outcome, const QString& problem, const char* verb)
{
	writing_.clear();
	onWay_.reset();
	sent_ = false;
	const auto words = outcome == Outcome::Done      ? said("written")
	                   : outcome == Outcome::Unknown ? said("not confirmed · the reply was lost; it may have been written")
	                                                 : status_words::because(said(verb), problem, write.path);
	tell(write, outcome, words);
	if (const auto at = watched_.find(write.path); at != watched_.end()) {
		at->state.writeOutcome = outcome;
		at->state.writeOutcomeText = problem;
		at->awaitedNs = WatchTimestamp::now().monotonicNs;
		if (problem.isEmpty())
			at->taken = write.value;
		at->changed = true;
	}
	const auto field = watch_key::field(on(write.path).key());
	// Not asked or not answered, the next reading of its lane tells.
	const bool turnedDown = outcome == Outcome::Refused;
	(void)readField(field, [this, field, write, words, turnedDown](const QByteArray& bytes, const QString& failure, qint64 begunNs) {
		if (!failure.isEmpty())
			return;
		const auto keys = byKey_.uniqueKeys();
		for (const auto key : keys) {
			if (watch_key::field(key) != field)
				continue;
			const auto& value = on(byKey_.value(key));
			WatchValueBits bits{value.type};
			if (qsizetype(value.offset) + value.type.width <= bytes.size() &&
			    bits.assign(reinterpret_cast<const std::byte*>(bytes.constData()) + value.offset, value.type.width))
				take(key, bits, {}, begunNs);
			if (turnedDown && value.path == write.path)
				tell(write, Outcome::Refused, words + QStringLiteral(" · ") + said("it holds %1").arg(shown(value, bits).text));
		}
	});
	lookLater();
	later();
}

bool ValueReader::readField(quint32 field, std::function<void(const QByteArray&, const QString&, qint64)> done)
{
	const auto reply = std::make_shared<Reply>();
	reply->to = this;
	reply->device = device_;
	reply->begunNs = WatchTimestamp::now().monotonicNs;
	const auto told = std::make_shared<decltype(done)>(std::move(done));
	return bool(host_.session()->readFieldValue(field, [reply, told](const integration::dynamic::DynamicResult& result) noexcept {
		reply->status = result.operation.status;
		reply->dispatch = result.operation.dispatch;
		reply->endpoint = result.operation.endpointStatus;
		if (result.hasValue())
			if (const auto bytes = result.value.bytes())
				reply->bytes = QByteArray(reinterpret_cast<const char*>(bytes.value.data()), qsizetype(bytes.value.size()));
		if (reply->to)
			QTimer::singleShot(0, reply->to.data(), [reply, told] {
				if (!reply->good())
					return;
				const auto why = status_words::why(reply->status, client::Operation::FieldRead, reply->dispatch, reply->endpoint);
				(*told)(reply->bytes, !why.isEmpty() ? why : reply->bytes.isEmpty() ? said("The device gave no value.") : QString{},
				        reply->begunNs);
			});
	}));
}

} // namespace telemetry::ux
