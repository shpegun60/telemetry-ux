/*
 * @file WatchlistModel.cpp
 * @brief Materialize exact scalar watch values as bounded Qt-owned rows.
 * @author Ruslan Kovtun (shpegun60), codexAi
 * SPDX-License-Identifier: MIT
 */
#include "WatchlistModel.hpp"
#include <Telemetry/UX/PathGrammar.hpp>
#include "ScalarEditorMetadata.hpp"
#include "ValueLimitsWords.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QSet>
#include <array>
#include <algorithm>
#include <charconv>
#include <limits>
#include <type_traits>

namespace telemetry::ux {
namespace {
std::optional<ScalarCode> scalarCode(WatchScalar code)
{
	switch (code) {
		case WatchScalar::Unknown: return {};
		case WatchScalar::Boolean: return ScalarCode::Bool;
		case WatchScalar::U8: return ScalarCode::U8;
		case WatchScalar::S8: return ScalarCode::S8;
		case WatchScalar::U16: return ScalarCode::U16;
		case WatchScalar::S16: return ScalarCode::S16;
		case WatchScalar::U32: return ScalarCode::U32;
		case WatchScalar::S32: return ScalarCode::S32;
		case WatchScalar::U64: return ScalarCode::U64;
		case WatchScalar::S64: return ScalarCode::S64;
		case WatchScalar::F32: return ScalarCode::F32;
		case WatchScalar::F64: return ScalarCode::F64;
	}
	return {};
}

QString canonicalText(const WatchValueBits& value)
{
	if (!value.type.valid() || value.size != value.type.width) return {};
	const auto code = scalarCode(value.type.scalar);
	if (!code) return {};
	std::uint64_t bits = 0;
	for (unsigned i = 0; i < value.size; ++i)
		bits |= std::uint64_t(std::to_integer<unsigned char>(value.bytes[i])) << (8 * i);
	return detail::scalarEditorBits(bits, *code);
}

qint64 nowMs()
{
	return QDateTime::currentMSecsSinceEpoch();
}

// An enum's choices in the row's form: "Idle (0x00)" when the row shows hex
// (WL-8); and the row's own code first when no choice is it, by its name when
// the type has one past the choice limit, else "Unknown (5)" - as the row says.
QVariantList enumChoices(const QVariantList& choices, const QHash<quint64, QString>& names,
                         const WatchValueBits& value, bool read, WatchNumberFormat form)
{
	const auto inForm = [&](const QString& code) {
		if (form != WatchNumberFormat::Hex)
			return code;
		const auto encoded = watch_format::encode(code, value.type);
		const auto hex = encoded.error.isEmpty() ? watch_format::text(encoded.value, WatchNumberFormat::Hex) : QString{};
		return hex.isEmpty() ? code : hex;
	};
	const auto own = read ? canonicalText(value) : QString{};
	QVariantList out;
	out.reserve(choices.size() + 1);
	bool found = false;
	for (const auto& choice : choices) {
		auto map = choice.toMap();
		const auto code = map.value(QStringLiteral("text")).toString();
		found = found || code == own;
		const auto suffix = QStringLiteral(" (") + code + QLatin1Char(')');
		auto label = map.value(QStringLiteral("label")).toString();
		if (form == WatchNumberFormat::Hex && label.endsWith(suffix)) {
			label.chop(suffix.size());
			map.insert(QStringLiteral("label"), label + QStringLiteral(" (") + inForm(code) + QLatin1Char(')'));
		}
		out.append(map);
	}
	if (!own.isEmpty() && !found) {
		std::uint64_t bits = 0;
		for (unsigned i = 0; i < value.size; ++i)
			bits |= std::uint64_t(std::to_integer<unsigned char>(value.bytes[i])) << (8 * i);
		const auto name = names.constFind(bits);
		const auto label = name != names.cend() ? name.value() + QStringLiteral(" (") + inForm(own) + QLatin1Char(')')
		                                        : QCoreApplication::translate("WatchlistModel", "Unknown (%1)").arg(inForm(own));
		out.prepend(QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("text"), own}});
	}
	return out;
}

QString fallbackTypeText(const WatchValueType& type)
{
	QString text;
	switch (type.scalar) {
		case WatchScalar::Unknown: return {};
		case WatchScalar::Boolean: text = QStringLiteral("bool"); break;
		case WatchScalar::U8: text = QStringLiteral("u8"); break;
		case WatchScalar::S8: text = QStringLiteral("s8"); break;
		case WatchScalar::U16: text = QStringLiteral("u16"); break;
		case WatchScalar::S16: text = QStringLiteral("s16"); break;
		case WatchScalar::U32: text = QStringLiteral("u32"); break;
		case WatchScalar::S32: text = QStringLiteral("s32"); break;
		case WatchScalar::U64: text = QStringLiteral("u64"); break;
		case WatchScalar::S64: text = QStringLiteral("s64"); break;
		case WatchScalar::F32: text = QStringLiteral("f32"); break;
		case WatchScalar::F64: text = QStringLiteral("f64"); break;
	}
	return type.enumeration ? QStringLiteral("enum ") + text : text;
}

struct Mutation {
	bool& changing;

	explicit Mutation(bool& value) : changing(value)
	{
		changing = true;
	}

	~Mutation()
	{
		changing = false;
	}
};

template<class T>
QString number(T value)
{
	if constexpr (std::is_same_v<T, bool>)
		return value ? QStringLiteral("true (1)") : QStringLiteral("false (0)");
	else if constexpr (std::is_signed_v<T>)
		return QString::number(static_cast<qlonglong>(value));
	else
		return QString::number(static_cast<qulonglong>(value));
}

template<class T>
QString floating(T value, telemetry::runtime::Input bytes)
{
	std::uint64_t bits = 0;
	for (std::size_t i = 0; i < bytes.size(); ++i)
		bits |= std::uint64_t(std::to_integer<unsigned char>(bytes[i])) << (8 * i);
	constexpr unsigned width = sizeof(T) * 8, fraction = sizeof(T) == 4 ? 23 : 52;
	constexpr auto exponent = sizeof(T) == 4 ? UINT64_C(0xff) : UINT64_C(0x7ff);
	const auto magnitude = bits & ((UINT64_C(1) << (width - 1)) - 1);
	const bool negative = (bits >> (width - 1)) != 0;
	const auto hex =
	    QStringLiteral(" (0x%1)").arg(qulonglong(bits), int(sizeof(T) * 2), 16, QLatin1Char('0'));
	if (magnitude == 0)
		return negative ? QStringLiteral("-0") + hex : QStringLiteral("0");
	if ((magnitude >> fraction) == exponent) {
		if ((magnitude & ((UINT64_C(1) << fraction) - 1)) != 0)
			return QStringLiteral("NaN") + hex;
		return negative ? QStringLiteral("-inf") : QStringLiteral("inf");
	}
	std::array<char, 64> buffer{};
	const auto result =
	    std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
	                  std::chars_format::general, std::numeric_limits<T>::max_digits10);
	return result.ec == std::errc{} ? QString::fromLatin1(buffer.data(), result.ptr - buffer.data())
	                                : QString{};
}
} // namespace

