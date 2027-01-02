// The Watchlist's readings kept in memory for the live Plot (LP-1). MIT.
#include "WatchTraces.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QLocale>
#include <QtCore/QMetaObject>
#include <QtQml/QJSEngine>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QSet>
#include <QtCore/QThread>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace telemetry::ux {
namespace {
constexpr double noValue = std::numeric_limits<double>::quiet_NaN();

bool isSigned(WatchScalar scalar) noexcept
{
	return scalar == WatchScalar::S8 || scalar == WatchScalar::S16 || scalar == WatchScalar::S32 ||
	       scalar == WatchScalar::S64;
}

// A read the device answered whole: the recording's own rule for a sample
// that is not a gap.
bool answered(const WatchFrame& frame, const WatchFrameRow& row) noexcept
{
	return frame.phase == WatchCompletionPhase::Current && !frame.native.client && !frame.native.dispatch &&
	       !frame.native.endpoint && !frame.native.codec && !frame.native.value && !row.itemStatus &&
	       !row.valueStatus && row.value.size > 0;
}
} // namespace

std::optional<double> plotValue(const WatchValueBits& value) noexcept
{
	if (!value.type.valid() || value.size != value.type.width)
		return std::nullopt;
	quint64 bits = 0;
	for (unsigned i = 0; i < value.size; ++i)
		bits |= quint64(std::to_integer<quint8>(value.bytes[i])) << (8 * i);
	switch (value.type.scalar) {
		case WatchScalar::Boolean:
			return bits <= 1 ? std::optional<double>(double(bits)) : std::nullopt;
		case WatchScalar::F32: {
			static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
			const auto narrow = quint32(bits);
			float number;
			std::memcpy(&number, &narrow, sizeof(number));
			return std::isfinite(number) ? std::optional<double>(double(number)) : std::nullopt;
		}
		case WatchScalar::F64: {
			static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
			double number;
			std::memcpy(&number, &bits, sizeof(number));
			return std::isfinite(number) ? std::optional<double>(number) : std::nullopt;
		}
		case WatchScalar::Unknown:
			return std::nullopt;
		default:
			break;
	}
	constexpr quint64 exact = (quint64{1} << 53) - 1;
	const unsigned width = value.size * 8u;
	if (isSigned(value.type.scalar) && (bits & (quint64{1} << (width - 1)))) {
		const quint64 mask = width == 64 ? ~quint64{0} : (quint64{1} << width) - 1;
		const quint64 magnitude = ((~bits) & mask) + 1;
		return magnitude <= exact ? std::optional<double>(-double(magnitude)) : std::nullopt;
	}
	return bits <= exact ? std::optional<double>(double(bits)) : std::nullopt;
}

WatchTraces::WatchTraces(QObject* parent) : WatchTraces(std::make_shared<Store>(), parent) {}

WatchTraces::WatchTraces(std::shared_ptr<Store> store, QObject* parent)
    : QObject(parent), store_(std::move(store)),
      target_([this](const QString& kind, const QVariantMap& state,
                     const QStringList& keys) { return apply(kind, state, keys); },
              [] { return QString{}; })
{
	store_->views.append(this);
}

WatchTraces::~WatchTraces()
{
	store_->views.removeAll(this);
	store_->views.removeAll(nullptr);
}

WatchTraces* WatchTraces::newPlot(QObject* parent)
{
	auto* plot = new WatchTraces(store_, parent);
	// The caller's parent owns it, never QML's collector.
	QJSEngine::setObjectOwnership(plot, QJSEngine::CppOwnership);
	return plot;
}

bool WatchTraces::plottedAnywhere(const QString& path) const
{
	for (const auto& view : std::as_const(store_->views))
		if (view && view->plotted_.contains(path))
			return true;
	return false;
}

void WatchTraces::setHistory(UndoHistory* history)
{
	if (history_ == history)
		return;
	history_ = history;
	Q_EMIT historyChanged();
}

int WatchTraces::record(const QString& text, const QString& kind, QVariantMap before, QVariantMap after,
                        const QString& mergeKey)
{
	if (quiet_ || !history_)
		return 0;
	return history_->record(text, {UndoPart{&target_, kind, std::move(before), std::move(after)}}, mergeKey);
}

QVariantMap WatchTraces::curveFragment(const QString& path) const
{
	return {{QStringLiteral("order"), int(plotted_.indexOf(path))},
	        {QStringLiteral("colourIndex"), colors_.value(path, -1)}};
}

QVariantMap WatchTraces::lookState(const QString& path) const
{
	const auto look = appearance_.constFind(path);
	if (look == appearance_.cend())
		return {};
	return {{path, QVariantMap{{QStringLiteral("color"), look->color},
	                           {QStringLiteral("k"), look->multiplier},
	                           {QStringLiteral("b"), look->offset},
	                           {QStringLiteral("points"), look->points}}}};
}

int WatchTraces::freeColor() const
{
	QSet<int> used;
	for (const auto& shown : plotted_)
		used.insert(colors_.value(shown, -1));
	int color = 0;
	while (used.contains(color) && color < limit)
		++color;
	return color % limit;
}

