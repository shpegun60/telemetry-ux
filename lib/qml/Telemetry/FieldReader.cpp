/*
 * @file FieldReader.cpp
 * @brief The one reader behind a session's TelemetryFields.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "FieldReader.hpp"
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

FieldReader::FieldReader(TelemetrySession& session, DynamicConfiguratorProvider& provider)
    : session_(session), provider_(provider)
{
	// The one subscription a device keeps per connection is the panels'.
	provider_.setWatchPushAllowed(false);
	connect(&provider_, &DynamicConfiguratorProvider::stateChanged, this, [this] { later(); });
	connect(provider_.watchlist(), &QAbstractItemModel::dataChanged, this, [this] { lookLater(); });
	connect(&provider_, &DynamicConfiguratorProvider::watchWriteFinished, this, [this](bool confirmed) { finished(confirmed); });
	connect(&provider_, &DynamicConfiguratorProvider::watchCompleted, this, [this](const WatchFrame& frame) { arrived(frame); });
}

// The row still shows what was read before the write: the field goes on
// showing what was asked until a reading begun after it comes.
void FieldReader::finished(bool confirmed)
{
	const auto write = std::exchange(writing_, {});
	const auto ended = provider_.watchWriteEndedNs();
	const bool asked = std::exchange(writeEndedNs_, ended) != ended;
	if (const auto at = watched_.find(write.path); at != watched_.end()) {
		at->state.writeProblem = confirmed ? QString{} : provider_.watchWriteOutcome();
		if (confirmed)
			at->taken = write.value;
		if (asked) {
			at->awaitedNs = ended;
			at->read = false;
		}
	}
	later();
}

void FieldReader::arrived(const WatchFrame& frame)
{
	const auto* rows = provider_.watchlist();
	for (auto it = watched_.begin(); it != watched_.end(); ++it) {
		if (!it->awaitedNs || frame.startedNs < it->awaitedNs)
			continue;
		const auto row = rowOf(it.key());
		const auto key = WatchKey(row < 0 ? 0 : rows->index(row, 0).data(WatchlistModel::WatchKeyRole).toULongLong());
		const auto last = frame.rows.cbegin() + std::clamp<std::ptrdiff_t>(frame.count, 0, std::ssize(frame.rows));
		if (std::any_of(frame.rows.cbegin(), last, [key](const WatchFrameRow& value) {
			    return (WatchKey{value.id} | WatchKey{value.leaf} << 32) == key;
		    })) {
			it->read = true;
			lookLater();
		}
	}
}

void FieldReader::add(TelemetryField& field)
{
	auto& watched = watched_[field.path()];
	watched.fields.append(&field);
	const auto state = watched.state;
	later();
	field.take(state);
}

void FieldReader::remove(TelemetryField& field)
{
	const auto at = watched_.find(field.path());
	if (at == watched_.end())
		return;
	at->fields.removeAll(&field);
	if (at->fields.isEmpty())
		watched_.erase(at);
	later();
}

void FieldReader::setInterval(int milliseconds)
{
	provider_.setWatchIntervalMs(milliseconds);
}

void FieldReader::allow(bool changes)
{
	allowed_ = changes;
	later();
}

// Once per turn of the event loop, however many fields a page makes at once.
void FieldReader::later()
{
	if (std::exchange(queued_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		queued_ = false;
		sync();
	});
}

// The readings of a whole reply at once.
void FieldReader::lookLater()
{
	if (std::exchange(lookQueued_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		lookQueued_ = false;
		look();
	});
}

int FieldReader::rowOf(const QString& path) const
{
	const auto* rows = provider_.watchlist();
	for (int row = 0; row < rows->rowCount(); ++row)
		if (rows->index(row, 0).data(WatchlistModel::NameRole).toString() == path)
			return row;
	return -1;
}

// The rows are the paths asked for: what is gone is dropped, what is new and
// on this device is read.
void FieldReader::sync()
{
	const auto schema = schemaOf(session_);
	if (!schema.valid() || !provider_.connected()) {
		// A write whose answer will not come now.
		const auto ended = said("The connection ended before the device confirmed it.");
		const auto dropped = std::exchange(writes_, {});
		for (const auto& write : dropped)
			if (const auto at = watched_.find(write.path); at != watched_.end())
				at->state.writeProblem = ended;
		if (const auto at = watched_.find(std::exchange(writing_, {}).path); at != watched_.end())
			at->state.writeProblem = ended;
		for (auto& watched : watched_)
			watched.read = true;
		look();
		return;
	}
	if (provider_.allowMutations() != allowed_)
		provider_.setAllowMutations(allowed_);
	auto* rows = provider_.watchlist();
	QSet<QString> held;
	QVariantList gone;
	for (int row = 0; row < rows->rowCount(); ++row) {
		const auto path = rows->index(row, 0).data(WatchlistModel::NameRole).toString();
		if (watched_.contains(path))
			held.insert(path);
		else
			gone.append(row);
	}
	if (!gone.isEmpty())
		(void)provider_.removeWatchRows(gone);
	QVariantList wanted;
	for (auto it = watched_.begin(); it != watched_.end(); ++it) {
		it->refusal = refusalOf(schema, it.key());
		const auto parts = it->refusal.isEmpty() && !held.contains(it.key()) ? path_grammar::parse(it.key()) : std::nullopt;
		if (!parts)
			continue;
		wanted.append(QVariantMap{{QStringLiteral("group"), parts->group},
		                          {QStringLiteral("name"), parts->name},
		                          {QStringLiteral("member"), parts->member.startsWith(QLatin1Char('.')) ? parts->member.mid(1)
		                                                                                                : parts->member}});
	}
	// Refused in the middle of a change of its own: its stateChanged comes back here.
	if (!wanted.isEmpty())
		(void)provider_.addWatchBindings(wanted);
	if (rows->rowCount() > 0 && !provider_.watchActive())
		provider_.startWatch();
	const QPointer<FieldReader> alive(this);
	sendNext();
	if (alive)
		look();
}

void FieldReader::look()
{
	// Each path's row, found once for all of them.
	QHash<QString, int> at;
	const auto* rows = provider_.watchlist();
	for (int row = 0; row < rows->rowCount(); ++row)
		at.insert(rows->index(row, 0).data(WatchlistModel::NameRole).toString(), row);
	for (auto& watched : watched_)
		if (std::exchange(watched.read, false)) {
			watched.awaitedNs = 0;
			watched.taken.reset();
		}
	const auto paths = watched_.keys();
	const QPointer<FieldReader> alive(this);
	for (const auto& path : paths) {
		publish(path, at.value(path, -1));
		if (!alive)
			return;
	}
}

void FieldReader::publish(const QString& path, int row)
{
	const auto at = watched_.find(path);
	if (path.isEmpty() || at == watched_.end())
		return;
	auto& state = at->state;
	const auto schema = schemaOf(session_);
	if (!schema.valid())
		row = -1;
	const auto index = row < 0 ? QModelIndex{} : provider_.watchlist()->index(row, 0);
	const auto status = index.data(WatchlistModel::StatusRole).toString();
	state.available = status == QStringLiteral("Ok");
	state.problem = state.available     ? QString{}
	                : !schema.valid()   ? said("No device is connected.")
	                : !at->refusal.isEmpty() ? at->refusal
	                : row < 0           ? QString{}
	                                    : status;
	state.writable = allowed_ && row >= 0 && index.data(WatchlistModel::WritableRole).toBool();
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
	const QPointer<FieldReader> alive(this);
	const auto shown = state;
	const auto fields = at->fields;
	for (const auto& field : fields) {
		if (field && field->reader_ == alive && field->path_ == path)
			field->take(shown);
		if (!alive)
			return;
	}
}

QString FieldReader::write(const QString& path, const QVariant& value)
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
	const auto row = rowOf(path);
	const auto index = row < 0 ? QModelIndex{} : provider_.watchlist()->index(row, 0);
	if (!index.data(WatchlistModel::WritableRole).toBool()) {
		const auto why = index.data(WatchlistModel::WriteRefusalRole).toString();
		return refused(!why.isEmpty() ? why : row < 0 ? said("%1 was not read yet.").arg(path) : said("%1 is read-only.").arg(path));
	}
	auto text = typed(value, index);
	const auto asked = valueOf(schemaOf(session_), path, text);
	if (!asked)
		return refused(said("%1 is no value of %2.").arg(text, path));
	if (const auto refusal = provider_.watchRangeRefusal(row, text); !refusal.isEmpty())
		return refused(refusal);
	// The newest of several to one path is the one that matters.
	const auto waiting = std::find_if(writes_.begin(), writes_.end(), [&path](const Write& write) { return write.path == path; });
	if (waiting != writes_.end())
		*waiting = {path, text, *asked};
	else
		writes_.append({path, text, *asked});
	at->state.writeProblem.clear();
	const QPointer<FieldReader> alive(this);
	sendNext();
	if (alive)
		publish(path, rowOf(path));
	if (!alive)
		return {};
	// Refused as it was sent: no value, say.
	const auto after = watched_.constFind(path);
	return after == watched_.cend() ? QString{} : after->state.writeProblem;
}

void FieldReader::sendNext()
{
	while (writing_.path.isEmpty() && !writes_.isEmpty() && provider_.canWriteWatch()) {
		writing_ = writes_.takeFirst();
		const auto path = writing_.path;
		const auto row = rowOf(path);
		if (row >= 0 && provider_.writeWatch(row, writing_.text))
			return;
		writing_ = {};
		if (const auto at = watched_.find(path); at != watched_.end())
			at->state.writeProblem = row < 0 ? said("%1 was not read yet.").arg(path) : provider_.watchWriteOutcome();
		const QPointer<FieldReader> alive(this);
		publish(path, row);
		if (!alive)
			return;
	}
}

} // namespace telemetry::ux