struct WatchlistModel::Limits {
	std::function<telemetry::runtime::RuntimeSchema()> schema;
	mutable QHash<QString, value_limits::Facts> cache;

	const value_limits::Facts& of(const QString& path) const
	{
		static const value_limits::Facts none;
		if (!schema || path.isEmpty())
			return none;
		if (const auto found = cache.constFind(path); found != cache.cend())
			return *found;
		const auto current = schema();
		if (!current.valid())
			return none;
		const auto utf8 = path.toUtf8();
		return *cache.insert(path, value_limits::facts(current, std::string_view(utf8.constData(), std::size_t(utf8.size()))));
	}
};

WatchlistModel::WatchlistModel(QObject* parent)
    : QAbstractListModel(parent), metadata_(std::make_unique<detail::ScalarEditorMetadata>())
{}

WatchlistModel::~WatchlistModel() = default;

void WatchlistModel::setLimits(std::function<telemetry::runtime::RuntimeSchema()> schema)
{
	if (!limits_)
		limits_ = std::make_unique<Limits>();
	limits_->schema = std::move(schema);
	limits_->cache.clear();
	if (count_ && !changing_)
		Q_EMIT dataChanged(index(0, 0), index(count_ - 1, 0),
		                   {UnitRole, LimitsHintRole, RangeBeyondRole, RangeStatusRole, RangeWordsRole, RangeTextRole,
		                    DefaultShortRole, DefaultWordsRole, DefaultTextRole, RoundedTextRole});
}

QString WatchlistModel::limitsRefusal(int row, const QString& text) const
{
	if (!limits_ || row < 0 || row >= count_)
		return {};
	const auto& value = rows_[row];
	if (value.value.type.enumeration)
		return {};
	const auto& facts = limits_->of(value.name);
	// In the Hex form an integer's bounds are said in hex too (E3).
	const bool hex = value.format.value_or(format_) == WatchNumberFormat::Hex;
	// A row not read yet has no type of its own: the range's says it (VL-3b),
	// so a value written before the first reading is held to it too.
	if (value.value.type.scalar == WatchScalar::Unknown)
		return facts.range ? value_limits::checkText(facts, text, facts.number, hex) : QString{};
	return value_limits::checkText(facts, text, static_cast<ScalarCode>(value.value.type.scalar), hex);
}

QString WatchlistModel::limitsStepped(int row, const QString& text, int direction) const
{
	if (!limits_ || row < 0 || row >= count_)
		return {};
	const auto& value = rows_[row];
	if (value.value.type.enumeration || value.value.type.scalar == WatchScalar::Unknown)
		return {};
	return value_limits::stepped(limits_->of(value.name), text, static_cast<ScalarCode>(value.value.type.scalar),
	                             direction);
}

QString WatchlistModel::defaultText(int row) const
{
	if (!limits_ || row < 0 || row >= count_ || watch_key::isUnresolved(rows_[row].key))
		return {};
	return limits_->of(rows_[row].name).defaultText;
}

void WatchlistModel::setSchemaMetadata(const telemetry::runtime::RuntimeSchema& schema)
{
	if (changing_) return;
	metadata_->reset(schema);
	if (limits_)
		limits_->cache.clear();
	if (count_)
		Q_EMIT dataChanged(index(0, 0), index(count_ - 1, 0),
		                   {EditorKindRole, EditorChoicesRole, EditorChoicesTruncatedRole,
		                    TypeTextRole, CategoricalRole, ShownTextRole, RoundedTextRole, EditorTextRole, ValueWordRole, ValueCodeRole});
}

void WatchlistModel::bind(const Workbench& owner) noexcept
{
	if (!changing_) {
		metadata_->reset({});
		current_ = {};
		owner_ = &owner;
		session_ = owner.session();
		admission_ = owner.snapshotInfo().admission;
	}
}

void WatchlistModel::bind(std::function<bool()> current)
{
	if (!changing_) {
		metadata_->reset({});
		owner_ = nullptr;
		current_ = std::move(current);
	}
}

void WatchlistModel::setWritable(std::function<bool(WatchKey)> writable)
{
	writable_ = std::move(writable);
}

void WatchlistModel::setWriteRefusal(std::function<QString(WatchKey)> refusal)
{
	refusal_ = std::move(refusal);
}

WatchlistModel::Row WatchlistModel::makeRow(const WatchEntry& entry)
{
	Row row;
	row.key = entry.key;
	row.token = nextToken_++;
	row.name = entry.name;
	row.member = watch_key::isWhole(entry.key) ? QString{} : entry.member;
	row.type = watch_key::isWhole(entry.key) ? TypeId{0} : entry.type;
	row.status = QStringLiteral("Not read");
	if (!watch_key::isWhole(entry.key)) {
		row.scope = entry.scope;
		row.others = entry.others;
		row.kind = entry.kind;
		row.steps = entry.steps;
	}
	if (const auto remembered = pathFormats_.constFind(entry.name); remembered != pathFormats_.cend())
		row.format = remembered.value();
	if (watch_key::isUnresolved(entry.key)) {
		row.status = QStringLiteral("Missing");
		row.writable = false;
		return row;
	}
	row.writable = writable_ && writable_(entry.key);
	row.refusal = !row.writable && refusal_ ? refusal_(entry.key) : QString{};
	return row;
}

bool WatchlistModel::insertable(const QVector<WatchEntry>& entries) const
{
	if (changing_ || entries.isEmpty() || entries.size() > maxRows - count_ || nextToken_ == 0 ||
	    static_cast<quintptr>(entries.size() - 1) > std::numeric_limits<quintptr>::max() - nextToken_)
		return false;
	QSet<WatchKey> seen;
	for (int row = 0; row < count_; ++row)
		seen.insert(rows_[row].key);
	for (const auto& entry : entries) {
		if (entry.name.isEmpty() || seen.contains(entry.key))
			return false;
		seen.insert(entry.key);
	}
	return true;
}

bool WatchlistModel::add(quint32 endpoint, QString name)
{
	return add(WatchEntry::of(watch_key::whole(endpoint), std::move(name)));
}

bool WatchlistModel::add(const WatchEntry& entry)
{
	if (!insertable({entry}))
		return false;
	if (rows_.size() == rows_.capacity())
		rows_.reserve(rows_.capacity() >= maxRows / 2
		                  ? qsizetype(maxRows)
		                  : std::max(qsizetype(4), rows_.capacity() * 2));
	Mutation mutation{changing_};
	beginInsertRows({}, count_, count_);
	rows_.push_back(makeRow(entry));
	++count_;
	++membership_;
	endInsertRows();
	return true;
}