UndoOutcome WatchTraces::apply(const QString& kind, const QVariantMap& state, const QStringList& keys)
{
	const QScopedValueRollback<bool> quiet(quiet_, true);
	if (kind == QStringLiteral("plot.points")) {
		setShowPoints(state.value(QString{}).toBool());
		return {};
	}
	if (kind == QStringLiteral("plot.limits")) {
		setShowLimits(state.value(QString{}).toBool());
		return {};
	}
	if (kind == QStringLiteral("plot.stack")) {
		setStacked(state.value(QString{}).toBool());
		return {};
	}
	if (kind == QStringLiteral("plot.look")) {
		for (const auto& path : keys) {
			const auto look = state.value(path).toMap();
			Appearance put;
			put.color = look.value(QStringLiteral("color")).toString();
			put.multiplier = look.value(QStringLiteral("k"), 1.0).toDouble();
			put.offset = look.value(QStringLiteral("b"), 0.0).toDouble();
			put.points = look.value(QStringLiteral("points")).toInt();
			if (!state.contains(path) || put.plain())
				appearance_.remove(path);
			else
				appearance_.insert(path, put);
		}
		++appearanceRevision_;
		Q_EMIT appearanceChanged();
		return {};
	}
	// "plot.curves": those it says are off, off; those it says are on, back
	// in their places with their colours, a colour another curve took since
	// given up for the first free one.
	int applied = 0;
	QStringList gone, already, full;
	QVector<QPair<int, QString>> in;
	for (const auto& path : keys) {
		if (!state.contains(path)) {
			if (plotted_.removeAll(path) > 0)
				++applied;
			else
				gone << path;
			continue;
		}
		if (plotted_.contains(path))
			already << path;
		else
			in.push_back({state.value(path).toMap().value(QStringLiteral("order")).toInt(), path});
	}
	std::sort(in.begin(), in.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
	for (const auto& [order, path] : std::as_const(in)) {
		if (plotted_.size() >= limit) {
			full << path;
			continue;
		}
		int color = state.value(path).toMap().value(QStringLiteral("colourIndex"), -1).toInt();
		for (const auto& shown : std::as_const(plotted_))
			if (colors_.value(shown, -1) == color)
				color = -1;
		colors_.insert(path, color >= 0 && color < limit ? color : freeColor());
		plotted_.insert(std::clamp(order, 0, int(plotted_.size())), path);
		++applied;
	}
	if (applied > 0)
		Q_EMIT plottedChanged();
	QStringList notes;
	const auto said = [&notes](const QStringList& paths, const QString& one, const QString& many) {
		if (paths.size() == 1)
			notes << one.arg(paths.first());
		else if (paths.size() > 1)
			notes << many.arg(paths.size());
	};
	said(full, tr("the Plot holds %1 curves, so %2 is not on it").arg(limit).arg(QStringLiteral("%1")),
	     tr("the Plot holds %1 curves, so %2 are not on it").arg(limit).arg(QStringLiteral("%L1 values")));
	said(already, tr("%1 is on the Plot already"), tr("%L1 values are on the Plot already"));
	said(gone, tr("%1 is no longer on the Plot"), tr("%L1 values are no longer on the Plot"));
	if (applied == 0)
		return {UndoOutcome::Kind::Skipped, notes.join(QStringLiteral("; "))};
	return {notes.isEmpty() ? UndoOutcome::Kind::Done : UndoOutcome::Kind::Partial, notes.join(QStringLiteral("; "))};
}

qint64 WatchTraces::nowNs() noexcept
{
	return WatchTimestamp::now().monotonicNs;
}

void WatchTraces::setPaths(quint64 membership, QHash<quint64, QString> paths, QHash<QString, bool> categorical, qint64 at)
{
	// A value that leaves the Watchlist, or comes back to it, breaks its
	// line there: the time it was not read is not drawn as if it were.
	QSet<QString> before, after;
	for (const auto& path : std::as_const(store_->paths))
		before.insert(path);
	for (const auto& path : std::as_const(paths))
		after.insert(path);
	// Just before the frame that brought the change, so its reading comes
	// after the break, never before it.
	const auto when = at ? at - 1 : nowNs();
	bool broke = false;
	for (auto it = store_->traces.begin(); it != store_->traces.end(); ++it)
		if (before.contains(it.key()) != after.contains(it.key()) && !it->readings.empty() &&
		    !std::isnan(it->readings.back().value)) {
			push(*it, {std::max(when, it->readings.back().ns), noValue});
			broke = true;
		}
	store_->membership = membership;
	store_->watched = std::move(after);
	store_->watched.unite(store_->fed);
	store_->paths = std::move(paths);
	store_->categorical = std::move(categorical);
	if (broke) {
		++store_->revision;
		announce();
	}
}

void WatchTraces::append(const WatchFrame& frame)
{
	if (!store_->anchor.monotonicNs && frame.completed.monotonicNs)
		store_->anchor = frame.completed;
	const auto ns = frame.completed.monotonicNs;
	const int rows = std::clamp(frame.count, 0, int(frame.rows.size()));
	bool any = false;
	for (int i = 0; i < rows; ++i) {
		const auto& row = frame.rows[std::size_t(i)];
		const auto path = store_->paths.value(quint64(row.id) | quint64(row.leaf) << 32);
		if (path.isEmpty())
			continue;
		auto& trace = store_->traces[path];
		const auto& type = row.value.type;
		trace.categorical = store_->categorical.value(path, type.scalar == WatchScalar::Boolean || type.enumeration);
		// Another type for the same path (another device): a new line.
		if (type.valid() && trace.type.valid() &&
		    (type.typeId != trace.type.typeId || type.scalar != trace.type.scalar || type.enumeration != trace.type.enumeration) &&
		    !trace.readings.empty() && !std::isnan(trace.readings.back().value))
			push(trace, {ns, noValue});
		if (type.valid())
			trace.type = type;
		const bool answeredRow = answered(frame, row);
		// A value with a status nobody set is a frame built by hand and left at its
		// defaults: it would draw nothing and say nothing.
		if (!answeredRow && !store_->warnedDefaults && frame.phase == WatchCompletionPhase::Current && row.value.size > 0 &&
		    (frame.native.value == -1 || row.itemStatus == -1 || row.valueStatus == -1)) {
			store_->warnedDefaults = true;
			qWarning("WatchTraces::append(frame): %s carries a value but a status left at -1 (native.value, itemStatus, "
			         "valueStatus), so it is drawn as a gap; set them to 0 for a reading, or use append(path, reading)",
			         qPrintable(path));
		}
		const auto number = answeredRow ? plotValue(row.value) : std::nullopt;
		push(trace, {ns, number ? *number : noValue});
		any = true;
	}
	if (!any)
		return;
	// Reading again: the pause ends at this reading. A drained read is the
	// last of the old run, not the first of a new one.
	const auto connection = frame.source.nativeSession;
	if (!store_->pauses.empty() && !store_->pauses.back().toNs && frame.phase != WatchCompletionPhase::Drained) {
		auto& pause = store_->pauses.back();
		pause.toNs = std::max(ns, pause.fromNs);
		pause.before = store_->readOver;
		pause.after = connection;
		(void)judge(pause);
	}
	store_->readOver = connection;
	if (store_->total > keptTotal)
		enforceCap();
	store_->newestNs = std::max(store_->newestNs, ns);
	++store_->revision;
	announce();
}

void WatchTraces::append(const QString& path, TraceReading reading)
{
	append(path, std::span<const TraceReading>(&reading, 1));
}

void WatchTraces::append(const QString& path, std::span<const TraceReading> readings)
{
	Q_ASSERT_X(QThread::currentThread() == thread(), "WatchTraces::append",
	           "readings are appended on the thread the WatchTraces lives in");
	if (path.isEmpty() || readings.empty())
		return;
	if (!store_->anchor.monotonicNs)
		store_->anchor = WatchTimestamp::now();
	auto& trace = store_->traces[path];
	// The numbers are what a type the decoder would have made of them: one
	// that plots (setRecorded's own rule).
	if (!trace.type.valid())
		trace.type = {1, WatchScalar::F64, 8, false};
	trace.categorical = store_->categorical.value(path, false);
	store_->fed.insert(path);
	store_->watched.insert(path);
	qint64 newest = 0, earliestAfter = std::numeric_limits<qint64>::max();
	const bool open = !store_->pauses.empty() && !store_->pauses.back().toNs;
	const qint64 from = open ? store_->pauses.back().fromNs : 0;
	for (const auto& reading : readings) {
		push(trace, reading);
		newest = std::max(newest, reading.ns);
		if (reading.ns >= from)
			earliestAfter = std::min(earliestAfter, reading.ns);
	}
	// Reading again: an open pause ends at the earliest reading after it, whatever the
	// order of a burst; readings from before it leave it open.
	if (open && earliestAfter != std::numeric_limits<qint64>::max())
		store_->pauses.back().toNs = earliestAfter;
	if (store_->total > keptTotal)
		enforceCap();
	store_->newestNs = std::max(store_->newestNs, newest);
	++store_->revision;
	announce();
}

void WatchTraces::push(Trace& trace, const TraceReading& reading)
{
	auto& readings = trace.readings;
	// Readings are kept in time order; one out of order joins at its place.
	if (readings.empty() || readings.back().ns <= reading.ns)
		readings.push_back(reading);
	else
		readings.insert(std::upper_bound(readings.begin(), readings.end(), reading.ns,
		                                 [](qint64 at, const TraceReading& r) { return at < r.ns; }),
		                reading);
	++store_->total;
	while (readings.size() > keptReadings || (readings.size() > 1 && readings.back().ns - readings.front().ns > keptNs)) {
		readings.pop_front();
		--store_->total;
	}
}

// Over the cap: the oldest readings go, of values no longer watched first,
// then of values not plotted, the plotted last - 512 at a time, so a reading
// past the cap costs one scan of the rings now and then, not one each.
void WatchTraces::enforceCap()
{
	QSet<QString> watched = store_->fed;
	for (const auto& path : std::as_const(store_->paths))
		watched.insert(path);
	while (store_->total > keptTotal) {
		Trace* victim = nullptr;
		int rank = 3;
		qint64 oldest = std::numeric_limits<qint64>::max();
		for (auto it = store_->traces.begin(); it != store_->traces.end(); ++it) {
			if (it->readings.empty())
				continue;
			const int r = !watched.contains(it.key()) ? 0 : !plottedAnywhere(it.key()) ? 1 : 2;
			if (r < rank || (r == rank && it->readings.front().ns < oldest)) {
				victim = &*it;
				rank = r;
				oldest = it->readings.front().ns;
			}
		}
		if (!victim)
			break;
		const auto drop = std::min<std::size_t>(victim->readings.size(), std::max<std::size_t>(512, store_->total - keptTotal));
		victim->readings.erase(victim->readings.begin(), victim->readings.begin() + qsizetype(drop));
		store_->total -= drop;
	}
}

// Every Plot on the readings hears it, once a turn; the application carries
// the call, so it comes whichever Plot asked and is gone by then.
void WatchTraces::announce()
{
	if (store_->announcing)
		return;
	store_->announcing = true;
	QMetaObject::invokeMethod(
	    QCoreApplication::instance(),
	    [store = store_] {
		    store->announcing = false;
		    const auto views = store->views;
		    for (const auto& view : views)
			    if (view)
				    Q_EMIT view->appended();
	    },
	    Qt::QueuedConnection);
}

const std::deque<TraceReading>* WatchTraces::readings(const QString& path) const
{
	const auto it = store_->traces.constFind(path);
	return it == store_->traces.cend() ? nullptr : &it->readings;
}

void WatchTraces::setStates(const QString& path, QHash<qint64, QString> names)
{
	store_->states.insert(path, std::move(names));
}

void WatchTraces::setUnit(const QString& path, const QString& unit)
{
	if (store_->units.value(path) == unit)
		return;
	if (unit.isEmpty())
		store_->units.remove(path);
	else
		store_->units.insert(path, unit);
	// The chips, the lanes and the axis' title follow a unit (VL-3f).
	Q_EMIT appearanceChanged();
}

QString WatchTraces::unit(const QString& path) const
{
	return store_->units.value(path);
}

void WatchTraces::setDecimals(const QString& path, int decimals, std::function<Drawn(double)> drawn)
{
	const bool says = decimals >= 0 && drawn;
	const int was = store_->decimals.value(path).count;
	if (says)
		store_->decimals.insert(path, {decimals, std::move(drawn)});
	else
		store_->decimals.remove(path);
	if (was != (says ? decimals : -1))
		Q_EMIT appearanceChanged();
}

int WatchTraces::decimals(const QString& path) const
{
	return store_->decimals.value(path).count;
}

QString WatchTraces::drawnText(const QString& path, const QVariant& value) const
{
	const auto it = store_->decimals.constFind(path);
	bool number = false;
	const double reading = value.toDouble(&number);
	return it == store_->decimals.cend() || !number || std::isnan(reading) ? QString{} : it->drawn(reading).text;
}

QString WatchTraces::wholeText(const QString& path, const QVariant& value) const
{
	const auto it = store_->decimals.constFind(path);
	bool number = false;
	const double reading = value.toDouble(&number);
	if (it == store_->decimals.cend() || !number || std::isnan(reading))
		return {};
	const auto both = it->drawn(reading);
	return both.text == both.whole ? QString{} : both.whole;
}

void WatchTraces::setRange(const QString& path, double low, double high, const QString& above, const QString& below,
                           const QString& outside, const QString& lowText, const QString& highText)
{
	Store::Range range{low, high, above, below, outside, lowText, highText};
	const auto it = store_->ranges.constFind(path);
	if (it != store_->ranges.cend() && *it == range)
		return;
	store_->ranges.insert(path, std::move(range));
	Q_EMIT appearanceChanged();
}

bool WatchTraces::Limits::operator==(const Limits& other) const
{
	const auto same = [](double a, double b) { return a == b || (std::isnan(a) && std::isnan(b)); };
	return same(low, other.low) && same(high, other.high);
}

void WatchTraces::setLimits(QHash<QString, Limits> limits)
{
	if (store_->limits == limits)
		return;
	store_->limits = std::move(limits);
	// Every Plot on these readings draws them, with no reading to wait for:
	// the Watchlist may be stopped.
	const auto views = store_->views;
	for (const auto& view : views)
		if (view)
			Q_EMIT view->appearanceChanged();
}

namespace {
// A bound as it was typed or declared: the shortest text of the number.
QString boundText(double value, const QString& declared = {})
{
	return declared.isEmpty() ? QString::number(value, 'g', QLocale::FloatingPointShortest) : declared;
}
} // namespace

QVector<WatchTraces::Bound> WatchTraces::bounds(const QString& path) const
{
	QVector<Bound> out;
	if (categorical(path))
		return out;
	const auto own = unit(path);
	const auto add = [&](double value, bool upper, bool mine, const QString& name, const QString& text) {
		if (std::isfinite(value))
			out.push_back({value, upper, mine, name, own.isEmpty() ? text : tr("%1 %2").arg(text, own)});
	};
	if (const auto range = store_->ranges.constFind(path); range != store_->ranges.cend()) {
		add(range->high, true, false, tr("max"), boundText(range->high, range->highText));
		add(range->low, false, false, tr("min"), boundText(range->low, range->lowText));
	}
	if (const auto limit = store_->limits.constFind(path); limit != store_->limits.cend()) {
		add(limit->high, true, true, tr("high limit"), boundText(limit->high));
		add(limit->low, false, true, tr("low limit"), boundText(limit->low));
	}
	return out;
}

QString WatchTraces::boundsWords(const QString& path) const
{
	if (categorical(path))
		return {};
	const auto own = unit(path);
	const auto withUnit = [&own](const QString& text) { return own.isEmpty() ? text : tr("%1 %2").arg(text, own); };
	QStringList parts;
	if (const auto range = store_->ranges.constFind(path); range != store_->ranges.cend())
		parts << tr("Device's range %1 to %2")
		             .arg(boundText(range->low, range->lowText), withUnit(boundText(range->high, range->highText)));
	if (const auto limit = store_->limits.constFind(path); limit != store_->limits.cend()) {
		const bool low = !std::isnan(limit->low), high = !std::isnan(limit->high);
		if (low && high)
			parts << tr("Limits %1 to %2").arg(boundText(limit->low), withUnit(boundText(limit->high)));
		else if (high)
			parts << tr("High limit %1").arg(withUnit(boundText(limit->high)));
		else if (low)
			parts << tr("Low limit %1").arg(withUnit(boundText(limit->low)));
	}
	return parts.join(QStringLiteral(" \u00b7 "));
}

void WatchTraces::clearRange(const QString& path)
{
	if (store_->ranges.remove(path) > 0)
		Q_EMIT appearanceChanged();
}

QString WatchTraces::beyondWords(const QString& path, const QVariant& value) const
{
	const auto it = store_->ranges.constFind(path);
	if (it == store_->ranges.cend() || !value.isValid() || categorical(path))
		return {};
	bool ok = false;
	const double number = value.toDouble(&ok);
	if (!ok || std::isnan(number))
		return it->outside;
	return number < it->low ? it->below : number > it->high ? it->above : QString{};
}

QString WatchTraces::stateText(const QString& path, const QVariant& value) const
{
	const auto it = store_->traces.constFind(path);
	if (it == store_->traces.cend() || !it->categorical || !value.isValid())
		return {};
	const double number = value.toDouble();
	if (std::isnan(number))
		return {};
	if (it->type.scalar == WatchScalar::Boolean && !it->type.enumeration)
		return number != 0 ? QStringLiteral("true") : QStringLiteral("false");
	const auto code = stateCode(number);
	const auto names = store_->states.constFind(path);
	if (names != store_->states.cend())
		if (const auto name = names->constFind(code); name != names->cend())
			return *name;
	return tr("Code %1").arg(code);
}

bool WatchTraces::categorical(const QString& path) const
{
	const auto it = store_->traces.constFind(path);
	return it != store_->traces.cend() && it->categorical;
}

QString WatchTraces::plot(const QString& path)
{
	if (path.isEmpty() || plotted_.contains(path))
		return {};
	if (const auto why = refusal(path); !why.isEmpty())
		return why;
	if (plotted_.size() >= limit)
		return tr("The Plot holds %1 curves. Remove one to plot %2.").arg(limit).arg(path);
	// Its own colour while no curve shown has it; else the first free one.
	QSet<int> used;
	for (const auto& shown : std::as_const(plotted_))
		used.insert(colors_.value(shown, -1));
	if (!colors_.contains(path) || used.contains(colors_.value(path)))
		colors_.insert(path, freeColor());
	plotted_.append(path);
	Q_EMIT plottedChanged();
	record(tr("Plot %1").arg(path), QStringLiteral("plot.curves"), {}, {{path, curveFragment(path)}});
	return {};
}

void WatchTraces::unplot(const QString& path)
{
	unplotMany({path});
}

QVariantMap WatchTraces::plotMany(const QStringList& paths, const QString& mergeKey)
{
	QVariantMap after;
	QString refusal, last;
	{
		const QScopedValueRollback<bool> quiet(quiet_, true);
		for (const auto& path : paths) {
			if (path.isEmpty() || plotted_.contains(path))
				continue;
			refusal = plot(path);
			if (!refusal.isEmpty())
				break;
			last = path;
			after.insert(path, curveFragment(path));
		}
	}
	if (!after.isEmpty())
		record(after.size() == 1 ? tr("Plot %1").arg(last) : tr("Plot %L1 values").arg(after.size()),
		       QStringLiteral("plot.curves"), {}, after, mergeKey);
	return {{QStringLiteral("added"), int(after.size())}, {QStringLiteral("refusal"), refusal},
	        {QStringLiteral("last"), last}};
}

void WatchTraces::unplotMany(const QStringList& paths)
{
	QVariantMap before;
	for (const auto& path : paths)
		if (plotted_.contains(path))
			before.insert(path, curveFragment(path));
	if (before.isEmpty())
		return;
	const bool all = before.size() == plotted_.size() && before.size() > 1;
	for (auto it = before.cbegin(); it != before.cend(); ++it)
		plotted_.removeAll(it.key());
	Q_EMIT plottedChanged();
	record(all                   ? tr("Remove all curves from the Plot")
	       : before.size() == 1 ? tr("Remove %1 from the Plot").arg(before.firstKey())
	                            : tr("Remove %L1 curves from the Plot").arg(before.size()),
	       QStringLiteral("plot.curves"), before, {});
}

QVariant WatchTraces::latest(const QString& path) const
{
	const auto* found = readings(path);
	if (!found || found->empty() || std::isnan(found->back().value))
		return {};
	return found->back().value;
}

int WatchTraces::count(const QString& path) const
{
	const auto* found = readings(path);
	return found ? int(found->size()) : 0;
}

void WatchTraces::breakAll(PauseReason reason)
{
	const auto now = nowNs();
	// One pause for one silence: a disconnect while stopped stays "stopped".
	if (store_->newestNs && (store_->pauses.empty() || store_->pauses.back().toNs)) {
		store_->pauses.push_back({std::max(now, store_->newestNs), 0, reason});
		if (store_->pauses.size() > 1024)
			store_->pauses.pop_front();
	}
	bool broke = false;
	for (auto it = store_->traces.begin(); it != store_->traces.end(); ++it)
		if (!it->readings.empty() && !std::isnan(it->readings.back().value)) {
			push(*it, {std::max(now, it->readings.back().ns), noValue});
			broke = true;
		}
	if (broke) {
		++store_->revision;
		announce();
	}
}

void WatchTraces::setDevice(const DeviceSaid& device, quint32 connection)
{
	if (!connection)
		return;
	auto& devices = store_->devices;
	const auto known = devices.find(connection);
	// Another ID within one connection is of the one to come, which is told of again.
	if (known != devices.end() && !known->second.reading && known->second.id != device.id)
		return;
	devices.insert_or_assign(connection, device);
	// Two for each pause that is kept.
	while (devices.size() > 2048)
		devices.erase(devices.begin());
	bool changed = false;
	for (auto& pause : store_->pauses)
		changed = judge(pause) || changed;
	if (!changed)
		return;
	++store_->revision;
	announce();
}

bool WatchTraces::judge(Pause& pause) const
{
	if (!pause.before || !pause.after)
		return false;
	const auto& devices = store_->devices;
	const auto of = [&devices](quint32 connection) -> const DeviceSaid* {
		const auto at = devices.find(connection);
		return at == devices.end() || at->second.reading ? nullptr : &at->second;
	};
	const auto *before = of(pause.before), *after = of(pause.after);
	auto next = SameDevice::Yes;
	if (pause.before != pause.after) {
		if (before && after)
			next = sameDevice(*before, *after);
		// The one that is there now may still say it; one that went without a word has not.
		else if (after || (!devices.empty() && devices.rbegin()->first > pause.after))
			next = SameDevice::NotSaid;
	}
	return std::exchange(pause.next, next) != next;
}

void WatchTraces::setRecordedPauses(std::deque<Pause> pauses)
{
	while (pauses.size() > 1024)
		pauses.pop_front();
	store_->pauses = std::move(pauses);
	++store_->revision;
	announce();
}

double WatchTraces::lastReadUtcMs(const QString& path) const
{
	const auto it = store_->traces.constFind(path);
	if (it == store_->traces.cend())
		return std::numeric_limits<double>::quiet_NaN();
	for (auto reading = it->readings.crbegin(); reading != it->readings.crend(); ++reading)
		if (!std::isnan(reading->value)) {
			// Its own run's clock: the reading as that run recorded it.
			const auto own = store_->anchors.value(path, store_->anchor);
			return double(own.utcMs) + double(reading->ns - it->shift - own.monotonicNs) / 1e6;
		}
	return std::numeric_limits<double>::quiet_NaN();
}

QVariantMap WatchTraces::recent(const QString& path) const
{
	const auto it = store_->traces.constFind(path);
	if (it == store_->traces.cend())
		return {};
	qint64 count = 0;
	double low = 0, high = 0, sum = 0;
	for (const auto& reading : it->readings) {
		if (!std::isfinite(reading.value))
			continue;
		low = count ? std::min(low, reading.value) : reading.value;
		high = count ? std::max(high, reading.value) : reading.value;
		sum += reading.value;
		++count;
	}
	QVariantMap out{{QStringLiteral("count"), count}};
	if (count) {
		out.insert(QStringLiteral("minimum"), low);
		out.insert(QStringLiteral("maximum"), high);
		out.insert(QStringLiteral("mean"), sum / double(count));
		out.insert(QStringLiteral("lastUtcMs"), lastReadUtcMs(path));
	}
	return out;
}

QString WatchTraces::refusal(const QString& path) const
{
	const auto it = store_->traces.constFind(path);
	if (it == store_->traces.cend() || it->readings.empty() || it->type.valid())
		return {};
	return tr("%1 is text; only numbers, booleans and enums are plotted.").arg(path);
}

bool WatchTraces::setAppearance(const QString& path, const QString& color, double multiplier, double offset)
{
	static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
	if (path.isEmpty() || !std::isfinite(multiplier) || !std::isfinite(offset) ||
	    (!color.isEmpty() && !hex.match(color).hasMatch()))
		return false;
	const auto before = lookState(path);
	auto look = appearance_.value(path);
	look.color = color.toLower();
	look.multiplier = multiplier;
	look.offset = offset;
	if (look.plain())
		appearance_.remove(path);
	else
		appearance_.insert(path, look);
	++appearanceRevision_;
	Q_EMIT appearanceChanged();
	record(tr("Change the curve of %1").arg(path), QStringLiteral("plot.look"), before, lookState(path));
	return true;
}

void WatchTraces::setPoints(const QString& path, int mode)
{
	if (path.isEmpty() || mode < 0 || mode > 2)
		return;
	auto look = appearance_.value(path);
	if (look.points == mode)
		return;
	const auto before = lookState(path);
	look.points = mode;
	if (look.plain())
		appearance_.remove(path);
	else
		appearance_.insert(path, look);
	++appearanceRevision_;
	Q_EMIT appearanceChanged();
	// A curve's points changed again within two seconds are one step.
	record(tr("Change the points of %1").arg(path), QStringLiteral("plot.look"), before, lookState(path),
	       QStringLiteral("plot.points:") + path);
}

bool WatchTraces::pointsShown(const QString& path) const
{
	const int mode = appearance_.value(path).points;
	return mode == 1 || (mode == 0 && showPoints_);
}

void WatchTraces::setShowPoints(bool show)
{
	if (show == showPoints_)
		return;
	showPoints_ = show;
	++appearanceRevision_;
	Q_EMIT appearanceChanged();
	record(show ? tr("Show measurement points") : tr("Hide measurement points"), QStringLiteral("plot.points"),
	       {{QString{}, !show}}, {{QString{}, show}});
}

void WatchTraces::setShowLimits(bool show)
{
	if (show == showLimits_)
		return;
	showLimits_ = show;
	++appearanceRevision_;
	Q_EMIT appearanceChanged();
	record(show ? tr("Show limit lines") : tr("Hide limit lines"), QStringLiteral("plot.limits"), {{QString{}, !show}},
	       {{QString{}, show}});
}

void WatchTraces::setGlide(bool glide)
{
	if (glide == glide_)
		return;
	glide_ = glide;
	++appearanceRevision_;
	Q_EMIT appearanceChanged();
}

void WatchTraces::setStacked(bool stacked)
{
	if (stacked == stacked_)
		return;
	stacked_ = stacked;
	++appearanceRevision_;
	Q_EMIT appearanceChanged();
	record(stacked ? tr("Stack the numbers in lanes") : tr("Put the numbers on one axis"), QStringLiteral("plot.stack"),
	       {{QString{}, !stacked}}, {{QString{}, stacked}});
}

QVariantMap WatchTraces::capture() const
{
	QVariantMap curves;
	for (auto it = appearance_.cbegin(); it != appearance_.cend(); ++it)
		curves.insert(it.key(), QVariantMap{{QStringLiteral("color"), it->color},
		                                    {QStringLiteral("multiplier"), it->multiplier},
		                                    {QStringLiteral("offset"), it->offset},
		                                    {QStringLiteral("points"), it->points}});
	return {{QStringLiteral("plotted"), plotted_}, {QStringLiteral("curves"), curves},
	        {QStringLiteral("showPoints"), showPoints_}, {QStringLiteral("stacked"), stacked_},
	        {QStringLiteral("showLimits"), showLimits_}, {QStringLiteral("glide"), glide_}};
}

bool WatchTraces::restore(const QVariantMap& state)
{
	// What a project puts back is no step.
	const QScopedValueRollback<bool> quiet(quiet_, true);
	// A curve whose saved look is not one is skipped, not the whole Plot.
	bool whole = true;
	const auto curves = state.value(QStringLiteral("curves")).toMap();
	for (auto it = curves.cbegin(); it != curves.cend(); ++it) {
		const auto look = it.value().toMap();
		const auto k = look.value(QStringLiteral("multiplier"), 1.0), b = look.value(QStringLiteral("offset"), 0.0);
		const bool ok = setAppearance(it.key(), look.value(QStringLiteral("color")).toString(), k.toDouble(), b.toDouble());
		if (ok)
			setPoints(it.key(), look.value(QStringLiteral("points")).toInt());
		whole = whole && ok;
	}
	setShowPoints(state.value(QStringLiteral("showPoints")).toBool());
	setStacked(state.value(QStringLiteral("stacked")).toBool());
	// A project from before the lines shows them, as a new one does.
	setShowLimits(state.value(QStringLiteral("showLimits"), true).toBool());
	setGlide(state.value(QStringLiteral("glide"), true).toBool());
	const auto chosen = state.value(QStringLiteral("plotted")).toStringList();
	// In the saved order; each keeps its colour, as a curve plotted again does.
	if (plotted_ == chosen)
		return whole;
	const auto current = plotted_;
	for (const auto& path : current)
		unplot(path);
	for (const auto& path : chosen)
		whole = plot(path).isEmpty() && whole;
	return whole;
}

void WatchTraces::setRecorded(const QString& path, std::vector<TraceReading> readings, bool states, std::vector<Thinned> thinned)
{
	if (path.isEmpty())
		return;
	auto& trace = store_->traces[path];
	store_->total -= trace.readings.size();
	trace.shift = shiftNs(path);
	if (trace.shift)
		for (auto& reading : readings)
			reading.ns += trace.shift;
	for (auto& time : thinned) {
		time.fromNs += trace.shift;
		time.throughNs += trace.shift;
	}
	trace.thinned = std::move(thinned);
	trace.readings.assign(readings.begin(), readings.end());
	store_->total += trace.readings.size();
	// A type the decoder already turned into these numbers: one that plots.
	trace.type = {1, states ? WatchScalar::S64 : WatchScalar::F64, 8, states};
	trace.categorical = states;
	store_->categorical.insert(path, states);
	store_->watched.insert(path);
	if (!trace.readings.empty())
		store_->newestNs = std::max(store_->newestNs, trace.readings.back().ns);
	++store_->revision;
	announce();
}

void WatchTraces::setSaver(ValuesSaver* saver)
{
	if (saver_ == saver)
		return;
	saver_ = saver;
	Q_EMIT saverChanged();
}

std::span<const WatchTraces::Thinned> WatchTraces::thinned(const QString& path) const
{
	const auto it = store_->traces.constFind(path);
	return it == store_->traces.cend() ? std::span<const Thinned>() : std::span<const Thinned>(it->thinned);
}

std::optional<WatchTraces::Recorded> WatchTraces::recordedBetween(const QString& path, qint64 fromNs, qint64 throughNs) const
{
	const auto it = store_->traces.constFind(path);
	if (it == store_->traces.cend() || it->thinned.empty() || throughNs < fromNs)
		return std::nullopt;
	// The numbers that are here, from one time to another: a gap and the end of a run's line are none.
	const auto here = [&](qint64 from, qint64 through) {
		auto at = std::lower_bound(it->readings.begin(), it->readings.end(), from, [](const TraceReading& r, qint64 ns) { return r.ns < ns; });
		qint64 count = 0;
		for (; at != it->readings.end() && at->ns <= through; ++at)
			count += !std::isnan(at->value);
		return count;
	};
	Recorded out{here(fromNs, throughNs), false};
	bool any = false;
	for (const auto& time : it->thinned) {
		const auto from = std::max(fromNs, time.fromNs), through = std::min(throughNs, time.throughNs);
		if (through < from)
			continue;
		any = true;
		const auto kept = here(from, through);
		const double length = double(std::max<qint64>(1, time.throughNs - time.fromNs));
		// Less than one reading's time cut off at the ends: the whole of it.
		const double left = length - double(through - from);
		const bool whole = left <= length / double(std::max<qint64>(1, time.readings));
		out.readings += (whole ? time.readings : std::max(kept, qint64(std::llround(double(time.readings) * double(through - from) / length)))) - kept;
		out.about = out.about || time.about || !whole;
	}
	return any ? std::optional(out) : std::nullopt;
}

void WatchTraces::appendRecorded(const QString& path, const std::vector<TraceReading>& readings)
{
	const auto it = store_->traces.find(path);
	if (it == store_->traces.end() || readings.empty())
		return;
	auto& kept = it->readings;
	for (auto reading : readings) {
		reading.ns += it->shift;
		// No live caps: a recording keeps every reading it was given.
		if (kept.empty() || kept.back().ns <= reading.ns)
			kept.push_back(reading);
		else
			kept.insert(std::upper_bound(kept.begin(), kept.end(), reading.ns,
			                             [](qint64 at, const TraceReading& r) { return at < r.ns; }),
			            reading);
	}
	store_->total += readings.size();
	store_->newestNs = std::max(store_->newestNs, kept.back().ns);
	++store_->revision;
	announce();
}

void WatchTraces::setAnchor(const WatchTimestamp& anchor)
{
	store_->anchor = anchor;
	rebase();
	++store_->revision;
	announce();
}

qint64 WatchTraces::shiftNs(const QString& path) const
{
	const auto it = store_->anchors.constFind(path);
	if (it == store_->anchors.cend() || !store_->anchor.monotonicNs)
		return 0;
	// Its own start onto the shown run's; at its time of day, by the clocks.
	qint64 shift = store_->anchor.monotonicNs - it->monotonicNs;
	if (!store_->axisFromStart)
		shift += (it->utcMs - store_->anchor.utcMs) * 1'000'000;
	return shift;
}

void WatchTraces::rebase()
{
	for (auto it = store_->traces.begin(); it != store_->traces.end(); ++it) {
		const auto want = shiftNs(it.key());
		if (want == it->shift)
			continue;
		const auto delta = want - it->shift;
		for (auto& reading : it->readings)
			reading.ns += delta;
		for (auto& time : it->thinned) {
			time.fromNs += delta;
			time.throughNs += delta;
		}
		it->shift = want;
	}
	store_->newestNs = 0;
	for (const auto& trace : std::as_const(store_->traces))
		if (!trace.readings.empty())
			store_->newestNs = std::max(store_->newestNs, trace.readings.back().ns);
}

void WatchTraces::setRecordedAnchor(const QString& path, const WatchTimestamp& anchor)
{
	if (anchor.monotonicNs == 0 && anchor.utcMs == 0) {
		if (store_->anchors.remove(path) == 0)
			return;
	} else {
		const auto it = store_->anchors.constFind(path);
		if (it != store_->anchors.cend() && it->monotonicNs == anchor.monotonicNs && it->utcMs == anchor.utcMs)
			return;
		store_->anchors.insert(path, anchor);
	}
	rebase();
	++store_->revision;
	announce();
}

void WatchTraces::setAxisFromStart(bool fromStart)
{
	if (fromStart == store_->axisFromStart)
		return;
	store_->axisFromStart = fromStart;
	if (store_->anchors.isEmpty())
		return;
	rebase();
	++store_->revision;
	announce();
}

void WatchTraces::clear()
{
	store_->pauses.clear();
	store_->readOver = 0;
	store_->traces.clear();
	store_->total = 0;
	store_->newestNs = 0;
	++store_->revision;
	announce();
}

void WatchTraces::clearReadings(const QStringList& paths)
{
	bool changed = false;
	for (const auto& path : paths) {
		const auto it = store_->traces.find(path);
		if (it == store_->traces.end() || it->readings.empty())
			continue;
		store_->total -= it->readings.size();
		it->readings.clear();
		it->thinned.clear();
		changed = true;
	}
	if (!changed)
		return;
	if (store_->total == 0) {
		store_->pauses.clear();
		store_->newestNs = 0;
	}
	++store_->revision;
	announce();
}
} // namespace telemetry::ux
