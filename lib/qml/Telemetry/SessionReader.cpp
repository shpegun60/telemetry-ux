/*
 * @file SessionReader.cpp
 * @brief The one reader behind everything a session's QML elements show.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "SessionReader.hpp"
#include <Telemetry/UX/PathGrammar.hpp>
#include <Telemetry/UX/ValueLimitsWords.hpp>
#include <Telemetry/UX/WatchlistModel.hpp>
#include <QtCore/QTimer>
#include <algorithm>
#include <cmath>

namespace telemetry::ux {
namespace {
QString said(const char* text)
{
	return QCoreApplication::translate("TelemetryField", text);
}

// The schema of the device connected now; an invalid one while there is none.
runtime::RuntimeSchema schemaOf(TelemetrySession& session)
{
	const auto storage = session.connected() ? session.connection()->storage() : nullptr;
	return storage ? storage->schema : runtime::RuntimeSchema{};
}

// Why a path names no single value of this device; "" when it does.
QString refusalOf(const runtime::RuntimeSchema& schema, const QString& path)
{
	const auto utf8 = path.toUtf8();
	const std::string_view text(utf8.constData(), std::size_t(utf8.size()));
	// The endpoint is named without what is inside it (".gain", "[3]").
	const auto parts = path_grammar::parse(path);
	const auto member = parts ? std::size_t(parts->member.toUtf8().size()) : 0;
	const auto* endpoint = parts ? schema.findEndpoint(text.substr(0, text.size() - member)) : nullptr;
	const auto found = schema.limits(text);
	if (!endpoint || !found)
		return said("This device has no %1.").arg(path);
	if (endpoint->category != descriptor::Category::Field)
		return said("%1 is called, not read.").arg(path);
	const auto* type = schema.type(found.value.type);
	if (!type || (type->kind != TypeKind::Scalar && type->kind != TypeKind::Enum))
		return said("%1 holds several values: name one of them.").arg(path);
	return {};
}

// A value as a row of the Watchlist takes it typed.
QString typed(const QVariant& value, const QModelIndex& row)
{
	if (value.typeId() == QMetaType::Bool)
		return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
	if (value.typeId() == QMetaType::Double || value.typeId() == QMetaType::Float) {
		// QML's numbers are doubles: a whole one is written as an integer is.
		const double number = value.toDouble();
		constexpr double exact = 9007199254740992.0;
		return std::isfinite(number) && number == std::floor(number) && std::abs(number) <= exact
		           ? QString::number(static_cast<qint64>(number))
		           : QString::number(number, 'g', QLocale::FloatingPointShortest);
	}
	const auto text = value.toString().trimmed();
	// An enum by its name: a choice's label is "Run (1)", its text the code.
	const auto choices = row.data(WatchlistModel::EditorChoicesRole).toList();
	for (const auto& choice : choices) {
		const auto map = choice.toMap();
		const auto code = map.value(QStringLiteral("text")).toString();
		if (map.value(QStringLiteral("label")).toString() == QStringLiteral("%1 (%2)").arg(text, code))
			return code;
	}
	return text;
}

// An enum's code as QML's number, a double; nothing where it would be rounded.
QVariant numberOf(const QString& code)
{
	constexpr qint64 exact = 9007199254740992;
	bool ok = false;
	const auto number = code.toLongLong(&ok);
	return ok && number >= -exact && number <= exact ? QVariant(static_cast<double>(number)) : QVariant{};
}

// A typed text as a value of the path's type, as TelemetryField::value has it;
// nothing when it is none. 1 and 0 of a bool become its words.
std::optional<QVariant> valueOf(const runtime::RuntimeSchema& schema, const QString& path, QString& text)
{
	const auto utf8 = path.toUtf8();
	const auto found = schema.limits(std::string_view(utf8.constData(), std::size_t(utf8.size())));
	const auto* type = found ? schema.type(found.value.type) : nullptr;
	if (type && type->kind == TypeKind::Enum)
		type = schema.type(type->relatedTypeId);
	if (!type || type->kind != TypeKind::Scalar)
		return std::nullopt;
	if (type->scalarCode != ScalarCode::Bool) {
		const auto bits = value_limits::bitsOf(text, type->scalarCode);
		if (!bits)
			return std::nullopt;
		return value_limits::floating(type->scalarCode) ? QVariant(value_limits::numberOf(*bits, type->scalarCode))
		                                                : numberOf(value_limits::numberText(*bits, type->scalarCode));
	}
	text = text == QStringLiteral("1") ? QStringLiteral("true") : text == QStringLiteral("0") ? QStringLiteral("false") : text;
	if (text != QStringLiteral("true") && text != QStringLiteral("false"))
		return std::nullopt;
	return QVariant(text == QStringLiteral("true"));
}
} // namespace

SessionReader::SessionReader(TelemetrySession& session) : session_(session)
{
	panels_.provider = session_.provider();
	follow(panels_);
}

SessionReader::~SessionReader()
{
	for (const auto& [interval, lane] : lanes_)
		delete lane.provider;
}

// A lane's place in lanes_ does not move, so its signals may name it.
void SessionReader::follow(Source& source)
{
	const auto* rows = source.provider->watchlist();
	const auto moved = [&source] { source.known = false; };
	connect(rows, &QAbstractItemModel::rowsInserted, this, moved);
	connect(rows, &QAbstractItemModel::rowsRemoved, this, moved);
	connect(rows, &QAbstractItemModel::rowsMoved, this, moved);
	connect(rows, &QAbstractItemModel::modelReset, this, moved);
	connect(rows, &QAbstractItemModel::layoutChanged, this, moved);
	connect(rows, &QAbstractItemModel::dataChanged, this, &SessionReader::lookLater);
	connect(source.provider, &DynamicConfiguratorProvider::stateChanged, this, &SessionReader::later);
	connect(source.provider, &DynamicConfiguratorProvider::watchCompleted, this, &SessionReader::arrived);
}

QModelIndex SessionReader::Place::index() const
{
	return row < 0 ? QModelIndex{} : provider->watchlist()->index(row, 0);
}

bool SessionReader::Place::read() const
{
	return index().data(WatchlistModel::StatusCodeRole).toInt() > int(WatchStatus::Pending);
}

SessionReader::Source& SessionReader::lane(int interval)
{
	auto& lane = lanes_[interval];
	if (lane.provider)
		return lane;
	lane.provider = session_.newReader();
	// The one subscription a device keeps per connection is the panels'.
	lane.provider->setWatchPushAllowed(false);
	lane.provider->setWatchIntervalMs(interval);
	lane.provider->setAllowMutations(allowed_);
	follow(lane);
	connect(lane.provider, &DynamicConfiguratorProvider::watchWriteFinished, this,
	        [this, by = lane.provider](bool confirmed) { finished(by, confirmed); });
	return lane;
}

void SessionReader::add(TelemetryField& field)
{
	auto& watched = watched_[field.path()];
	watched.fields.append(&field);
	const auto state = watched.state;
	later();
	field.take(state);
}

void SessionReader::remove(TelemetryField& field)
{
	const auto at = watched_.find(field.path());
	if (at == watched_.end())
		return;
	at->fields.removeAll(&field);
	if (at->fields.isEmpty())
		watched_.erase(at);
	later();
}

void SessionReader::add(ReadingClient& client)
{
	clients_.append(Client{&client, {}, 0});
	later();
}

void SessionReader::remove(ReadingClient& client)
{
	clients_.removeIf([&client](const Client& each) { return each.client == &client; });
	later();
}

void SessionReader::allow(bool changes)
{
	allowed_ = changes;
	later();
}

// Once per turn of the event loop, however many elements a page makes at once.
void SessionReader::later()
{
	if (std::exchange(queued_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		queued_ = false;
		sync();
	});
}

// The readings of a whole reply at once.
void SessionReader::lookLater()
{
	if (std::exchange(lookQueued_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		lookQueued_ = false;
		const QPointer<SessionReader> alive(this);
		deliver();
		if (alive)
			look();
	});
}

QString SessionReader::refusal(const runtime::RuntimeSchema& schema, const QString& path)
{
	return refusalOf(schema, path);
}

int SessionReader::rowOf(Source& source, const QString& path)
{
	if (!std::exchange(source.known, true)) {
		source.rows.clear();
		const auto* rows = source.provider->watchlist();
		for (int row = 0; row < rows->rowCount(); ++row)
			source.rows.insert(rows->index(row, 0).data(WatchlistModel::NameRole).toString(), row);
	}
	return source.rows.value(path, -1);
}

// The panels' Watchlist reads it, at least as often.
bool SessionReader::panelsRead(const QString& path, int interval)
{
	if (!panels_.provider->watchActive() || panels_.provider->watchIntervalMs() > interval)
		return false;
	const Place place{panels_.provider, rowOf(panels_, path)};
	return place.row >= 0 && place.index().data(WatchlistModel::StatusCodeRole).toInt() != int(WatchStatus::Missing);
}

// Where a path's newest readings are: the panels' Watchlist while it serves,
// else its own lane. Until that one has read it, where it was read before, so a
// value stays there while its reading moves.
SessionReader::Place SessionReader::placeOf(const QString& path)
{
	const auto pace = paces_.value(path, 0);
	const Place panels{panels_.provider, rowOf(panels_, path)};
	const bool known = panels.row >= 0 && panels.read();
	if (known && panelsRead(path, pace))
		return panels;
	Place own;
	if (const auto at = lanes_.find(pace); at != lanes_.end())
		own = {at->second.provider, rowOf(at->second, path)};
	if (own.row >= 0 && own.read())
		return own;
	for (auto& [interval, lane] : lanes_)
		if (const Place place{lane.provider, rowOf(lane, path)}; place.row >= 0 && place.read())
			return place;
	return known ? panels : own;
}

// Each path at the shortest interval anyone asks for, and for the fields' why
// one is not read.
QHash<QString, int> SessionReader::wanted()
{
	QHash<QString, int> paces;
	const auto ask = [&paces](const QString& path, int interval) {
		const auto at = paces.find(path);
		if (at == paces.end())
			paces.insert(path, interval);
		else
			*at = std::min(*at, interval);
	};
	const auto schema = schemaOf(session_);
	for (auto it = watched_.begin(); it != watched_.end(); ++it) {
		it->refusal = refusalOf(schema, it.key());
		if (!it->refusal.isEmpty())
			continue;
		for (const auto& field : std::as_const(it->fields))
			if (field)
				ask(it.key(), field->interval() > 0 ? field->interval() : session_.fieldInterval());
	}
	for (const auto& each : std::as_const(clients_)) {
		const auto paths = each.client->wantedPaths();
		for (const auto& path : paths)
			if (refusalOf(schema, path).isEmpty())
				ask(path, each.client->wantedInterval());
	}
	return paces;
}

bool SessionReader::put(Source& lane, const QStringList& paths)
{
	QVariantList rows;
	for (const auto& path : paths)
		if (const auto parts = path_grammar::parse(path))
			rows.append(QVariantMap{{QStringLiteral("group"), parts->group},
			                        {QStringLiteral("name"), parts->name},
			                        {QStringLiteral("member"), parts->member.startsWith(QLatin1Char('.')) ? parts->member.mid(1)
			                                                                                              : parts->member}});
	if (rows.isEmpty() || lane.provider->addWatchBindings(rows).value(QStringLiteral("status")).toString() != QStringLiteral("refused"))
		return true;
	// In the middle of a change of its own, or a lane a moment old, which is
	// not bound to the device yet.
	QTimer::singleShot(10, this, &SessionReader::later);
	return false;
}

// Every lane's rows are the paths read at its interval: what is gone is
// dropped, what is new is read.
void SessionReader::sync()
{
	const QPointer<SessionReader> alive(this);
	const auto schema = schemaOf(session_);
	if (!schema.valid() || !session_.provider()->connected()) {
		// A write whose answer will not come now.
		const auto ended = said("The connection ended before the device confirmed it.");
		const auto dropped = std::exchange(writes_, {});
		for (const auto& write : dropped)
			if (const auto at = watched_.find(write.path); at != watched_.end())
				at->state.writeProblem = ended;
		if (const auto at = watched_.find(std::exchange(writing_, {}).path); at != watched_.end())
			at->state.writeProblem = ended;
		writer_ = nullptr;
		for (auto& watched : watched_)
			watched.read = true;
		deliver();
		for (int at = 0; alive && at < clients_.size(); ++at)
			if (!clients_[at].series.isEmpty()) {
				clients_[at].series.clear();
				clients_[at].client->placed({});
			}
		if (alive)
			look();
		return;
	}
	paces_ = wanted();
	QMap<int, QStringList> wantedIn;
	QSet<QString> served;
	for (auto it = paces_.cbegin(); it != paces_.cend(); ++it)
		if (panelsRead(it.key(), it.value()))
			served.insert(it.key());
		else
			wantedIn[it.value()].append(it.key());
	for (auto it = wantedIn.cbegin(); it != wantedIn.cend(); ++it) {
		auto& into = lane(it.key());
		QStringList missing;
		for (const auto& path : it.value())
			if (rowOf(into, path) < 0)
				missing.append(path);
		(void)put(into, missing);
	}
	for (auto it = lanes_.begin(); it != lanes_.end();) {
		const auto interval = it->first;
		auto* lane = it->second.provider;
		++it;
		if (lane->allowMutations() != allowed_)
			lane->setAllowMutations(allowed_);
		const auto* rows = lane->watchlist();
		QVariantList gone;
		for (int row = 0; row < rows->rowCount(); ++row) {
			const auto path = rows->index(row, 0).data(WatchlistModel::NameRole).toString();
			const auto pace = paces_.value(path, -1);
			const bool here = pace == interval && !served.contains(path);
			// Read elsewhere from now on, once it has been.
			const bool moving = pace >= 0 && !here && placeOf(path).provider == lane;
			const bool writes = (lane == writer_ && writing_.path == path) ||
			                    (pace == interval && std::any_of(writes_.cbegin(), writes_.cend(),
			                                                     [&path](const Write& write) { return write.path == path; }));
			if (!here && !moving && !writes)
				gone.append(row);
		}
		if (!gone.isEmpty())
			(void)lane->removeWatchRows(gone);
		if (rows->rowCount() > 0 && !lane->watchActive()) {
			lane->startWatch();
		} else if (rows->rowCount() == 0 && lane != writer_) {
			// Its signals name its place in lanes_, so it goes with it, at once:
			// this is a turn of its own, not one of its signals.
			lanes_.erase(interval);
			delete lane;
		}
		if (!alive)
			return;
	}
	for (int at = 0; at < clients_.size(); ++at) {
		QHash<quint64, QString> series;
		QHash<quint64, ReadingClient::Placed> placed;
		const auto paths = clients_[at].client->wantedPaths();
		for (const auto& path : paths)
			if (const auto place = placeOf(path); place.row >= 0) {
				const auto key = place.index().data(WatchlistModel::WatchKeyRole).toULongLong();
				series.insert(key, path);
				placed.insert(key, {path, place.index()});
			}
		if (series == clients_[at].series && schema.fingerprint() == clients_[at].fingerprint)
			continue;
		clients_[at].series = std::move(series);
		clients_[at].fingerprint = schema.fingerprint();
		clients_[at].client->placed(placed);
		if (!alive)
			return;
	}
	sendNext();
	if (alive)
		look();
}

void SessionReader::look()
{
	for (auto& watched : watched_)
		if (std::exchange(watched.read, false)) {
			watched.awaitedNs = 0;
			watched.taken.reset();
		}
	const auto paths = watched_.keys();
	const QPointer<SessionReader> alive(this);
	for (const auto& path : paths) {
		publish(path, placeOf(path));
		if (!alive)
			return;
	}
}

void SessionReader::publish(const QString& path, const Place& place)
{
	const auto at = watched_.find(path);
	if (path.isEmpty() || at == watched_.end())
		return;
	auto& state = at->state;
	const auto schema = schemaOf(session_);
	const auto index = schema.valid() ? place.index() : QModelIndex{};
	const auto status = index.data(WatchlistModel::StatusRole).toString();
	state.available = status == QStringLiteral("Ok");
	state.problem = state.available     ? QString{}
	                : !schema.valid()   ? said("No device is connected.")
	                : !at->refusal.isEmpty() ? at->refusal
	                : !index.isValid()  ? QString{}
	                                    : status;
	state.writable = allowed_ && index.data(WatchlistModel::WritableRole).toBool();
	const auto waiting = std::find_if(writes_.cbegin(), writes_.cend(), [&path](const Write& write) { return write.path == path; });
	state.writing = waiting != writes_.cend() || writing_.path == path || at->awaitedNs;
	if (schema.valid()) {
		const auto utf8 = path.toUtf8();
		const auto facts = value_limits::facts(schema, std::string_view(utf8.constData(), std::size_t(utf8.size())));
		state.unit = facts.unit;
		state.low = facts.range ? QVariant(value_limits::numberOf(facts.low, facts.number)) : QVariant{};
		state.high = facts.range ? QVariant(value_limits::numberOf(facts.high, facts.number)) : QVariant{};
	}
	if (state.available) {
		const auto word = index.data(WatchlistModel::ValueWordRole).toString();
		const auto text = index.data(WatchlistModel::TextRole).toString();
		const auto code = index.data(WatchlistModel::EditorTextRole).toString();
		state.text = word.isEmpty() ? text : word;
		state.value = !index.data(WatchlistModel::CategoricalRole).toBool() ? index.data(WatchlistModel::SampleValueRole)
		              : code == QStringLiteral("true") || code == QStringLiteral("false")
		                  ? QVariant(code == QStringLiteral("true"))
		                  : numberOf(code);
		state.outOfRange = index.data(WatchlistModel::RangeBeyondRole).toInt() != 0;
	}
	state.wanted = waiting != writes_.cend() ? waiting->value : writing_.path == path ? writing_.value : at->taken.value_or(state.value);
	// A field tells its program, which may do anything to the others: destroy
	// one, move one to another path - whose value this is not - or end the
	// session, and this reader with it.
	const QPointer<SessionReader> alive(this);
	const auto shown = state;
	const auto fields = at->fields;
	for (const auto& field : fields) {
		if (field && field->reader_ == alive && field->path_ == path)
			field->take(shown);
		if (!alive)
			return;
	}
}

QString SessionReader::write(const QString& path, const QVariant& value)
{
	const auto at = watched_.find(path);
	if (at == watched_.end())
		return said("No device is connected.");
	// Kept with the path: the next reading leaves it said.
	const auto refused = [&at](const QString& why) {
		at->state.writeProblem = why;
		return why;
	};
	if (!session_.connected())
		return refused(said("No device is connected."));
	if (!at->refusal.isEmpty())
		return refused(at->refusal);
	if (!allowed_)
		return refused(said("This program does not change the device."));
	const auto place = placeOf(path);
	const auto index = place.index();
	if (!index.data(WatchlistModel::WritableRole).toBool()) {
		const auto why = index.data(WatchlistModel::WriteRefusalRole).toString();
		return refused(!why.isEmpty() ? why : !index.isValid() ? said("%1 was not read yet.").arg(path) : said("%1 is read-only.").arg(path));
	}
	auto text = typed(value, index);
	const auto asked = valueOf(schemaOf(session_), path, text);
	if (!asked)
		return refused(said("%1 is no value of %2.").arg(text, path));
	if (const auto refusal = place.provider->watchRangeRefusal(place.row, text); !refusal.isEmpty())
		return refused(refusal);
	// The newest of several to one path is the one that matters.
	const auto waiting = std::find_if(writes_.begin(), writes_.end(), [&path](const Write& write) { return write.path == path; });
	if (waiting != writes_.end())
		*waiting = {path, text, *asked};
	else
		writes_.append({path, text, *asked});
	at->state.writeProblem.clear();
	const QPointer<SessionReader> alive(this);
	sendNext();
	if (alive)
		publish(path, placeOf(path));
	if (!alive)
		return {};
	// Refused as it was sent: no value, say.
	const auto after = watched_.constFind(path);
	return after == watched_.cend() ? QString{} : after->state.writeProblem;
}

// One at a time, through the lane of its path. One the panels' Watchlist reads
// is in no lane: it is put into its lane for the write, and is gone from there
// once it is written.
void SessionReader::sendNext()
{
	while (writing_.path.isEmpty() && !writes_.isEmpty()) {
		const auto path = writes_.first().path;
		const auto pace = paces_.value(path, session_.fieldInterval());
		auto& own = lane(pace);
		auto* by = own.provider;
		if (by->allowMutations() != allowed_)
			by->setAllowMutations(allowed_);
		if (rowOf(own, path) < 0 && !put(own, {path}))
			return;
		if (!by->canWriteWatch())
			return;
		writing_ = writes_.takeFirst();
		writer_ = by;
		writeEndedNs_ = by->watchWriteEndedNs();
		const auto row = rowOf(own, path);
		if (row >= 0 && by->writeWatch(row, writing_.text))
			return;
		writing_ = {};
		writer_ = nullptr;
		if (const auto at = watched_.find(path); at != watched_.end())
			at->state.writeProblem = row < 0 ? said("%1 was not read yet.").arg(path) : by->watchWriteOutcome();
		const QPointer<SessionReader> alive(this);
		publish(path, placeOf(path));
		if (!alive)
			return;
	}
}

// The row still shows what was read before the write: the field goes on
// showing what was asked until a reading begun after it comes.
void SessionReader::finished(const DynamicConfiguratorProvider* by, bool confirmed)
{
	if (by != writer_)
		return;
	const auto write = std::exchange(writing_, {});
	writer_ = nullptr;
	const auto ended = by->watchWriteEndedNs();
	const bool asked = ended != writeEndedNs_;
	if (const auto at = watched_.find(write.path); at != watched_.end()) {
		at->state.writeProblem = confirmed ? QString{} : by->watchWriteOutcome();
		if (confirmed)
			at->taken = write.value;
		if (asked) {
			at->awaitedNs = ended;
			at->read = false;
		}
	}
	later();
}

// A read ended, of the panels' Watchlist or of a lane.
void SessionReader::arrived(const WatchFrame& frame)
{
	const auto last = frame.rows.cbegin() + std::clamp<std::ptrdiff_t>(frame.count, 0, std::ssize(frame.rows));
	const auto has = [&](WatchKey key) {
		return std::any_of(frame.rows.cbegin(), last, [key](const WatchFrameRow& row) {
			return (WatchKey{row.id} | WatchKey{row.leaf} << 32) == key;
		});
	};
	for (auto it = watched_.begin(); it != watched_.end(); ++it) {
		if (!it->awaitedNs || frame.startedNs < it->awaitedNs)
			continue;
		if (const auto place = placeOf(it.key());
		    place.row >= 0 && has(place.index().data(WatchlistModel::WatchKeyRole).toULongLong())) {
			it->read = true;
			lookLater();
		}
	}
	for (const auto& each : std::as_const(clients_))
		if (std::any_of(frame.rows.cbegin(), last, [&each](const WatchFrameRow& row) {
			    return each.series.contains(quint64{row.id} | quint64{row.leaf} << 32);
		    })) {
			frames_.append(frame);
			lookLater();
			break;
		}
}

// The frames since the last turn, in their order, to everyone who has a row.
void SessionReader::deliver()
{
	const QPointer<SessionReader> alive(this);
	const auto frames = std::exchange(frames_, {});
	for (const auto& frame : frames)
		for (int at = 0; alive && at < clients_.size(); ++at)
			clients_[at].client->arrived(frame);
}

} // namespace telemetry::ux