bool WatchlistModel::addMany(const QVector<QPair<quint32, QString>>& entries)
{
	QVector<WatchEntry> whole;
	whole.reserve(entries.size());
	for (const auto& entry : entries)
		whole.push_back(WatchEntry::of(watch_key::whole(entry.first), entry.second));
	return addMany(whole);
}

bool WatchlistModel::addMany(const QVector<WatchEntry>& entries)
{
	if (!insertable(entries))
		return false;
	rows_.reserve(qsizetype(count_) + entries.size());
	const int first = count_;
	const int last = first + static_cast<int>(entries.size()) - 1;
	Mutation mutation{changing_};
	beginInsertRows({}, first, last);
	for (const auto& entry : entries)
		rows_.push_back(makeRow(entry));
	count_ += static_cast<int>(entries.size());
	++membership_;
	endInsertRows();
	return true;
}

bool WatchlistModel::remove(int row)
{
	if (changing_ || row < 0 || row >= count_)
		return false;
	Mutation mutation{changing_};
	beginRemoveRows({}, row, row);
	rows_.removeAt(row);
	--count_;
	++membership_;
	endRemoveRows();
	return true;
}

QVector<WatchlistModel::Removed> WatchlistModel::removeIds(const QSet<WatchKey>& keys)
{
	QVector<Removed> removed;
	if (changing_ || keys.isEmpty())
		return removed;
	for (int row = 0; row < count_; ++row)
		if (keys.contains(rows_[row].key))
			removed.push_back({row, {rows_[row].key, rows_[row].name, rows_[row].member, rows_[row].type,
			                         rows_[row].scope, rows_[row].others, rows_[row].kind, rows_[row].steps}});
	if (removed.isEmpty())
		return removed;
	Mutation mutation{changing_};
	// From the last run to the first, so the rows of the runs before stay put.
	for (auto end = removed.size(); end > 0;) {
		auto start = end - 1;
		while (start > 0 && removed[start - 1].row == removed[start].row - 1)
			--start;
		const int first = removed[start].row, last = removed[end - 1].row;
		beginRemoveRows({}, first, last);
		rows_.remove(first, last - first + 1);
		count_ -= last - first + 1;
		endRemoveRows();
		end = start;
	}
	++membership_;
	return removed;
}

bool WatchlistModel::restore(const QVector<Removed>& rows)
{
	if (changing_ || rows.isEmpty() || rows.size() > maxRows - count_ || nextToken_ == 0 ||
	    static_cast<quintptr>(rows.size() - 1) > std::numeric_limits<quintptr>::max() - nextToken_)
		return false;
	QSet<WatchKey> held;
	for (int row = 0; row < count_; ++row)
		held.insert(rows_[row].key);
	// In removeIds' order, each row's place is where it was among the rows
	// put back before it, so the places must rise and fit.
	int previous = -1;
	for (int i = 0; i < rows.size(); ++i) {
		const auto& entry = rows[i];
		if (entry.entry.name.isEmpty() || held.contains(entry.entry.key) || entry.row <= previous ||
		    entry.row > count_ + i)
			return false;
		held.insert(entry.entry.key);
		previous = entry.row;
	}
	Mutation mutation{changing_};
	for (auto start = qsizetype(0); start < rows.size();) {
		auto end = start + 1;
		while (end < rows.size() && rows[end].row == rows[end - 1].row + 1)
			++end;
		const int first = rows[start].row, last = rows[end - 1].row;
		beginInsertRows({}, first, last);
		for (auto i = start; i < end; ++i) {
			rows_.insert(rows[i].row, makeRow(rows[i].entry));
			++count_;
		}
		endInsertRows();
		start = end;
	}
	++membership_;
	return true;
}

quint64 WatchlistModel::membership() const noexcept
{
	return membership_;
}

void WatchlistModel::clear()
{
	if (changing_)
		return;
	if (count_ == 0) {
		owner_ = nullptr;
		current_ = {};
		session_ = 0;
		admission_ = 0;
		return;
	}
	Mutation mutation{changing_};
	beginResetModel();
	rows_.clear();
	count_ = 0;
	++membership_;
	endResetModel();
	owner_ = nullptr;
	current_ = {};
	session_ = 0;
	admission_ = 0;
}

void WatchlistModel::invalidateValues(const QSet<quint32>* only, bool failed)
{
	if (changing_ || count_ == 0)
		return;
	Mutation mutation{changing_};
	bool any = false;
	for (int row = 0; row < count_; ++row) {
		// A row without a device keeps what it says (WL-4c).
		if (watch_key::isUnresolved(rows_[row].key))
			continue;
		// No value was ever shown: nothing to go stale. After a failed read the
		// row says the read failed (the model's word for it), not "Not read".
		if (rows_[row].text.isEmpty()) {
			if (failed && (rows_[row].status == QStringLiteral("Not read") || rows_[row].status == QStringLiteral("Pending"))) {
				rows_[row].status = QStringLiteral("ReadError");
				any = true;
			}
			continue;
		}
		if (only && !only->contains(watch_key::field(rows_[row].key)))
			continue;
		rows_[row].status = QStringLiteral("Stale");
		rows_[row].text.clear();
		any = true;
	}
	if (!any)
		return;
	// Stale is no reading: nothing past the device's range either.
	Q_EMIT dataChanged(index(0, 0), index(count_ - 1, 0),
	                   {StatusRole, TextRole, ShownTextRole, RoundedTextRole, SampleValueRole, SampleExactRole,
	                    EditorTextRole, ValueWordRole, ValueCodeRole, RangeBeyondRole,
	                    RangeStatusRole, RangeWordsRole});
}

bool WatchlistModel::setResult(int row, QString status, QString text, WatchSample sample,
                               WatchValueBits value)
{
	if (changing_ || row < 0 || row >= count_)
		return false;
	Mutation mutation{changing_};
	auto& r = rows_[row];
	r.status = std::move(status);
	r.text = std::move(text);
	bool marked = false;
	if (r.status == QStringLiteral("Ok")) {
		// A change between two readings is the device's (WL-9 E5): the first
		// reading compares with nothing, and the one after the user's write
		// is the write's own change.
		const bool differs = r.value.size != value.size ||
		                     !std::equal(r.value.bytes.begin(), r.value.bytes.begin() + value.size, value.bytes.begin());
		if (r.ownChange) {
			if (!r.writing)
				r.ownChange = false;
		} else if (r.compared && r.value.size && differs) {
			r.changedAt = nowMs();
			marked = true;
		}
		r.compared = true;
		r.sample = sample;
		r.value = value;
	}
	// A write not read back shows what was typed until a reading (WL-9 C5).
	const bool read = r.status == QStringLiteral("Ok") && !r.writing && r.writeOutcome == Outcome::Unknown;
	if (read)
		r.writeOutcome = Outcome::None;
	// A new reading can cross the device's range: the row's mark and words
	// follow it while the row is on screen.
	QList<int> roles{StatusRole, TextRole, ShownTextRole, RoundedTextRole,
	                 SampleValueRole, SampleExactRole, EditorTextRole,
	                 EditorKindRole, EditorChoicesRole, EditorChoicesTruncatedRole,
	                 TypeTextRole, CategoricalRole, ValueWordRole, ValueCodeRole,
	                 RangeBeyondRole, RangeStatusRole, RangeWordsRole};
	if (marked)
		roles.append(ChangedAtRole);
	if (read)
		roles.append(WriteOutcomeRole);
	Q_EMIT dataChanged(index(row, 0), index(row, 0), roles);
	return true;
}

QString WatchlistModel::shownText(int row) const
{
	return row >= 0 && row < count_ ? data(index(row, 0), ShownTextRole).toString() : QString{};
}

QString WatchlistModel::shownFor(int row, const QString& text) const
{
	if (row < 0 || row >= count_ || !rows_[row].value.type.valid())
		return text;
	const auto& r = rows_[row];
	const auto form = r.format.value_or(format_);
	const auto typed = watch_format::isHex(text) ? watch_format::fromHex(text, r.value.type).canonical : text;
	const auto encoded = watch_format::encode(typed.isEmpty() ? text : typed, r.value.type, form);
	if (!encoded.error.isEmpty() || !encoded.value.size)
		return text;
	const bool unbound = watch_key::isUnresolved(r.key);
	const auto* metadata = unbound ? nullptr : r.type ? metadata_->type(r.type) : metadata_->field(watch_key::field(r.key));
	const auto shown = watch_format::text(encoded.value, form, metadata ? &metadata->names : nullptr);
	return shown.isEmpty() ? text : shown;
}

bool WatchlistModel::setHeld(int row, const QString& text, const QString& reason, const QString& kind,
                             const DeviceSaid& whose)
{
	if (changing_ || row < 0 || row >= count_)
		return false;
	auto& r = rows_[row];
	r.heldText = text;
	r.heldReason = reason;
	r.heldKind = kind;
	r.heldFor = whose;
	Q_EMIT dataChanged(index(row, 0), index(row, 0), {HeldTextRole, HeldReasonRole, HeldKindRole});
	return true;
}

bool WatchlistModel::setHeld(int row, const QString& text, const QString& reason, const QString& kind, const QString& device)
{
	return setHeld(row, text, reason, kind, DeviceSaid{.description = device});
}

bool WatchlistModel::dropHeld(int row)
{
	if (changing_ || row < 0 || row >= count_ || rows_[row].heldText.isEmpty())
		return false;
	return setHeld(row, {}, {}, {});
}

QVector<WatchlistModel::Left> WatchlistModel::dropHeldExcept(const DeviceSaid& now)
{
	QVector<Left> left;
	for (int row = 0; row < count_; ++row) {
		const auto& r = rows_[row];
		if (r.heldText.isEmpty() ||
		    (sameDescription(r.heldFor, now) && sameDevice(r.heldFor, now) != SameDevice::No))
			continue;
		Left one{data(index(row, 0), NameRole).toString(), r.heldText, r.heldFor};
		if (dropHeld(row))
			left.append(std::move(one));
	}
	return left;
}

void WatchlistModel::dropHeldExcept(const QString& device)
{
	for (int row = 0; row < count_; ++row)
		if (!rows_[row].heldText.isEmpty() && rows_[row].heldFor.description != device)
			dropHeld(row);
}

void WatchlistModel::nameHeld(const DeviceSaid& whose)
{
	for (int row = 0; row < count_; ++row)
		if (auto& r = rows_[row]; !r.heldText.isEmpty() && r.heldFor.reading)
			r.heldFor = whose;
}

void WatchlistModel::doubtHeld(const QString& reason)
{
	for (int row = 0; row < count_; ++row)
		if (const auto r = rows_[row]; !r.heldText.isEmpty())
			setHeld(row, r.heldText, reason, r.heldKind, r.heldFor);
}

QString WatchlistModel::heldText(int row) const
{
	return row >= 0 && row < count_ ? rows_[row].heldText : QString{};
}

bool WatchlistModel::setWriteOutcome(int row, Outcome outcome, bool writing, const QString& written)
{
	if (changing_ || row < 0 || row >= count_)
		return false;
	auto& r = rows_[row];
	r.writeOutcome = outcome;
	r.writing = writing;
	if (writing) {
		r.writtenText = written;
		r.writtenAt = nowMs();
		r.ownChange = true;
	} else if (!written.isEmpty()) {
		r.writtenText = written;
	}
	Q_EMIT dataChanged(index(row, 0), index(row, 0), {WriteOutcomeRole, WritingRole, WrittenTextRole, WrittenAtRole, RoundedTextRole});
	return true;
}

void WatchlistModel::forgetChanges()
{
	for (int row = 0; row < count_; ++row)
		rows_[row].compared = false;
}

void WatchlistModel::setPushed(const QSet<quint32>& fields, bool stale)
{
	const quint8 mark = stale ? 2 : 1;
	for (int row = 0; row < count_; ++row) {
		auto& r = rows_[row];
		const quint8 want =
		    watch_key::isWhole(r.key) && fields.contains(watch_key::field(r.key)) ? mark : quint8{0};
		if (r.pushed == want)
			continue;
		r.pushed = want;
		Q_EMIT dataChanged(index(row, 0), index(row, 0), {PushedRole});
	}
}

void WatchlistModel::setUnsolicited(const QSet<quint32>& fields)
{
	for (int row = 0; row < count_; ++row) {
		auto& r = rows_[row];
		const bool want = watch_key::isWhole(r.key) && fields.contains(watch_key::field(r.key));
		if (r.unsolicited == want)
			continue;
		r.unsolicited = want;
		Q_EMIT dataChanged(index(row, 0), index(row, 0), {PushedRole});
	}
}

watch_format::Parts WatchlistModel::partsOf(const Row& row) const
{
	const bool unbound = watch_key::isUnresolved(row.key);
	if (!row.value.size || (row.status != QStringLiteral("Ok") && !(unbound && row.status == QStringLiteral("Stale"))))
		return {};
	const auto* metadata = unbound ? nullptr : row.type ? metadata_->type(row.type) : metadata_->field(watch_key::field(row.key));
	return watch_format::parts(row.value, row.format.value_or(format_), metadata ? &metadata->names : nullptr);
}

QString WatchlistModel::roundedOf(const Row& row) const
{
	// A form that a person chose comes first; and what was written and what was read back are compared whole.
	if (!limits_ || row.format || format_ != WatchNumberFormat::Original || row.status != QStringLiteral("Ok") || row.writeOutcome == Outcome::Differs ||
	    !row.value.size || row.value.type.enumeration)
		return {};
	const auto code = scalarCode(row.value.type.scalar);
	if (!code || !value_limits::floating(*code))
		return {};
	const auto& facts = limits_->of(row.name);
	const auto bits = facts.decimals < 0 ? std::nullopt : value_limits::bitsOf(canonicalText(row.value), *code);
	return bits ? value_limits::rounded(facts, *bits, *code) : QString{};
}

void WatchlistModel::setFormat(WatchNumberFormat format)
{
	if (changing_ || format_ == format)
		return;
	format_ = format;
	if (count_)
		Q_EMIT dataChanged(index(0, 0), index(count_ - 1, 0),
		                   {ShownTextRole, RoundedTextRole, EditorTextRole, EditorChoicesRole, ValueWordRole, ValueCodeRole, RangeTextRole});
}

bool WatchlistModel::setRowFormat(int row, std::optional<WatchNumberFormat> format)
{
	if (changing_ || row < 0 || row >= count_)
		return false;
	if (format) {
		pathFormats_.insert(rows_[row].name, *format);
		pathStamps_.insert(rows_[row].name, ++stamp_);
		// Bounded: the paths not watched now give way, the longest unset first.
		// One over the limit at a time, so one pass finds the one to go.
		if (pathFormats_.size() > formatLimit) {
			QSet<QString> watched;
			for (int at = 0; at < count_; ++at)
				watched.insert(rows_[at].name);
			while (pathFormats_.size() > formatLimit) {
				QString oldest;
				quint64 oldestStamp = std::numeric_limits<quint64>::max();
				for (auto it = pathStamps_.cbegin(); it != pathStamps_.cend(); ++it)
					if (it.value() < oldestStamp && !watched.contains(it.key())) {
						oldestStamp = it.value();
						oldest = it.key();
					}
				if (oldest.isEmpty())
					break;
				pathFormats_.remove(oldest);
				pathStamps_.remove(oldest);
			}
		}
	} else {
		pathFormats_.remove(rows_[row].name);
		pathStamps_.remove(rows_[row].name);
	}
	if (rows_[row].format == format)
		return true;
	rows_[row].format = format;
	Q_EMIT dataChanged(index(row, 0), index(row, 0),
	                   {ShownTextRole, RoundedTextRole, EditorTextRole, EditorChoicesRole, FormatRole, ValueWordRole, ValueCodeRole, RangeTextRole});
	return true;
}

bool WatchlistModel::setPathFormats(QHash<QString, WatchNumberFormat> formats)
{
	if (changing_ || formats.size() > formatLimit)
		return false;
	pathFormats_ = std::move(formats);
	// A path held already keeps when it was set (an Undo puts formats back);
	// one new to the map is as old as the others put back with it, in path
	// order, so which give way first never depends on a hash.
	QHash<QString, quint64> stamps;
	QStringList fresh;
	for (auto it = pathFormats_.cbegin(); it != pathFormats_.cend(); ++it) {
		if (const auto held = pathStamps_.constFind(it.key()); held != pathStamps_.cend())
			stamps.insert(it.key(), held.value());
		else
			fresh << it.key();
	}
	std::sort(fresh.begin(), fresh.end());
	for (const auto& path : std::as_const(fresh))
		stamps.insert(path, ++stamp_);
	pathStamps_ = std::move(stamps);
	for (int row = 0; row < count_; ++row) {
		const auto remembered = pathFormats_.constFind(rows_[row].name);
		rows_[row].format = remembered != pathFormats_.cend() ? std::optional(remembered.value()) : std::nullopt;
	}
	if (count_)
		Q_EMIT dataChanged(index(0, 0), index(count_ - 1, 0),
		                   {ShownTextRole, RoundedTextRole, EditorTextRole, EditorChoicesRole, FormatRole, ValueWordRole, ValueCodeRole,
		                    RangeTextRole});
	return true;
}

quint64 WatchlistModel::unbindAll(quint64 next)
{
	if (changing_ || !count_)
		return next;
	Mutation mutation{changing_};
	// The bound rows are numbered in the order the tree shows them - Field,
	// then value - so siblings keep their order while there is no device; a
	// row unbound before keeps its smaller number, and its place before them.
	QVector<int> bound;
	for (int row = 0; row < count_; ++row)
		if (!watch_key::isUnresolved(rows_[row].key))
			bound.append(row);
	const auto treeOrder = [](WatchKey key) { return ((key & 0xffffffffULL) << 32) | (key >> 32); };
	std::stable_sort(bound.begin(), bound.end(),
	                 [&](int a, int b) { return treeOrder(rows_[a].key) < treeOrder(rows_[b].key); });
	// A second call (every poll while disconnected) changes and says nothing.
	int first = -1;
	int last = -1;
	const auto changed = [&](int row) {
		first = first < 0 ? row : std::min(first, row);
		last = std::max(last, row);
	};
	// With no device a row says nothing of devices: its last value, stale, or
	// nothing if it was never read - even one a device lacked before.
	for (int row = 0; row < count_; ++row) {
		auto& r = rows_[row];
		const auto status = r.text.isEmpty() ? QString{} : QStringLiteral("Stale");
		if (watch_key::isUnresolved(r.key) && r.status != status) {
			r.status = status;
			r.refusal.clear();
			changed(row);
		}
	}
	for (qsizetype at = 0; at < bound.size(); ++at) {
		const int row = bound.at(at);
		auto& r = rows_[row];
		// The last value stays as it was shown, in the row's format. Nothing of
		// the descriptor stays: the next device may number its types differently.
		const auto* metadata = r.type ? metadata_->type(r.type) : metadata_->field(watch_key::field(r.key));
		r.rounded = roundedOf(r);
		if (r.value.size) {
			const auto shown = watch_format::text(r.value, r.format.value_or(format_),
			                                      metadata ? &metadata->names : nullptr);
			if (!shown.isEmpty())
				r.text = shown;
		}
		if (metadata)
			r.typeLabel = metadata->label;
		const auto was = r.key;
		r.key = watch_key::unresolved(next + static_cast<quint64>(at));
		Q_EMIT rowKeyChanged(was, r.key);
		r.status = r.text.isEmpty() ? QString{} : QStringLiteral("Stale");
		r.writable = false;
		r.refusal.clear();
		r.scope.clear();
		r.others = 0;
		r.steps.clear();
		r.type = 0;
		r.sample = {};
		changed(row);
	}
	next += static_cast<quint64>(bound.size());
	if (first < 0)
		return next;
	if (!bound.isEmpty())
		++membership_;
	Q_EMIT dataChanged(index(first, 0), index(last, 0));
	return next;
}

bool WatchlistModel::hasBound() const
{
	for (int row = 0; row < count_; ++row)
		if (!watch_key::isUnresolved(rows_[row].key))
			return true;
	return false;
}

bool WatchlistModel::rebindRow(int row, const QString& path, const QVector<WatchEntry>& entries)
{
	if (changing_ || row < 0 || row >= count_ || !watch_key::isUnresolved(rows_[row].key) ||
	    rows_[row].name != path || entries.size() > maxRows - count_ + 1)
		return false;
	QSet<WatchKey> held;
	for (int at = 0; at < count_; ++at)
		held.insert(rows_[at].key);
	for (const auto& entry : entries)
		if (held.contains(entry.key))
			return false;
	Mutation mutation{changing_};
	if (entries.isEmpty()) {
		beginRemoveRows({}, row, row);
		rows_.removeAt(row);
		--count_;
		++membership_;
		endRemoveRows();
		return true;
	}
	// The first value takes the row's place, keeping its last text until read,
	// and a text held in it (WL-9 C4; the provider drops one of another device).
	auto first = makeRow(entries.first());
	first.token = rows_[row].token;
	first.text = rows_[row].text;
	first.heldText = rows_[row].heldText;
	first.heldReason = rows_[row].heldReason;
	first.heldKind = rows_[row].heldKind;
	first.heldFor = rows_[row].heldFor;
	first.status = first.text.isEmpty() ? QStringLiteral("Not read") : QStringLiteral("Stale");
	if (!first.format)
		first.format = rows_[row].format;
	rows_[row] = std::move(first);
	++membership_;
	Q_EMIT dataChanged(index(row, 0), index(row, 0));
	if (entries.size() > 1) {
		beginInsertRows({}, row + 1, row + static_cast<int>(entries.size()) - 1);
		for (qsizetype at = 1; at < entries.size(); ++at)
			rows_.insert(row + at, makeRow(entries.at(at)));
		count_ += static_cast<int>(entries.size()) - 1;
		endInsertRows();
	}
	return true;
}

bool WatchlistModel::markMissing(int row, const QString& path, const QString& reason)
{
	if (changing_ || row < 0 || row >= count_ || !watch_key::isUnresolved(rows_[row].key) || rows_[row].name != path)
		return false;
	Mutation mutation{changing_};
	// Not on the device, or on it but not a value to watch (a Command, a name
	// two Fields share, no room): the reason is the row's refusal.
	rows_[row].status = reason.isEmpty() ? QStringLiteral("Missing") : QStringLiteral("Unwatchable");
	rows_[row].refusal = reason;
	Q_EMIT dataChanged(index(row, 0), index(row, 0));
	return true;
}

bool WatchlistModel::isUnbound(int row) const
{
	return row >= 0 && row < count_ && watch_key::isUnresolved(rows_[row].key);
}

std::optional<WatchNumberFormat> WatchlistModel::rowFormat(int row) const
{
	return row >= 0 && row < count_ ? rows_[row].format : std::nullopt;
}

QString WatchlistModel::writableText(int row) const
{
	if (row < 0 || row >= count_ || rows_[row].status != QStringLiteral("Ok"))
		return {};
	return canonicalText(rows_[row].value);
}

WatchValueType WatchlistModel::valueType(int row) const
{
	return row >= 0 && row < count_ ? rows_[row].value.type : WatchValueType{};
}

quint32 WatchlistModel::id(int row) const noexcept
{
	return row >= 0 && row < count_ ? watch_key::field(rows_[row].key) : 0;
}

WatchKey WatchlistModel::key(int row) const noexcept
{
	return row >= 0 && row < count_ ? rows_[row].key : 0;
}

QString WatchlistModel::member(int row) const
{
	return row >= 0 && row < count_ ? rows_[row].member : QString{};
}

int WatchlistModel::rowOfName(const QString& path) const
{
	for (int row = 0; row < count_; ++row)
		if (rows_[row].name == path)
			return row;
	return -1;
}

QStringList WatchlistModel::rangeBeyondNames() const
{
	QStringList names;
	if (!limits_)
		return names;
	for (int row = 0; row < count_; ++row)
		if (data(index(row, 0), RangeBeyondRole).toInt() != 0)
			names << rows_[row].name;
	return names;
}

int WatchlistModel::rowOf(WatchKey key) const
{
	// Every change of the rows moves membership_ once it is done; rebuilt on
	// first use after. While rows are changing, looked up row by row.
	if (changing_) {
		for (int row = 0; row < count_; ++row)
			if (rows_[row].key == key)
				return row;
		return -1;
	}
	if (rowOfMembership_ != membership_) {
		rowOf_.clear();
		rowOf_.reserve(count_);
		for (int row = 0; row < count_; ++row)
			rowOf_.insert(rows_[row].key, row);
		rowOfMembership_ = membership_;
	}
	return rowOf_.value(key, -1);
}

int WatchlistModel::count() const noexcept
{
	return count_;
}

bool WatchlistModel::changing() const noexcept
{
	return changing_;
}

QModelIndex WatchlistModel::index(int row, int column, const QModelIndex& parent) const
{
	return !parent.isValid() && column == 0 && row >= 0 && row < count_
	           ? createIndex(row, column, rows_[row].token)
	           : QModelIndex{};
}

int WatchlistModel::rowCount(const QModelIndex& parent) const
{
	return parent.isValid() ? 0 : count_;
}

QVariant WatchlistModel::data(const QModelIndex& index, int role) const
{
	if (!index.isValid() || index.model() != this || index.column() != 0 || index.row() < 0 ||
	    index.row() >= count_ || index.internalId() != rows_[index.row()].token)
		return {};
	const auto& row = rows_[index.row()];
	// A row without a device (WL-4c) belongs to no session: it shows its last
	// value as it was, stale, and nothing of any descriptor.
	const bool unbound = watch_key::isUnresolved(row.key);
	if (!unbound && ((current_ && !current_()) ||
	    (owner_ && (!owner_->isCurrent() || owner_->session() != session_ ||
	                owner_->snapshotInfo().admission != admission_)))) {
		if (role == StatusRole)
			return QStringLiteral("Stale");
		if (role == TextRole || role == ShownTextRole || role == RoundedTextRole || role == ValueWordRole || role == ValueCodeRole)
			return QString{};
		if (role == SampleValueRole)
			return QVariant();
		if (role == SampleExactRole)
			return false;
		if (role >= EditorTextRole && role <= CategoricalRole)
			return {};
	}
	const auto* metadata = unbound ? nullptr
	                       : row.type ? metadata_->type(row.type) : metadata_->field(watch_key::field(row.key));
	const auto kind = metadata ? metadata->kind
	                  : row.value.type.enumeration ? QStringLiteral("enum")
	                  : row.value.type.scalar == WatchScalar::Boolean ? QStringLiteral("bool")
	                  : QStringLiteral("text");
	switch (role) {
		case EndpointIdRole:
			return unbound ? 0u : watch_key::field(row.key);
		case WatchKeyRole:
			return qulonglong(row.key);
		case MemberRole:
			return row.member;
		case WriteScopeRole:
			if (watch_key::isWhole(row.key) || row.scope.isEmpty() || row.others == 0)
				return QVariantMap{};
			return QVariantMap{{QStringLiteral("field"), row.scope},
			                   {QStringLiteral("others"), row.others},
			                   {QStringLiteral("kind"), row.kind == WatchEntry::Kind::Members ? QStringLiteral("members")
			                                            : row.kind == WatchEntry::Kind::Elements
			                                                ? QStringLiteral("elements")
			                                                : QStringLiteral("values")}};
		case WriteRefusalRole:
			return row.refusal;
		case LeafStartRole:
			// The last path step: an element "[3]", or a name after the last
			// "/" or "." (PathGrammar.hpp).
			return int(path_grammar::leafStart(row.name));
		case AccessRole:
			if (watch_key::isUnresolved(row.key))
				return QString{};
			return row.writable ? QStringLiteral("rw") : QStringLiteral("r-");
		case PathTypesRole: {
			QStringList types;
			const auto* field = metadata_ && !unbound ? metadata_->field(watch_key::field(row.key)) : nullptr;
			if (!field)
				return types;
			types.append(field->label);
			for (const auto step : row.steps) {
				const auto* type = metadata_->type(step);
				types.append(type ? type->label : QString{});
			}
			return types;
		}
		case NameRole:
		case Qt::DisplayRole:
			return row.name;
		case StatusRole:
			return row.status;
		case TextRole:
			return row.text;
		case SampleValueRole:
			return row.status == QStringLiteral("Ok") ? row.sample.role() : QVariant();
		case SampleExactRole:
			return row.status == QStringLiteral("Ok") && row.sample.exact;
		case WritableRole:
			return row.writable;
		case EditorTextRole:
			// A number's editor opens in hex when the row shows hex; choices
			// (a bool, an enum) match their canonical codes.
			if (row.status != QStringLiteral("Ok"))
				return QString{};
			if (kind == QStringLiteral("text") && row.format.value_or(format_) == WatchNumberFormat::Hex)
				return watch_format::text(row.value, WatchNumberFormat::Hex);
			return canonicalText(row.value);
		case ShownTextRole: {
			// Not read, or a failure's text: as the row has it.
			if (unbound && row.value.size && row.status == QStringLiteral("Stale")) {
				const auto form = row.format.value_or(format_);
				if (form == WatchNumberFormat::Original)
					return row.text;
				const auto shown = watch_format::text(row.value, form, nullptr);
				return shown.isEmpty() ? row.text : shown;
			}
			if (!row.value.size || row.status != QStringLiteral("Ok"))
				return row.text;
			const auto shown = watch_format::text(row.value, row.format.value_or(format_),
			                                      metadata ? &metadata->names : nullptr);
			return shown.isEmpty() ? row.text : shown;
		}
		case RoundedTextRole:
			return !unbound ? roundedOf(row)
			       : row.status == QStringLiteral("Stale") && !row.format && format_ == WatchNumberFormat::Original ? row.rounded : QString{};
		case FormatRole:
			return row.format ? watch_format::name(*row.format) : QString{};
		case ValueWordRole:
			return partsOf(row).word;
		case ValueCodeRole: {
			const auto parts = partsOf(row);
			return parts.word.isEmpty() ? QString{} : parts.code;
		}
		case HeldTextRole:
			return row.heldText;
		case HeldReasonRole:
			return row.heldReason;
		case HeldKindRole:
			return row.heldKind;
		case WriteOutcomeRole:
			return int(row.writeOutcome);
		case WritingRole:
			return row.writing;
		case WrittenTextRole:
			return row.writtenText;
		case WrittenAtRole:
			return double(row.writtenAt);
		case ChangedAtRole:
			return double(row.changedAt);
		case PushedRole:
			return int(row.pushed != 0 ? row.pushed : row.unsolicited ? 3 : 0);
		case UnitRole:
		case LimitsHintRole:
		case RangeBeyondRole:
		case RangeStatusRole:
		case RangeWordsRole:
		case RangeTextRole:
		case DefaultShortRole:
		case DefaultWordsRole:
		case DefaultTextRole: {
			if (unbound || !limits_)
				return role == RangeBeyondRole ? QVariant(0) : QVariant(QString{});
			const auto& facts = limits_->of(row.name);
			if (role == UnitRole)
				return facts.unit;
			if (role == RangeTextRole) {
				// The Range column in the row's form: an integer's in hex in Hex (E4).
				const auto both = row.format.value_or(format_) == WatchNumberFormat::Hex ? value_limits::rangeHex(facts) : QString{};
				return both.isEmpty() ? value_limits::rangeWords(facts, false) : both;
			}
			if (role == DefaultShortRole)
				return facts.defaultBare.isEmpty() ? facts.defaultWords : facts.defaultBare;
			if (role == DefaultWordsRole)
				return facts.defaultWords;
			if (role == DefaultTextRole)
				return facts.defaultText;
			if (role == LimitsHintRole)
				return value_limits::hint(facts);
			auto where = value_limits::Beyond::Within;
			if (facts.range && row.status == QStringLiteral("Ok") && row.value.size && !row.value.type.enumeration) {
				const auto code = static_cast<ScalarCode>(row.value.type.scalar);
				if (const auto bits = value_limits::bitsOf(canonicalText(row.value), code))
					where = value_limits::beyond(facts, *bits);
			}
			if (role == RangeBeyondRole)
				return int(where);
			return role == RangeStatusRole ? value_limits::beyondStatus(where) : value_limits::beyondWords(facts, where);
		}
		case EditorKindRole:
			return kind;
		case EditorChoicesRole:
			if (metadata && kind == QStringLiteral("enum"))
				return enumChoices(metadata->choices, metadata->names, row.value,
				                   row.status == QStringLiteral("Ok") && row.value.size, row.format.value_or(format_));
			if (metadata) return metadata->choices;
			return kind == QStringLiteral("bool") ? detail::booleanEditorChoices() : QVariantList{};
		case EditorChoicesTruncatedRole:
			return metadata && metadata->truncated;
		case TypeTextRole:
			// The name the device gave an enum outlives the device, as the row's last value does.
			return metadata ? metadata->label
			       : unbound && !row.typeLabel.isEmpty() ? row.typeLabel : fallbackTypeText(row.value.type);
		case CategoricalRole:
			return kind == QStringLiteral("bool") || kind == QStringLiteral("enum");
		default:
			return {};
	}
}

QHash<int, QByteArray> WatchlistModel::roleNames() const
{
	return {{EndpointIdRole, "endpointId"},
	        {NameRole, "name"},
	        {StatusRole, "status"},
	        {TextRole, "text"},
	        {SampleValueRole, "sampleValue"},
	        {SampleExactRole, "sampleExact"},
	        {WritableRole, "writable"},
	        {EditorTextRole, "editorText"},
	        {EditorKindRole, "editorKind"},
	        {EditorChoicesRole, "editorChoices"},
	        {EditorChoicesTruncatedRole, "editorChoicesTruncated"},
	        {TypeTextRole, "typeText"},
	        {CategoricalRole, "categorical"},
	        {WatchKeyRole, "watchKey"},
	        {MemberRole, "member"},
	        {WriteScopeRole, "writeScope"},
	        {WriteRefusalRole, "writeRefusal"},
	        {LeafStartRole, "leafStart"},
	        {AccessRole, "access"},
	        {PathTypesRole, "pathTypes"},
	        {ShownTextRole, "shownText"},
	        {FormatRole, "format"},
	        {ValueWordRole, "valueWord"},
	        {ValueCodeRole, "valueCode"},
	        {HeldTextRole, "heldText"},
	        {HeldReasonRole, "heldReason"},
	        {HeldKindRole, "heldKind"},
	        {WriteOutcomeRole, "writeOutcome"},
	        {WritingRole, "writing"},
	        {WrittenTextRole, "writtenText"},
	        {WrittenAtRole, "writtenAt"},
	        {ChangedAtRole, "changedAt"},
	        {PushedRole, "pushed"},
	        {UnitRole, "unit"},
	        {LimitsHintRole, "limitsHint"},
	        {RangeBeyondRole, "rangeBeyond"},
	        {RangeStatusRole, "rangeStatus"},
	        {RangeWordsRole, "rangeWords"},
	        {RangeTextRole, "rangeText"},
	        {DefaultShortRole, "defaultShort"},
	        {DefaultWordsRole, "defaultWords"},
	        {DefaultTextRole, "defaultText"},
	        {RoundedTextRole, "roundedText"}};
}

QString WatchlistModel::formatValue(const telemetry::runtime::DynamicValueView& value)
{
	if (!value.valid())
		return {};
#define WATCH_INTEGER(T)                                                                           \
	if (const auto result = value.get<T>(); result)                                                \
	return number(result.value)
	WATCH_INTEGER(bool);
	WATCH_INTEGER(std::uint8_t);
	WATCH_INTEGER(std::int8_t);
	WATCH_INTEGER(std::uint16_t);
	WATCH_INTEGER(std::int16_t);
	WATCH_INTEGER(std::uint32_t);
	WATCH_INTEGER(std::int32_t);
	WATCH_INTEGER(std::uint64_t);
	WATCH_INTEGER(std::int64_t);
#undef WATCH_INTEGER
	const auto bytes = value.bytes();
	if (!bytes)
		return {};
	if (const auto result = value.get<float>(); result)
		return floating(result.value, bytes.value);
	if (const auto result = value.get<double>(); result)
		return floating(result.value, bytes.value);
	const auto name = value.enumName();
	if (!name)
		return {};
	QString digits;
#define WATCH_ENUM(T)                                                                              \
	if (const auto result = value.enumUnderlying<T>(); result)                                     \
	digits = number(result.value)
	WATCH_ENUM(std::uint8_t);
	WATCH_ENUM(std::int8_t);
	WATCH_ENUM(std::uint16_t);
	WATCH_ENUM(std::int16_t);
	WATCH_ENUM(std::uint32_t);
	WATCH_ENUM(std::int32_t);
	WATCH_ENUM(std::uint64_t);
	WATCH_ENUM(std::int64_t);
#undef WATCH_ENUM
	if (digits.isEmpty())
		return {};
	return name.value.known
	           ? QString::fromUtf8(name.value.name.data(), qsizetype(name.value.name.size())) +
	                 QStringLiteral(" (") + digits + QLatin1Char(')')
	           : QCoreApplication::translate("WatchlistModel", "Unknown (%1)").arg(digits);
}

WatchSample WatchlistModel::sampleOf(const telemetry::runtime::DynamicValueView& value)
{
	if (!value.valid())
		return {};
	if (const auto result = value.get<bool>(); result)
		return WatchSample::ofUnsigned(result.value ? 1u : 0u);
#define WATCH_SIGNED(T)                                                                            \
	if (const auto result = value.get<T>(); result)                                                \
	return WatchSample::ofSigned(result.value)
#define WATCH_UNSIGNED(T)                                                                          \
	if (const auto result = value.get<T>(); result)                                                \
	return WatchSample::ofUnsigned(result.value)
	WATCH_UNSIGNED(std::uint8_t);
	WATCH_SIGNED(std::int8_t);
	WATCH_UNSIGNED(std::uint16_t);
	WATCH_SIGNED(std::int16_t);
	WATCH_UNSIGNED(std::uint32_t);
	WATCH_SIGNED(std::int32_t);
	WATCH_UNSIGNED(std::uint64_t);
	WATCH_SIGNED(std::int64_t);
	if (const auto result = value.get<float>(); result)
		return WatchSample::ofFloating(result.value);
	if (const auto result = value.get<double>(); result)
		return WatchSample::ofFloating(result.value);
#undef WATCH_SIGNED
#undef WATCH_UNSIGNED
#define WATCH_ENUM_SIGNED(T)                                                                       \
	if (const auto result = value.enumUnderlying<T>(); result)                                     \
	return WatchSample::ofSigned(result.value)
#define WATCH_ENUM_UNSIGNED(T)                                                                     \
	if (const auto result = value.enumUnderlying<T>(); result)                                     \
	return WatchSample::ofUnsigned(result.value)
	WATCH_ENUM_UNSIGNED(std::uint8_t);
	WATCH_ENUM_SIGNED(std::int8_t);
	WATCH_ENUM_UNSIGNED(std::uint16_t);
	WATCH_ENUM_SIGNED(std::int16_t);
	WATCH_ENUM_UNSIGNED(std::uint32_t);
	WATCH_ENUM_SIGNED(std::int32_t);
	WATCH_ENUM_UNSIGNED(std::uint64_t);
	WATCH_ENUM_SIGNED(std::int64_t);
#undef WATCH_ENUM_SIGNED
#undef WATCH_ENUM_UNSIGNED
	return {};
}
} // namespace telemetry::ux
