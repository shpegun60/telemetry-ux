// The live Plot's drawing: plotted values over time of day (LP-1). MIT.
#include "TraceView.hpp"
#include "FollowEdge.hpp"
#ifdef TELEMETRY_UX_CANVAS_PAINTER
#include "TraceCurves.hpp"
#endif
#include <Telemetry/UX/PathGrammar.hpp>
#include "WatchTraces.hpp"
#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QSaveFile>
#include <QtCore/QUrl>
#include <QtCore/QLocale>
#include <QtCore/QTime>
#include <QtCore/QVector>
#include <QtGui/QFontMetricsF>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QNativeGestureEvent>
#include <QtGui/QWheelEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGRendererInterface>
#include <QtCore/QThread>
#include <functional>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

namespace telemetry::ux {
namespace {
// Each lane's name (NT-1): its path's last step after a "/" or a ".", an
// element with its array's name ("Samples[3]"), and as many steps above it as
// tell it from the other lanes - "channel1/Gain" beside "channel2/Gain"; the
// nearest parent tells twins apart, as PathLabel keeps it longest.
QHash<QString, QString> laneNames(const QStringList& paths)
{
	// Where each step starts: the path's start, and after an unescaped "/" or ".".
	QHash<QString, QVector<qsizetype>> starts;
	QHash<QString, qsizetype> taken;
	for (const auto& path : paths) {
		QVector<qsizetype> at{0};
		for (const auto sep : path_grammar::separators(path, u"/."))
			at.push_back(sep + 1);
		starts.insert(path, at);
		taken.insert(path, 1);
	}
	const auto name = [&](const QString& path) {
		const auto& at = starts[path];
		return path.mid(at[std::max<qsizetype>(0, at.size() - taken[path])]);
	};
	// Lanes that read alike each take one step more, until none do or no
	// step is left.
	for (bool grew = true; grew;) {
		grew = false;
		QHash<QString, QStringList> alike;
		for (const auto& path : paths)
			alike[name(path)] << path;
		for (auto group = alike.cbegin(); group != alike.cend(); ++group) {
			if (group.value().size() < 2)
				continue;
			for (const auto& path : group.value())
				if (taken[path] < starts[path].size()) {
					++taken[path];
					grew = true;
				}
		}
	}
	QHash<QString, QString> names;
	for (const auto& path : paths)
		names.insert(path, name(path));
	return names;
}
constexpr qint64 msNs = 1'000'000;
constexpr qint64 dayMs = 86'400'000;
// A pause in reading longer than this, and ten times the step before it,
// breaks the line: time not read is not drawn as if it were. A stop and a
// disconnect break it for certain (WatchTraces::breakAll); this catches what
// they do not say.
constexpr qint64 pauseNs = 2'000'000'000;
// So many of a recording's readings are written in the moment a person presses for them.
constexpr int briefReadings = 20'000;
// The value axis only spans this much, so far-apart doubles never overflow.
constexpr double valueLimit = 1e300;

// Time-of-day tick steps, ms: the smallest whose labels stand far enough
// apart is used. The last are days: 1, 2, 3, one to sixteen weeks and a year.
constexpr std::array<qint64, 35> timeSteps{
    1,      2,      5,       10,      20,      50,      100,     200,      500,      1000,     2000,     5000,    10000,
    15000,  30000,  60000,   120000,  300000,  600000,  900000,  1800000,  3600000,  7200000,  10800000, 21600000, 43200000,
    dayMs,  2 * dayMs, 3 * dayMs, 7 * dayMs, 14 * dayMs, 28 * dayMs, 56 * dayMs, 112 * dayMs, 364 * dayMs};

// What a clock on the wall is before UTC, at a time.
qint64 wallOffset(qint64 utcMs)
{
	return qint64(QDateTime::fromMSecsSinceEpoch(utcMs).offsetFromUtc()) * 1000;
}

// The times at which a clock on the wall shows a multiple of a step, within a part of time: each by the distance from UTC of
// its own moment. Where the clocks go forward a multiple may be skipped, and where they go back be there twice.
// each(utcMs, localMs) says with false that it is enough.
template<class Each>
void wallTimes(double fromMs, double toMs, qint64 step, Each&& each)
{
	if (step >= dayMs) {
		// By days: where the day begins, which is not midnight where the clocks go forward at midnight.
		const qint64 days = step / dayMs;
		const auto dayOf = [](qint64 day) { return QDate(1970, 1, 1).addDays(day).startOfDay().toMSecsSinceEpoch(); };
		const qint64 first = QDate(1970, 1, 1).daysTo(QDateTime::fromMSecsSinceEpoch(qint64(std::floor(fromMs))).date());
		qint64 day = qint64(std::ceil(double(first) / double(days))) * days;
		for (int looked = 0; looked < 1000; ++looked, day += days)
			if (const qint64 at = dayOf(day); double(at) > toMs || (double(at) >= fromMs && !each(at, day * dayMs)))
				return;
		return;
	}
	// Clocks are changed weeks apart at the least: what is between two looks with one distance has that one.
	constexpr qint64 look = 7 * dayMs;
	const qint64 end = qint64(std::floor(toMs));
	for (qint64 at = qint64(std::ceil(fromMs)); at <= end;) {
		const qint64 offset = wallOffset(at);
		qint64 until = std::min(at + look, end + 1);
		if (wallOffset(until - 1) != offset) {
			qint64 same = at;
			for (--until; until - same > 1;) {
				const qint64 middle = same + (until - same) / 2;
				(wallOffset(middle) == offset ? same : until) = middle;
			}
		}
		const qint64 local = at + offset;
		for (qint64 mark = (local >= 0 ? (local + step - 1) / step : local / step) * step; mark - offset < until; mark += step)
			if (!each(mark - offset, mark))
				return;
		at = until;
	}
}

QString clockText(qint64 localMs, qint64 step)
{
	const auto time = QTime::fromMSecsSinceStartOfDay(int(((localMs % dayMs) + dayMs) % dayMs));
	if (step >= 60000)
		return time.toString(QStringLiteral("HH:mm"));
	if (step >= 1000)
		return time.toString(QStringLiteral("HH:mm:ss"));
	auto text = time.toString(QStringLiteral("HH:mm:ss.zzz"));
	// The decimals the step needs: 0.1 s one, 0.01 s two, below that three.
	const int drop = step >= 100 ? 2 : step >= 10 ? 1 : 0;
	text.chop(drop);
	return text;
}

// Time since the start, to the step's precision: "12 s", "12.5 s", "1:30",
// "1:02:00", "-0:12".
QString elapsedText(qint64 ms, qint64 step)
{
	const QString sign = ms < 0 ? QStringLiteral("\u2212") : QString();
	const qint64 whole = ms < 0 ? -ms : ms;
	const int decimals = step >= 1000 ? 0 : step >= 100 ? 1 : step >= 10 ? 2 : 3;
	const auto fraction = [&](qint64 msPart) {
		if (!decimals)
			return QString();
		return QLatin1Char('.') + QString::number(msPart).rightJustified(3, QLatin1Char('0')).left(decimals);
	};
	if (whole < 60000)
		return sign + QString::number(whole / 1000) + fraction(whole % 1000) + QStringLiteral(" s");
	const qint64 seconds = whole / 1000, minutes = seconds / 60, hours = minutes / 60;
	const QString ss = QString::number(seconds % 60).rightJustified(2, QLatin1Char('0')) + fraction(whole % 1000);
	if (hours == 0)
		return sign + QString::number(minutes) + QLatin1Char(':') + ss;
	return sign + QString::number(hours) + QLatin1Char(':') + QString::number(minutes % 60).rightJustified(2, QLatin1Char('0')) +
	       QLatin1Char(':') + ss;
}

// 1, 2 or 5 times a power of ten, at least raw.
double niceStep(double raw)
{
	if (!(raw > 0) || !std::isfinite(raw))
		return 1;
	const double power = std::pow(10.0, std::floor(std::log10(raw)));
	for (const double m : {1.0, 2.0, 5.0, 10.0})
		if (m * power >= raw)
			return m * power;
	return 10 * power;
}

QString valueText(double value, double step)
{
	const int decimals = step >= 1 ? 0 : std::clamp(int(std::ceil(-std::log10(step) - 1e-9)), 0, 9);
	if (std::abs(value) < step * 1e-6)
		value = 0;
	return QString::number(value, 'f', decimals);
}
} // namespace

namespace {
// The layer over the curves: replays what compose() recorded for it.
class TraceOverlay final : public QQuickPaintedItem {
public:
	TraceOverlay(QQuickItem* parent, std::function<void(QPainter*)> draw)
	    : QQuickPaintedItem(parent), draw_(std::move(draw))
	{
		setAntialiasing(true);
		setOpaquePainting(false);
	}
	void paint(QPainter* painter) override { draw_(painter); }

private:
	std::function<void(QPainter*)> draw_;
};
} // namespace

TraceView::TraceView(QQuickItem* parent) : QQuickPaintedItem(parent), edge_(std::make_unique<FollowEdge>())
{
	setAntialiasing(true);
	setOpaquePainting(false);
	setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
	setAcceptHoverEvents(true);
	setActiveFocusOnTab(true);
	setCursor(Qt::CrossCursor);
	// New readings mark the picture; it is drawn again at most every 50 ms,
	// however fast they come - more often only while the right edge glides.
	frames_.setSingleShot(true);
	frames_.setTimerType(Qt::PreciseTimer);
	connect(&frames_, &QTimer::timeout, this, &TraceView::tick);
	// A run of wheel steps ends after 600 ms of quiet: Auto may narrow again.
	wheelQuiet_.setInterval(600);
	wheelQuiet_.setSingleShot(true);
	connect(&wheelQuiet_, &QTimer::timeout, this, [this] { update(); });
	connect(this, &QQuickItem::visibleChanged, this, [this] { update(); });
}

TraceView::~TraceView() = default;

QObject* TraceView::traces() const
{
	return traces_.data();
}

void TraceView::setTraces(QObject* traces)
{
	auto* typed = qobject_cast<WatchTraces*>(traces);
	if (typed == traces_)
		return;
	if (traces_)
		disconnect(traces_, nullptr, this, nullptr);
	traces_ = typed;
	if (traces_)
		traces_->setAxisFromStart(fromStart_);
	// Other readings: the values fit them afresh, and nothing pinned on the
	// old ones stays.
	range_ = {};
	aggregated_.clear();
	edge_->reset();
	edgeNs_ = 0;
	if (traces_) {
		connect(traces_, &WatchTraces::appended, this, &TraceView::schedule);
		connect(traces_, &WatchTraces::plottedChanged, this, [this] {
			// A curve on or off: the values fit what is plotted now.
			range_ = {};
			update();
		});
		connect(traces_, &WatchTraces::appearanceChanged, this, [this] {
			// A new multiplier or offset is a new fit; stacked or not, a new
			// layout.
			range_ = {};
			laneRange_.clear();
			if (stacked() != stackedSeen_) {
				stackedSeen_ = stacked();
				Q_EMIT viewChanged();
			}
			update();
		});
	}
	stackedSeen_ = stacked();
	Q_EMIT tracesChanged();
	Q_EMIT viewChanged();
	update();
}

bool TraceView::stacked() const
{
	return traces_ && traces_->stacked();
}

const TraceView::NumberLane* TraceView::numberLane(const QString& path) const
{
	for (const auto& lane : numberLanes_)
		if (lane.path == path)
			return &lane;
	return nullptr;
}

int TraceView::laneAt(qreal y) const
{
	for (std::size_t i = 0; i < numberLanes_.size(); ++i)
		if (y >= numberLanes_[i].rect.top() && y < numberLanes_[i].rect.bottom())
			return int(i);
	return -1;
}

QStringList TraceView::valueLanes() const
{
	// The lane under the pointer, else the focused curve's, else every one.
	if (const int at = laneAt(pointerY_); at >= 0)
		return {numberLanes_[std::size_t(at)].path};
	QStringList every;
	for (const auto& lane : numberLanes_) {
		if (lane.path == focusedPath_)
			return {lane.path};
		every << lane.path;
	}
	return every;
}

TraceView::Range TraceView::zoomed(const Range& range, qreal factor, qreal at)
{
	if (!(factor > 0) || !range.valid())
		return {};
	const double pinned = range.high - std::clamp<qreal>(at, 0, 1) * (range.high - range.low);
	Range next{pinned - (pinned - range.low) * factor, pinned + (range.high - pinned) * factor};
	if (!(next.high - next.low > std::abs(pinned) * 1e-12 + 1e-300) || next.low < -valueLimit || next.high > valueLimit)
		return {};
	return next;
}

void TraceView::setSpanSeconds(qreal seconds)
{
	seconds = std::clamp(seconds, 0.01, longestSeconds());
	if (qFuzzyCompare(seconds, spanSeconds_))
		return;
	spanSeconds_ = seconds;
	Q_EMIT viewChanged();
	update();
}

void TraceView::setFollowing(bool following)
{
	if (following == following_)
		return;
	// Unfollowing keeps the picture where it is now.
	if (!following) {
		heldAllNs_ = showAll_ ? spanNs() : 0;
		frozenNs_ = rightNs();
	} else {
		heldAllNs_ = 0;
	}
	following_ = following;
	Q_EMIT viewChanged();
	update();
}

void TraceView::setShowAll(bool all)
{
	if (all == showAll_)
		return;
	showAll_ = all;
	Q_EMIT viewChanged();
	update();
}

void TraceView::setGlide(bool glide)
{
	if (glide == glide_)
		return;
	glide_ = glide;
	Q_EMIT viewChanged();
	update();
}

void TraceView::setFollowable(bool followable)
{
	if (followable == followable_)
		return;
	followable_ = followable;
	Q_EMIT viewChanged();
}

void TraceView::fitAll()
{
	// Already everything, following, fitted and unfocused: nothing to step back from.
	if (showAll_ && following_ && valueAuto_ && laneManual_.isEmpty() && focusedPath_.isEmpty())
		return;
	// One step of its own, which brings the focus back too.
	remember(true, true);
	showAll_ = true;
	heldAllNs_ = 0;
	following_ = true;
	valueAuto_ = true;
	range_ = {};
	laneManual_.clear();
	laneRange_.clear();
	focusedPath_.clear();
	Q_EMIT viewChanged();
	update();
}

int TraceView::preset() const
{
	if (showAll_)
		return 0;
	for (const int seconds : {10, 60, 600})
		if (qFuzzyCompare(spanSeconds_, qreal(seconds)))
			return seconds;
	return -1;
}

double TraceView::longestSeconds() const
{
	return traces_ && traces_->saver() ? 4e8 : 86400;
}

void TraceView::showBetween(qreal fromUtcMs, qreal toUtcMs)
{
	if (!traces_ || !(toUtcMs > fromUtcMs))
		return;
	const auto anchor = traces_->anchor();
	remember();
	heldAllNs_ = 0;
	showAll_ = false;
	spanSeconds_ = std::clamp((toUtcMs - fromUtcMs) / 1000, 0.01, longestSeconds());
	hold(anchor.monotonicNs + qint64((double(toUtcMs) - double(anchor.utcMs)) * 1e6));
}

void TraceView::choosePreset(int seconds)
{
	remember();
	heldAllNs_ = 0;
	if (seconds <= 0) {
		showAll_ = true;
	} else {
		showAll_ = false;
		spanSeconds_ = seconds;
	}
	following_ = true;
	Q_EMIT viewChanged();
	update();
}

namespace {
// The reading at or before ns, or none.
const TraceReading* atOrBefore(const std::deque<TraceReading>& readings, qint64 ns)
{
	auto it = std::upper_bound(readings.begin(), readings.end(), ns, [](qint64 at, const TraceReading& r) { return at < r.ns; });
	if (it == readings.begin())
		return nullptr;
	return &*std::prev(it);
}
} // namespace

qreal TraceView::cursorUtcMs() const
{
	const auto anchor = traces_ ? traces_->anchor() : WatchTimestamp{};
	return qreal(anchor.utcMs) + qreal(cursorNs_ - anchor.monotonicNs) / 1e6;
}

qreal TraceView::cursorAgoSeconds() const
{
	const auto newest = traces_ ? traces_->newestNs() : 0;
	return newest > cursorNs_ ? qreal(newest - cursorNs_) / 1e9 : 0;
}

qreal TraceView::referenceUtcMs() const
{
	const auto anchor = traces_ ? traces_->anchor() : WatchTimestamp{};
	return qreal(anchor.utcMs) + qreal(referenceNs_ - anchor.monotonicNs) / 1e6;
}

void TraceView::setCursorColor(const QColor& color)
{
	cursorColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setReferenceColor(const QColor& color)
{
	referenceColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setLaneHeight(qreal height)
{
	laneHeight_ = std::max<qreal>(6, height);
	Q_EMIT styleChanged();
	update();
}

void TraceView::setLaneFillColor(const QColor& color)
{
	laneFillColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setLaneTextColor(const QColor& color)
{
	laneTextColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setBottomInset(qreal inset)
{
	if (qFuzzyCompare(inset + 1, bottomInset_ + 1))
		return;
	bottomInset_ = std::max<qreal>(0, inset);
	Q_EMIT styleChanged();
	update();
}

void TraceView::setDotRingColor(const QColor& color)
{
	dotRingColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setCursorAt(qreal x)
{
	if (!traces_ || plotArea_.width() <= 0)
		return;
	const auto span = spanNs();
	const auto right = rightNs();
	const auto left = right - span;
	const double perPx = double(span) / plotArea_.width();
	const qint64 at = left + qint64((std::clamp(x, plotArea_.left(), plotArea_.right()) - plotArea_.left()) * perPx);
	// The nearest reading of any plotted value within 8 px, else here.
	qint64 best = at, distance = qint64(8 * perPx);
	const auto plotted = traces_->plotted();
	for (const auto& path : plotted) {
		const auto* readings = traces_->readings(path);
		if (!readings || readings->empty())
			continue;
		auto it = std::lower_bound(readings->begin(), readings->end(), at, [](const TraceReading& r, qint64 t) { return r.ns < t; });
		for (const auto& near : {it, it == readings->begin() ? it : std::prev(it)}) {
			if (near == readings->end() || std::isnan(near->value))
				continue;
			const auto d = std::abs(near->ns - at);
			if (d <= distance) {
				distance = d;
				best = near->ns;
			}
		}
	}
	if (cursorShown_ && cursorNs_ == best)
		return;
	cursorShown_ = true;
	cursorNs_ = best;
	Q_EMIT cursorChanged();
	update();
}

void TraceView::hideCursor()
{
	if (!cursorShown_)
		return;
	cursorShown_ = false;
	Q_EMIT cursorChanged();
	update();
}

void TraceView::stepCursor(int direction)
{
	if (!traces_)
		return;
	// No cursor yet: it starts on the newest reading in view.
	if (!cursorShown_) {
		const auto right = rightNs();
		qint64 newest = 0;
		const auto plotted = traces_->plotted();
		for (const auto& path : plotted)
			if (const auto* readings = traces_->readings(path))
				if (const auto* at = atOrBefore(*readings, right))
					newest = std::max(newest, at->ns);
		if (!newest)
			return;
		cursorShown_ = true;
		cursorNs_ = newest;
		Q_EMIT cursorChanged();
		update();
		return;
	}
	// One reading, or as many as take four pixels where they lie closer: a step is one that is
	// seen. Over a week it was nine for one pixel.
	const auto least = plotArea_.width() > 0 ? qint64(4 * double(spanNs()) / plotArea_.width()) : 0;
	const auto start = direction > 0 ? cursorNs_ + std::max<qint64>(0, least - 1) : cursorNs_ - std::max<qint64>(0, least - 1);
	qint64 next = 0, last = 0;
	const auto plotted = traces_->plotted();
	for (const auto& path : plotted) {
		const auto* readings = traces_->readings(path);
		if (!readings || readings->empty())
			continue;
		if (direction > 0) {
			auto it = std::upper_bound(readings->begin(), readings->end(), start, [](qint64 t, const TraceReading& r) { return t < r.ns; });
			if (it != readings->end() && (!next || it->ns < next))
				next = it->ns;
			last = std::max(last, readings->back().ns);
		} else {
			auto it = std::lower_bound(readings->begin(), readings->end(), start, [](const TraceReading& r, qint64 t) { return r.ns < t; });
			if (it != readings->begin() && (!next || std::prev(it)->ns > next))
				next = std::prev(it)->ns;
			last = last ? std::min(last, readings->front().ns) : readings->front().ns;
		}
	}
	// Nearer to the end than a step: the last there is.
	if (!next && last && (direction > 0 ? last > cursorNs_ : last < cursorNs_))
		next = last;
	if (!next)
		return;
	cursorShown_ = true;
	cursorNs_ = next;
	// Stepping out of the picture brings the picture along.
	const auto right = rightNs(), span = spanNs();
	if (next > right || next < right - span)
		moveTime(next + span / 2);
	Q_EMIT cursorChanged();
	update();
}

void TraceView::pinReference()
{
	if (!cursorShown_ || !traces_)
		return;
	referenceShown_ = true;
	referenceNs_ = cursorNs_;
	referenceValues_.clear();
	const auto plotted = traces_->plotted();
	for (const auto& path : plotted)
		if (const auto* readings = traces_->readings(path))
			if (const auto* at = atOrBefore(*readings, referenceNs_); at && !std::isnan(at->value))
				referenceValues_.insert(path, at->value);
	Q_EMIT cursorChanged();
	update();
}

void TraceView::clearReference()
{
	if (!referenceShown_)
		return;
	referenceShown_ = false;
	endShown_ = false;
	referenceValues_.clear();
	Q_EMIT cursorChanged();
	update();
}

void TraceView::pinEnd()
{
	if (!cursorShown_ || !traces_)
		return;
	// The reference first: a range needs both.
	if (!referenceShown_) {
		pinReference();
		return;
	}
	// A span of nothing is none: what is to be done instead is said.
	if (cursorNs_ == referenceNs_) {
		Q_EMIT findFailed(tr("The end stands on the reference. Move the cursor with Shift+Left or Shift+Right, then press Shift+Enter."));
		return;
	}
	endShown_ = true;
	endNs_ = cursorNs_;
	Q_EMIT cursorChanged();
	update();
}

void TraceView::clearEnd()
{
	if (!endShown_)
		return;
	endShown_ = false;
	Q_EMIT cursorChanged();
	update();
}

qreal TraceView::endUtcMs() const
{
	const auto anchor = traces_ ? traces_->anchor() : WatchTimestamp{};
	return qreal(anchor.utcMs) + qreal(endNs_ - anchor.monotonicNs) / 1e6;
}

std::pair<qint64, qint64> TraceView::measuredNs() const
{
	if (referenceShown_ && endShown_)
		return {std::min(referenceNs_, endNs_), std::max(referenceNs_, endNs_)};
	const auto right = rightNs();
	return {right - spanNs(), right};
}

QString TraceView::Held::count() const
{
	// An estimate can be far off, where the readings are not evenly spread: then no number is said.
	return about ? QString() : QStringLiteral("%L1").arg(readings);
}

QString TraceView::Held::words() const
{
	if (!any())
		return {};
	const auto thinned = about ? (states == 0   ? tr("the lowest and highest")
	                              : numbers == 0 ? tr("the changes")
	                                             : tr("the lowest and highest of a number and the changes of a state"))
	                     : states == 0  ? tr("the lowest and highest of %1 readings").arg(count())
	                     : numbers == 0 ? tr("the changes among %1 readings").arg(count())
	                                    : tr("the lowest and highest of a number and the changes of a state, out of %1 readings").arg(count());
	return whole == 0 ? thinned : tr("%1, and every reading of the rest").arg(thinned);
}

TraceView::Held TraceView::heldBetween(qint64 from, qint64 to, bool numbersOnly) const
{
	Held out;
	const auto plotted = traces_ ? traces_->plotted() : QStringList{};
	for (const auto& path : plotted) {
		const bool state = traces_->categorical(path);
		if (state && numbersOnly)
			continue;
		if (const auto recorded = traces_->recordedBetween(path, from, to)) {
			out.readings += recorded->readings;
			out.about = out.about || recorded->about;
			++(state ? out.states : out.numbers);
		} else if (!numbersOnly && traces_->count(path) > 0) {
			++out.whole;
		}
	}
	return out;
}

QVariantMap TraceView::measureRange() const
{
	const auto [from, to] = measuredNs();
	const auto anchor = traces_ ? traces_->anchor() : WatchTimestamp{};
	const auto utc = [&](qint64 ns) { return double(anchor.utcMs) + double(ns - anchor.monotonicNs) / 1e6; };
	const bool pinned = referenceShown_ && endShown_;
	// Failed reads in the range (a read that gave no number), and the time
	// the oldest kept reading is from when the pinned range starts before it.
	int failed = 0;
	const auto plotted = traces_ ? traces_->plotted() : QStringList{};
	for (const auto& path : plotted) {
		const auto* readings = traces_->readings(path);
		if (!readings)
			continue;
		auto it = std::lower_bound(readings->begin(), readings->end(), from,
		                           [](const TraceReading& r, qint64 at) { return r.ns < at; });
		for (; it != readings->end() && it->ns <= to; ++it)
			if (std::isnan(it->value))
				++failed;
	}
	QVariantMap range{{QStringLiteral("fromUtcMs"), utc(from)}, {QStringLiteral("toUtcMs"), utc(to)},
	                  {QStringLiteral("seconds"), double(to - from) / 1e9}, {QStringLiteral("pinned"), pinned},
	                  {QStringLiteral("readings"), readingsInRange()}, {QStringLiteral("failed"), failed}};
	if (pinned) {
		const auto oldest = kept().first;
		if (oldest && from < oldest)
			range.insert(QStringLiteral("keptFromUtcMs"), utc(oldest));
	}
	if (const auto held = heldBetween(from, to); held.any()) {
		range.insert(QStringLiteral("held"), held.words());
		range.insert(QStringLiteral("heldNumbers"), heldBetween(from, to, true).words());
		range.insert(QStringLiteral("recorded"), held.count());
	}
	return range;
}

QVariantMap TraceView::statistics(const QString& path) const
{
	const auto* readings = traces_ ? traces_->readings(path) : nullptr;
	if (!readings)
		return {};
	const auto [from, to] = measuredNs();
	const auto anchor = traces_->anchor();
	const auto utc = [&](qint64 ns) { return double(anchor.utcMs) + double(ns - anchor.monotonicNs) / 1e6; };
	auto it = std::lower_bound(readings->begin(), readings->end(), from,
	                           [](const TraceReading& r, qint64 at) { return r.ns < at; });
	int count = 0, failed = 0;
	if (traces_->categorical(path)) {
		// Shares by time: each reading holds until the next one, or the end.
		QHash<qint64, qint64> held;
		QList<qint64> order;
		int changes = 0;
		std::optional<double> previous;
		qint64 total = 0;
		for (; it != readings->end() && it->ns <= to; ++it) {
			if (std::isnan(it->value)) {
				++failed;
				previous.reset();
				continue;
			}
			++count;
			const auto next = std::next(it);
			const qint64 until = next != readings->end() && next->ns <= to ? next->ns : to;
			const auto key = WatchTraces::stateCode(it->value);
			if (!held.contains(key))
				order << key;
			held[key] += std::max<qint64>(0, until - it->ns);
			total += std::max<qint64>(0, until - it->ns);
			if (previous && *previous != it->value)
				++changes;
			previous = it->value;
		}
		std::sort(order.begin(), order.end(), [&](qint64 a, qint64 b) { return held.value(a) > held.value(b); });
		QVariantList shares;
		for (const auto key : std::as_const(order))
			shares << QVariantMap{{QStringLiteral("name"), traces_->stateText(path, double(key))},
			                      {QStringLiteral("share"), total > 0 ? double(held.value(key)) / double(total) : 0.0}};
		return {{QStringLiteral("count"), count}, {QStringLiteral("failed"), failed},
		        {QStringLiteral("changes"), changes}, {QStringLiteral("shares"), shares}};
	}
	// One pass: the extremes with their times, and Welford's mean and spread.
	double low = 0, high = 0, mean = 0, squares = 0;
	qint64 lowAt = 0, highAt = 0;
	for (; it != readings->end() && it->ns <= to; ++it) {
		if (std::isnan(it->value)) {
			++failed;
			continue;
		}
		++count;
		if (count == 1 || it->value < low) {
			low = it->value;
			lowAt = it->ns;
		}
		if (count == 1 || it->value > high) {
			high = it->value;
			highAt = it->ns;
		}
		const double delta = it->value - mean;
		mean += delta / count;
		squares += delta * (it->value - mean);
	}
	if (!count)
		return {{QStringLiteral("count"), 0}, {QStringLiteral("failed"), failed}};
	QVariantMap out{{QStringLiteral("count"), count}, {QStringLiteral("failed"), failed},
	                {QStringLiteral("min"), low}, {QStringLiteral("max"), high},
	                {QStringLiteral("minUtcMs"), utc(lowAt)}, {QStringLiteral("maxUtcMs"), utc(highAt)},
	                {QStringLiteral("mean"), mean}, {QStringLiteral("peakToPeak"), high - low},
	                {QStringLiteral("deviation"), std::sqrt(squares / count)}};
	if (traces_->recordedBetween(path, from, to))
		out.insert(QStringLiteral("thinned"), true);
	return out;
}

void TraceView::putCursorAt(qreal utcMs)
{
	if (!traces_)
		return;
	const auto anchor = traces_->anchor();
	const auto ns = anchor.monotonicNs + qint64((double(utcMs) - double(anchor.utcMs)) * 1e6);
	const auto right = rightNs(), left = right - spanNs();
	// Out of view: centred, held.
	if (ns < left || ns > right) {
		remember();
		moveTime(ns + spanNs() / 2);
	}
	cursorShown_ = true;
	cursorNs_ = ns;
	Q_EMIT cursorChanged();
	update();
}

bool TraceView::stepChange(int direction)
{
	if (!traces_ || direction == 0)
		return false;
	QStringList lanes;
	if (!focusedPath_.isEmpty() && traces_->categorical(focusedPath_))
		lanes << focusedPath_;
	else {
		const auto plotted = traces_->plotted();
		for (const auto& path : plotted)
			if (traces_->categorical(path))
				lanes << path;
	}
	const auto right = rightNs(), left = right - spanNs();
	const qint64 from = cursorShown_ ? cursorNs_ : direction > 0 ? left : right;
	std::optional<qint64> found;
	for (const auto& path : std::as_const(lanes)) {
		const auto* readings = traces_->readings(path);
		if (!readings || readings->size() < 2)
			continue;
		// A change is a reading whose value differs from the reading before it.
		std::optional<double> previous;
		std::optional<qint64> best;
		for (const auto& reading : *readings) {
			if (std::isnan(reading.value)) {
				previous.reset();
				continue;
			}
			if (previous && *previous != reading.value) {
				if (direction > 0 && reading.ns > from) {
					best = reading.ns;
					break;
				}
				if (direction < 0 && reading.ns < from)
					best = reading.ns;
			}
			previous = reading.value;
		}
		if (best && (!found || (direction > 0 ? *best < *found : *best > *found)))
			found = best;
	}
	const auto anchor = traces_->anchor();
	const auto utc = [&](qint64 ns) { return double(anchor.utcMs) + double(ns - anchor.monotonicNs) / 1e6; };
	if (!found) {
		const auto at = QDateTime::fromMSecsSinceEpoch(qint64(utc(from))).toString(QStringLiteral("HH:mm:ss.zzz"));
		const auto what = lanes.size() == 1 ? lanes.first() : tr("any state");
		Q_EMIT findFailed(lanes.isEmpty() ? tr("No booleans or enums are plotted to step through.")
		                  : direction > 0 ? tr("No change of %1 after %2 in the readings kept.").arg(what, at)
		                                  : tr("No change of %1 before %2 in the readings kept.").arg(what, at));
		return false;
	}
	putCursorAt(utc(*found));
	Q_EMIT changeFound();
	return true;
}

QVariant TraceView::valueAt(const QString& path) const
{
	if (!cursorShown_ || !traces_)
		return {};
	const auto* readings = traces_->readings(path);
	const auto* at = readings ? atOrBefore(*readings, cursorNs_) : nullptr;
	return at && !std::isnan(at->value) ? QVariant(at->value) : QVariant();
}

QVariant TraceView::valueAtRight(const QString& path) const
{
	if (!traces_)
		return {};
	// The edge in the readings' own time, never through a time of day: a
	// double of milliseconds since the epoch cannot hold a nanosecond.
	const auto* readings = traces_->readings(path);
	const auto* at = readings ? atOrBefore(*readings, rightNs()) : nullptr;
	return at && !std::isnan(at->value) ? QVariant(at->value) : QVariant();
}

QVariant TraceView::referenceValue(const QString& path) const
{
	const auto it = referenceValues_.constFind(path);
	return referenceShown_ && it != referenceValues_.cend() ? QVariant(*it) : QVariant();
}

QVariant TraceView::endValue(const QString& path) const
{
	if (!endShown_ || !traces_)
		return {};
	const auto* readings = traces_->readings(path);
	const auto* at = readings ? atOrBefore(*readings, endNs_) : nullptr;
	return at && !std::isnan(at->value) ? QVariant(at->value) : QVariant();
}

void TraceView::hoverMoveEvent(QHoverEvent* event)
{
	// Qt Quick repeats a hover each frame the scene changes, and when the
	// graph moves under a still pointer (the legend gaining a row); only a
	// pointer that moved in the window moves the cursor, so the keys' cursor
	// stays where they put it.
	pointerY_ = event->position().y();
	// Each part says by its shape what it moves: a cross on the graph, ↕ on
	// the value labels, ↔ on the time labels, a hand on a lane's name.
	if (gesture_ == Gesture::None) {
		const auto region = regionAt(event->position());
		setHoverRegion(region);
		const auto shape = shapeOf(region);
		if (cursor().shape() != shape)
			setCursor(shape);
	}
	// A gap band too narrow for its caption says it under the pointer.
	const auto gapWords = plotArea_.contains(event->position()) ? gapCaptionAt(event->position().x()) : QString();
	if (gapWords != hoverGap_) {
		hoverGap_ = gapWords;
		hoverGapX_ = event->position().x();
		Q_EMIT hoverGapChanged();
	}
	if (event->scenePosition() == hoverAt_)
		return;
	hoverAt_ = event->scenePosition();
	if (plotArea_.contains(event->position()))
		setCursorAt(event->position().x());
	else
		hideCursor();
}

void TraceView::hoverLeaveEvent(QHoverEvent*)
{
	hoverAt_ = QPointF(-1, -1);
	pointerY_ = -1;
	setHoverRegion(QString());
	if (!hoverGap_.isEmpty()) {
		hoverGap_.clear();
		Q_EMIT hoverGapChanged();
	}
	hideCursor();
}

std::pair<qint64, qint64> TraceView::kept() const
{
	qint64 oldest = 0, newest = 0;
	if (!traces_)
		return {0, 0};
	const auto plotted = traces_->plotted();
	for (const auto& path : plotted) {
		const auto* readings = traces_->readings(path);
		if (!readings || readings->empty())
			continue;
		oldest = oldest ? std::min(oldest, readings->front().ns) : readings->front().ns;
		newest = std::max(newest, readings->back().ns);
	}
	return {oldest, newest};
}

qint64 TraceView::spanNs() const
{
	if (showAll_ && !following_ && heldAllNs_)
		return heldAllNs_;
	if (showAll_) {
		const auto [oldest, newest] = kept();
		// All: everything kept, and a second at the least.
		return std::max<qint64>(1'000'000'000, newest - oldest);
	}
	return qint64(spanSeconds_ * 1e9);
}

void TraceView::hold(qint64 right)
{
	if (following_ && showAll_)
		heldAllNs_ = spanNs();
	// The picture may run past either end of the readings, into time with
	// none, but one reading always stays in view: the right edge between the
	// oldest reading kept and the newest plus one span. A span longer than
	// what is kept, All included, moves freely within that.
	const auto [oldest, newest] = kept();
	if (newest)
		right = std::clamp(right, oldest, newest + spanNs());
	frozenNs_ = right;
	following_ = false;
	Q_EMIT viewChanged();
	update();
}

void TraceView::leaveAll()
{
	// All moved by hand is All no more: the span of everything kept now, which
	// new readings no longer widen.
	if (!showAll_)
		return;
	const auto span = spanNs();
	showAll_ = false;
	heldAllNs_ = 0;
	spanSeconds_ = double(span) / 1e9;
}

void TraceView::moveTime(qint64 right)
{
	leaveAll();
	hold(right);
}

TraceView::ViewState TraceView::viewState() const
{
	return {following_, showAll_, valueAuto_, heldAllNs_, following_ ? 0 : rightNs(), spanSeconds_, manual_.low, manual_.high,
	        laneManual_, std::nullopt};
}

bool TraceView::remember(bool alone, bool withFocus)
{
	// A run of wheel steps or keys is one step back: 600 ms of quiet closes it.
	const auto now = QDateTime::currentMSecsSinceEpoch();
	const bool sameGesture = !alone && rememberedAtMs_ && now - rememberedAtMs_ < 600;
	rememberedAtMs_ = alone ? 0 : now;
	if (sameGesture && !back_.empty())
		return false;
	auto state = viewState();
	if (withFocus)
		state.focus = focusedPath_;
	back_.push_back(std::move(state));
	if (back_.size() > 50)
		back_.erase(back_.begin());
	Q_EMIT viewChanged();
	return true;
}

void TraceView::applyState(const ViewState& state)
{
	following_ = state.following;
	showAll_ = state.showAll;
	heldAllNs_ = state.heldAllNs;
	spanSeconds_ = state.spanSeconds;
	if (!state.following)
		frozenNs_ = state.frozenNs;
	valueAuto_ = state.valueAuto;
	manual_ = {state.manualLow, state.manualHigh};
	laneManual_ = state.laneManual;
	if (state.focus)
		focusedPath_ = *state.focus;
	if (valueAuto_)
		range_ = {};
}

void TraceView::goBack()
{
	if (back_.empty())
		return;
	const auto state = back_.back();
	back_.pop_back();
	rememberedAtMs_ = 0;
	applyState(state);
	Q_EMIT viewChanged();
	update();
}

namespace {
// The rows of the readings between left and right: every reading time of any
// path, and each path's reading at that time, if it has one.
struct ValueRows {
	// The rows in range, before any cap; times holds at most maxRows of them.
	std::size_t total = 0;
	std::vector<qint64> times;
	std::vector<std::vector<std::optional<double>>> cells; // [path][row]
};
ValueRows rowsBetween(const WatchTraces& traces, const QStringList& paths, qint64 left, qint64 right,
                      std::size_t maxRows = std::numeric_limits<std::size_t>::max())
{
	ValueRows out;
	for (const auto& path : paths) {
		const auto* readings = traces.readings(path);
		if (!readings)
			continue;
		for (auto it = std::lower_bound(readings->begin(), readings->end(), left,
		                                [](const TraceReading& r, qint64 at) { return r.ns < at; });
		     it != readings->end() && it->ns <= right; ++it)
			out.times.push_back(it->ns);
	}
	std::sort(out.times.begin(), out.times.end());
	out.times.erase(std::unique(out.times.begin(), out.times.end()), out.times.end());
	out.total = out.times.size();
	if (out.times.size() > maxRows)
		out.times.resize(maxRows);
	for (const auto& path : paths) {
		std::vector<std::optional<double>> column(out.times.size());
		if (const auto* readings = traces.readings(path)) {
			auto it = std::lower_bound(readings->begin(), readings->end(), left,
			                           [](const TraceReading& r, qint64 at) { return r.ns < at; });
			for (std::size_t row = 0; row < out.times.size() && it != readings->end(); ++row) {
				while (it != readings->end() && it->ns < out.times[row])
					++it;
				if (it != readings->end() && it->ns == out.times[row] && !std::isnan(it->value))
					column[row] = it->value;
			}
		}
		out.cells.push_back(std::move(column));
	}
	return out;
}
} // namespace

int TraceView::readingsInRange() const
{
	if (!traces_)
		return 0;
	const auto [left, right] = measuredNs();
	return int(rowsBetween(*traces_, traces_->plotted(), left, right).times.size());
}

QString TraceView::axisTitle() const
{
	if (!traces_ || stacked())
		return {};
	QString unit;
	bool any = false;
	const auto plotted = traces_->plotted();
	for (const auto& path : plotted) {
		if (traces_->categorical(path))
			continue;
		const auto own = traces_->unit(path);
		if (own.isEmpty() || traces_->multiplier(path) != 1 || traces_->offset(path) != 0 || (any && own != unit))
			return {};
		unit = own;
		any = true;
	}
	return any ? unit : QString{};
}

QStringList TraceView::axisUnits() const
{
	QStringList units;
	if (!traces_)
		return units;
	const auto plotted = traces_->plotted();
	for (const auto& path : plotted) {
		const auto own = traces_->categorical(path) ? QString{} : traces_->unit(path);
		if (!own.isEmpty() && !units.contains(own))
			units << own;
	}
	return units;
}

QString TraceView::valuesText(bool csv) const
{
	if (!traces_)
		return {};
	const auto paths = traces_->plotted();
	const auto [left, right] = measuredNs();
	// The clipboard gets a bounded text; a file is written whole.
	const auto rows = rowsBetween(*traces_, paths, left, right,
	                              csv ? std::numeric_limits<std::size_t>::max() : std::size_t(copyRowLimit));
	const auto anchor = traces_->anchor();
	const QLocale locale = csv ? QLocale::c() : QLocale();
	const QChar separator = csv ? QLatin1Char(',') : QLatin1Char('\t');
	// A cell with the separator or a quote is quoted, as CSV wants.
	const auto cell = [&](const QString& text) {
		if (!csv || !(text.contains(separator) || text.contains(QLatin1Char('"')) || text.contains(QLatin1Char('\n'))))
			return text;
		auto quoted = text;
		quoted.replace(QLatin1Char('"'), QStringLiteral("\"\""));
		return QLatin1Char('"') + quoted + QLatin1Char('"');
	};
	QStringList lines;
	QStringList header{tr("Time of day"), tr("Seconds from start")};
	// The unit in the header, never in the figures (VL-3f P1).
	for (const auto& path : paths) {
		const auto unit = traces_->categorical(path) ? QString{} : traces_->unit(path);
		header << cell(unit.isEmpty() ? path : QStringLiteral("%1 (%2)").arg(path, unit));
	}
	lines << header.join(separator);
	for (std::size_t row = 0; row < rows.times.size(); ++row) {
		const auto ns = rows.times[row];
		const auto utc = double(anchor.utcMs) + double(ns - anchor.monotonicNs) / 1e6;
		QStringList fields{QDateTime::fromMSecsSinceEpoch(qint64(utc)).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")),
		                   locale.toString(double(ns - anchor.monotonicNs) / 1e9, 'f', 3)};
		for (int column = 0; column < paths.size(); ++column) {
			const auto& value = rows.cells[std::size_t(column)][row];
			if (!value) {
				fields << QString();
				continue;
			}
			const auto words = traces_->categorical(paths[column]) ? traces_->stateText(paths[column], *value) : QString();
			fields << cell(words.isEmpty() ? locale.toString(*value, 'g', 15) : words);
		}
		lines << fields.join(separator);
	}
	if (rows.total > rows.times.size())
		lines << tr("Only the first %L1 of %L2 rows were copied; Save values writes them all.")
		             .arg(rows.times.size())
		             .arg(rows.total);
	if (const auto held = heldBetween(left, right); !csv && held.any())
		lines << tr("These are %1. Zoom in for every reading.").arg(held.words());
	return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

namespace {
// Whether a recording is there, or another SQLite database, or what lies beside one: a table takes the place of none.
// While somebody has it open its -wal lies beside it, or its writer's lock, and then it is not opened here: closing any
// descriptor of a file drops every POSIX lock this program holds on it.
bool holdsDatabase(const QString& path)
{
	const auto beside = {QStringLiteral("-wal"), QStringLiteral("-shm"), QStringLiteral("-journal"), QStringLiteral(".lock")};
	for (const auto& suffix : beside)
		if (path.endsWith(suffix, Qt::CaseInsensitive))
			return holdsDatabase(path.chopped(suffix.size()));
	const QFileInfo file(path);
	if (!file.isFile())
		return false;
	const auto name = file.canonicalFilePath();
	if (std::any_of(beside.begin(), beside.end(), [&](const QString& suffix) { return QFileInfo::exists(name + suffix); }))
		return true;
#ifdef Q_OS_UNIX
	// A second name of a file: what is written takes that name alone.
	if (struct stat of {}; ::stat(QFile::encodeName(name).constData(), &of) != 0 || of.st_nlink > 1)
		return false;
#endif
	QFile head(name);
	return head.open(QIODevice::ReadOnly) && head.read(16) == QByteArray("SQLite format 3\0", 16);
}
} // namespace

QString TraceView::saveValues(const QUrl& url) const
{
	const auto path = url.isLocalFile() ? url.toLocalFile() : url.toString();
	if (holdsDatabase(path))
		return tr("%1 could not be written: it is a recording or another database, and a table does not take its place; give the table another name").arg(path);
	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
		return tr("%1 could not be written: %2").arg(path, file.errorString());
	// Marked as UTF-8, as the Modbus map's table is: Excel takes the degree sign of a unit for two letters without it.
	file.write("\xEF\xBB\xBF" + valuesText(true).toUtf8());
	if (!file.commit())
		return tr("%1 could not be written: %2").arg(path, file.errorString());
	return {};
}

QString TraceView::saveRecorded(const QUrl& url) const
{
	auto* saver = traces_ ? traces_->saver() : nullptr;
	if (!saver)
		return tr("There is no recording here.");
	// As the menu says where; a path alone is taken too.
	const auto path = url.isLocalFile() ? url.toLocalFile() : url.toString();
	const auto [left, right] = measuredNs();
	return saver->save(path, left, right, !heldBetween(left, right).any() && readingsInRange() <= briefReadings);
}

void TraceView::zoomToBox(QPointF from, QPointF to)
{
	// Clipped to the plot by hand: QRectF::intersected makes a box with no
	// height (a level drag, which zooms the time only) an empty one.
	const QRectF drawn = QRectF(from, to).normalized();
	const QRectF box(QPointF(std::max(drawn.left(), plotArea_.left()), std::max(drawn.top(), plotArea_.top())),
	                 QPointF(std::min(drawn.right(), plotArea_.right()), std::min(drawn.bottom(), plotArea_.bottom())));
	if (plotArea_.width() <= 0)
		return;
	// The values, from a box over the numbers at least 8 px tall: stacked,
	// the values of the lane it starts in.
	QString lanePath;
	Range values;
	if (!numberLanes_.empty()) {
		if (const int at = laneAt(from.y()); at >= 0) {
			const auto& lane = numberLanes_[std::size_t(at)];
			const QRectF inLane = box.intersected(lane.valueRect);
			if (inLane.height() >= 8 && lane.shown.valid()) {
				const auto valueAt = [&](qreal y) {
					return lane.shown.high - (y - lane.valueRect.top()) / lane.valueRect.height() * (lane.shown.high - lane.shown.low);
				};
				values = {valueAt(inLane.bottom()), valueAt(inLane.top())};
				lanePath = lane.path;
			}
		}
	} else if (hasNumbers_ && box.height() >= 8 && shown_.valid() && valuesArea_.height() > 0 && box.top() >= valuesArea_.top() - 1 &&
	           box.top() <= valuesArea_.bottom()) {
		const auto valueAt = [&](qreal y) {
			return shown_.high - (y - valuesArea_.top()) / valuesArea_.height() * (shown_.high - shown_.low);
		};
		values = {valueAt(std::min(box.bottom(), valuesArea_.bottom())), valueAt(std::max(box.top(), valuesArea_.top()))};
	}
	// The time from a box at least 8 px wide; a narrower one zooms only the
	// values and keeps following; smaller both ways, nothing.
	const bool wide = box.width() >= 8;
	if (!wide && !values.valid())
		return;
	remember();
	if (values.valid()) {
		if (!lanePath.isEmpty()) {
			laneManual_.insert(lanePath, values);
		} else {
			valueAuto_ = false;
			manual_ = values;
		}
	}
	if (wide) {
		const auto span = spanNs();
		const auto right = rightNs();
		const auto left = right - span;
		const auto nsAt = [&](qreal x) { return left + qint64(double(span) * (x - plotArea_.left()) / plotArea_.width()); };
		const auto newLeft = nsAt(box.left()), newRight = nsAt(box.right());
		showAll_ = false;
		heldAllNs_ = 0;
		spanSeconds_ = std::max(0.01, double(newRight - newLeft) / 1e9);
		hold(newRight);
		return;
	}
	Q_EMIT viewChanged();
	update();
}

void TraceView::zoom(qreal factor, qreal at)
{
	if (!(factor > 0))
		return;
	// All is as far out as it goes: zooming out there changes nothing, and
	// leaves Follow as it was.
	if (showAll_ && factor > 1)
		return;
	remember();
	const auto span = spanNs();
	const auto right = rightNs();
	at = std::clamp<qreal>(at, 0, 1);
	const auto pinned = right - span + qint64(double(span) * at);
	const double next = std::clamp(double(span) * factor, 1e7, longestSeconds() * 1e9);
	// Out as far as what is kept, and no further: that is All.
	const auto [oldest, newest] = kept();
	if (newest && factor > 1 && next >= double(newest - oldest)) {
		showAll_ = true;
		heldAllNs_ = std::max<qint64>(1'000'000'000, newest - oldest);
		frozenNs_ = newest;
		following_ = false;
		Q_EMIT viewChanged();
		update();
		return;
	}
	showAll_ = false;
	heldAllNs_ = 0;
	spanSeconds_ = next / 1e9;
	// The time under the pointer stays under it.
	hold(pinned + qint64((double(right - pinned)) * next / double(span)));
}

void TraceView::pan(qreal part)
{
	remember();
	moveTime(rightNs() + qint64(double(spanNs()) * part));
}

void TraceView::toOldest()
{
	const auto [oldest, newest] = kept();
	if (!newest)
		return;
	remember();
	leaveAll();
	hold(oldest + spanNs());
}

void TraceView::setFromStart(bool fromStart)
{
	if (fromStart == fromStart_)
		return;
	fromStart_ = fromStart;
	// Curves of other runs are lined up on this axis.
	if (traces_)
		traces_->setAxisFromStart(fromStart);
	Q_EMIT viewChanged();
	update();
}

void TraceView::setChipColor(const QColor& color)
{
	if (color == chipColor_)
		return;
	chipColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setChipHeight(qreal height)
{
	height = std::max<qreal>(0, height);
	if (qFuzzyCompare(height + 1, chipHeight_ + 1))
		return;
	chipHeight_ = height;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setGapLineColor(const QColor& color)
{
	if (color == gapLineColor_)
		return;
	gapLineColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setGapWrongColor(const QColor& color)
{
	if (color == gapWrongColor_)
		return;
	gapWrongColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setDated(bool dated)
{
	if (dated == dated_)
		return;
	dated_ = dated;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setGapColor(const QColor& color)
{
	if (color == gapColor_)
		return;
	gapColor_ = color;
	Q_EMIT styleChanged();
	update();
}

QColor TraceView::curveColor(const QString& path) const
{
	if (traces_) {
		if (const auto own = traces_->color(path); !own.isEmpty())
			return QColor(own);
		const int at = traces_->colorIndex(path);
		if (at >= 0 && at < colors_.size())
			return colors_[at].value<QColor>();
	}
	return labelColor_;
}

void TraceView::setFocusedPath(const QString& path)
{
	if (path == focusedPath_)
		return;
	focusedPath_ = path;
	// Focusing a curve, or leaving it, fits the values afresh.
	valueAuto_ = true;
	range_ = {};
	Q_EMIT viewChanged();
	update();
}

void TraceView::zoomValues(qreal factor, qreal at)
{
	// Only bools and enums: there are no values to zoom.
	if (!hasNumbers_)
		return;
	if (!numberLanes_.empty()) {
		// Stacked: each aimed lane about the same point of its height.
		const auto aimed = valueLanes();
		QHash<QString, Range> next;
		for (const auto& lane : numberLanes_)
			if (aimed.contains(lane.path))
				if (const auto range = zoomed(lane.shown, factor, at); range.valid())
					next.insert(lane.path, range);
		if (next.isEmpty())
			return;
		remember();
		laneManual_.insert(next);
		Q_EMIT viewChanged();
		update();
		return;
	}
	const auto next = zoomed(shown_, factor, at);
	if (!next.valid())
		return;
	remember();
	valueAuto_ = false;
	manual_ = next;
	Q_EMIT viewChanged();
	update();
}

void TraceView::panValues(qreal part)
{
	if (!hasNumbers_)
		return;
	if (!numberLanes_.empty()) {
		const auto aimed = valueLanes();
		if (aimed.isEmpty())
			return;
		remember();
		for (const auto& lane : numberLanes_)
			if (aimed.contains(lane.path) && lane.shown.valid()) {
				const double shift = (lane.shown.high - lane.shown.low) * part;
				laneManual_.insert(lane.path, {lane.shown.low + shift, lane.shown.high + shift});
			}
		Q_EMIT viewChanged();
		update();
		return;
	}
	if (!shown_.valid())
		return;
	remember();
	const double shift = (shown_.high - shown_.low) * part;
	valueAuto_ = false;
	manual_ = {shown_.low + shift, shown_.high + shift};
	Q_EMIT viewChanged();
	update();
}

void TraceView::autoValues()
{
	// Every lane too.
	if (valueAuto_ && laneManual_.isEmpty())
		return;
	remember();
	valueAuto_ = true;
	range_ = {};
	laneManual_.clear();
	laneRange_.clear();
	Q_EMIT viewChanged();
	update();
}

QString TraceView::boundedNumber() const
{
	QStringList numbers;
	const auto plotted = traces_ ? traces_->plotted() : QStringList{};
	for (const auto& path : plotted)
		if (!traces_->categorical(path))
			numbers << path;
	return numbers.contains(focusedPath_) ? focusedPath_ : numbers.size() == 1 ? numbers.first() : QString{};
}

TraceView::Range TraceView::withBounds(const QString& path, const Range& range, qreal height) const
{
	Range bounds;
	bool any = false;
	const double k = traces_->multiplier(path), b = traces_->offset(path);
	const auto declared = traces_->bounds(path);
	for (const auto& bound : declared) {
		const double v = k * bound.value + b;
		if (!std::isfinite(v) || std::abs(v) > valueLimit)
			continue;
		bounds.low = any ? std::min(bounds.low, v) : v;
		bounds.high = any ? std::max(bounds.high, v) : v;
		any = true;
	}
	if (!any)
		return {};
	const Range all = range.valid() ? Range{std::min(range.low, bounds.low), std::max(range.high, bounds.high)} : bounds;
	// A line of words at either end, so each stands outside what it bounds.
	const double share = std::clamp((QFontMetricsF(font_).height() + 4) / std::max<qreal>(1, height), 0.05, 0.3);
	const double span = all.high > all.low ? all.high - all.low : all.high == 0 ? 1 : std::abs(all.high) * 0.1;
	const double margin = span * share / (1 - 2 * share);
	return {std::min(all.low, bounds.low - margin), std::max(all.high, bounds.high + margin)};
}

void TraceView::fitLimits()
{
	if (!traces_ || !hasNumbers_)
		return;
	if (!numberLanes_.empty()) {
		QHash<QString, Range> next;
		for (const auto& lane : numberLanes_)
			if (const auto range = withBounds(lane.path, laneRange_.value(lane.path), lane.valueRect.height()); range.valid())
				next.insert(lane.path, range);
		if (next.isEmpty())
			return;
		remember(true);
		laneManual_.insert(next);
	} else {
		const auto path = boundedNumber();
		const auto range = path.isEmpty() ? Range{} : withBounds(path, range_, valuesArea_.height());
		if (!range.valid())
			return;
		remember(true);
		valueAuto_ = false;
		manual_ = range;
	}
	Q_EMIT viewChanged();
	update();
}

void TraceView::autoLane(const QString& path)
{
	if (!laneManual_.contains(path))
		return;
	remember();
	laneManual_.remove(path);
	laneRange_.remove(path);
	Q_EMIT viewChanged();
	update();
}

QString TraceView::setValueRange(qreal low, qreal high, const QString& path)
{
	if (!hasNumbers_)
		return tr("No numbers are plotted.");
	if (!std::isfinite(low) || !std::isfinite(high) || low < -valueLimit || high > valueLimit)
		return tr("Type a number in From and in To.");
	if (!(high - low > std::max(std::abs(low), std::abs(high)) * 1e-12 + 1e-300))
		return tr("From must be below To.");
	const Range range{low, high};
	if (!numberLanes_.empty()) {
		QHash<QString, Range> next;
		for (const auto& lane : numberLanes_)
			if (path.isEmpty() || lane.path == path)
				next.insert(lane.path, range);
		if (next.isEmpty())
			return tr("%1 has no lane of numbers.").arg(path);
		remember(true);
		laneManual_.insert(next);
	} else {
		remember(true);
		valueAuto_ = false;
		manual_ = range;
	}
	Q_EMIT viewChanged();
	update();
	return {};
}

void TraceView::zoomValuesAt(qreal factor, QPointF at)
{
	pointerY_ = at.y();
	// Stacked: the lane under the pointer; between lanes or over a bool or
	// an enum, nothing.
	if (!numberLanes_.empty()) {
		if (const int lane = laneAt(at.y()); lane >= 0) {
			const auto& rect = numberLanes_[std::size_t(lane)].valueRect;
			zoomValues(factor, (at.y() - rect.top()) / std::max<qreal>(1, rect.height()));
		}
		return;
	}
	zoomValues(factor, (at.y() - valuesArea_.top()) / std::max<qreal>(1, valuesArea_.height()));
}

void TraceView::panValuesAt(qreal part, QPointF at)
{
	pointerY_ = at.y();
	if (!numberLanes_.empty() && laneAt(at.y()) < 0)
		return;
	panValues(part);
}

QString TraceView::regionAt(QPointF at) const
{
	if (plotArea_.width() <= 0 || at.x() < 0 || at.y() < 0 || at.x() > width() || at.y() > height())
		return {};
	// Under the plot, the time labels; the corner under the value labels is
	// neither.
	if (at.y() > plotArea_.bottom())
		return at.x() >= plotArea_.left() ? QStringLiteral("time") : QString();
	// Left of it, the value labels: beside the numbers only, not a bool's or
	// an enum's name.
	if (at.x() < plotArea_.left())
		return hasNumbers_ && at.y() >= valuesArea_.top() && at.y() <= valuesArea_.bottom() ? QStringLiteral("values") : QString();
	for (const auto& lane : numberLanes_)
		if (lane.nameRect.contains(at))
			return QStringLiteral("laneName");
	return QStringLiteral("graph");
}

Qt::CursorShape TraceView::shapeOf(const QString& region)
{
	if (region == QLatin1String("graph"))
		return Qt::CrossCursor;
	if (region == QLatin1String("values"))
		return Qt::SizeVerCursor;
	if (region == QLatin1String("time"))
		return Qt::SizeHorCursor;
	if (region == QLatin1String("laneName"))
		return Qt::PointingHandCursor;
	return Qt::ArrowCursor;
}

void TraceView::setHoverRegion(const QString& region)
{
	if (region == hoverRegion_)
		return;
	hoverRegion_ = region;
	Q_EMIT hoverRegionChanged();
}

TraceView::Pins TraceView::pins() const
{
	return {referenceShown_, endShown_, referenceNs_, endNs_, referenceValues_, focusedPath_};
}

void TraceView::restorePins(const Pins& pins)
{
	referenceShown_ = pins.reference;
	endShown_ = pins.end;
	referenceNs_ = pins.referenceNs;
	endNs_ = pins.endNs;
	referenceValues_ = pins.referenceValues;
	// A lane's name toggles the focus only while stacked, where each lane
	// keeps its own Auto: put back as it was, nothing refitted.
	focusedPath_ = pins.focus;
	Q_EMIT cursorChanged();
	Q_EMIT viewChanged();
	update();
}

bool TraceView::gestureHolds() const
{
	return gesture_ != Gesture::None || (lastWheelMs_ && QDateTime::currentMSecsSinceEpoch() - lastWheelMs_ < 600);
}

void TraceView::takeStep()
{
	if (stepTaken_)
		return;
	stepTaken_ = true;
	stepPushed_ = remember();
}

void TraceView::mousePressEvent(QMouseEvent* event)
{
	event->accept();
	const auto button = event->button();
	// Only this button down: whatever an earlier press left (a release that
	// never came) is over.
	if (event->buttons() == button) {
		ignoreUntilUp_ = false;
		if (gesture_ != Gesture::None)
			endGesture(lastPointer_);
	}
	// A second button during a gesture: nothing until every button is up.
	if (gesture_ != Gesture::None || ignoreUntilUp_)
		return;
	forceActiveFocus(Qt::MouseFocusReason);
	const auto at = event->position();
	const auto region = regionAt(at);
	const bool inGraph = region == QLatin1String("graph") || region == QLatin1String("laneName");
	// The kind is fixed here; modifiers changed later change nothing.
	Gesture kind = Gesture::None;
	if (button == Qt::RightButton) {
		kind = inGraph ? Gesture::Box : Gesture::MenuOnly;
	} else if (button == Qt::LeftButton || button == Qt::MiddleButton) {
		if (region == QLatin1String("values"))
			kind = Gesture::ValueAxis;
		else if (region == QLatin1String("time"))
			kind = Gesture::TimeAxis;
		else if (inGraph)
			kind = button == Qt::MiddleButton                     ? Gesture::Middle
			       : (event->modifiers() & Qt::ControlModifier) ? Gesture::Box
			                                                      : Gesture::Plain;
	}
	// What the pins were, for a double-click to put back.
	if (button == Qt::LeftButton) {
		previousPins_ = pressPins_;
		pressPins_ = pins();
	}
	if (kind == Gesture::None)
		return;
	gesture_ = kind;
	gestureButton_ = button;
	pressAt_ = lastPointer_ = at;
	pointerY_ = at.y();
	pressRightNs_ = rightNs();
	pressSpanNs_ = spanNs();
	pressAll_ = showAll_;
	pressState_ = viewState();
	dragging_ = timeEngaged_ = valuesEngaged_ = timeStretch_ = false;
	stepTaken_ = stepPushed_ = false;
	boxing_ = false;
	boxFrom_ = boxTo_ = at;
	columnFrozen_ = true;
	frozenLeft_ = plotArea_.left();
	// The values this press can move: the lane it began in while stacked,
	// the shared axis over the numbers; none over a bool or an enum.
	pressLane_.clear();
	pressHasValues_ = false;
	if (hasNumbers_ && kind != Gesture::TimeAxis && kind != Gesture::MenuOnly) {
		if (!numberLanes_.empty()) {
			if (const int lane = laneAt(at.y()); lane >= 0) {
				pressLane_ = numberLanes_[std::size_t(lane)].path;
				pressHasValues_ = true;
			}
		} else {
			pressHasValues_ = at.y() >= valuesArea_.top() && at.y() <= valuesArea_.bottom();
		}
	}
	setHoverRegion(QString());
	if (kind == Gesture::ValueAxis)
		setCursor(Qt::SizeVerCursor);
	else if (kind == Gesture::TimeAxis)
		setCursor(Qt::SizeHorCursor);
}

void TraceView::mouseDoubleClickEvent(QMouseEvent* event)
{
	event->accept();
	if (event->button() != Qt::LeftButton)
		return;
	const auto at = event->position();
	const auto region = regionAt(at);
	// The rest of this press does nothing, even if it then moves.
	if (gesture_ != Gesture::None) {
		if (boxing_) {
			boxing_ = false;
			Q_EMIT cursorChanged();
		}
		dragging_ = timeEngaged_ = valuesEngaged_ = timeStretch_ = false;
		gesture_ = Gesture::Cancelled;
	}
	if (region == QLatin1String("values")) {
		// On the value labels: fitted again - stacked, the lane there.
		if (numberLanes_.empty()) {
			autoValues();
		} else if (const int lane = laneAt(at.y()); lane >= 0) {
			autoLane(numberLanes_[std::size_t(lane)].path);
		}
	} else if (region == QLatin1String("time")) {
		// On the time labels: the time to All, following where Follow is
		// offered; the values as they are.
		choosePreset(0);
	} else if (region == QLatin1String("graph") || region == QLatin1String("laneName")) {
		// In the graph: its first click undone - a pin moved, pinned or
		// removed, a lane's focus - and everything fitted.
		restorePins(previousPins_);
		fitAll();
	}
}

void TraceView::mouseMoveEvent(QMouseEvent* event)
{
	event->accept();
	if (gesture_ == Gesture::None || gesture_ == Gesture::Cancelled)
		return;
	const auto at = event->position();
	lastPointer_ = at;
	pointerY_ = at.y();
	if (!dragging_) {
		const QPointF moved = at - pressAt_;
		// A press stays a click until the pointer is 4 px away either way.
		if (std::max(std::abs(moved.x()), std::abs(moved.y())) < 4)
			return;
		dragging_ = true;
		startDrag(moved);
	}
	dragTo(at);
}

void TraceView::startDrag(QPointF moved)
{
	const qreal dx = std::abs(moved.x()), dy = std::abs(moved.y());
	switch (gesture_) {
		case Gesture::Box:
			boxing_ = true;
			setCursor(Qt::CrossCursor);
			break;
		case Gesture::Plain: {
			// The axis by how the drag starts: sideways the time, up or down
			// the values, diagonal both. A wobble never stops Follow or Auto.
			const bool sideways = dx >= 2 * dy, upright = dy >= 2 * dx;
			setCursor(Qt::ClosedHandCursor);
			if (!upright)
				engageTime(pressAt_.x(), pressRightNs_);
			if (!sideways)
				engageValues(pressAt_.y());
			break;
		}
		case Gesture::Middle:
			// Free, no lock.
			setCursor(Qt::ClosedHandCursor);
			engageTime(pressAt_.x(), pressRightNs_);
			engageValues(pressAt_.y());
			break;
		case Gesture::ValueAxis:
			engageValues(pressAt_.y());
			break;
		case Gesture::TimeAxis:
			// Along the time labels the time moves; across them, up or down,
			// it is stretched or squeezed about the press.
			timeStretch_ = dy >= 2 * dx;
			if (!timeStretch_)
				engageTime(pressAt_.x(), pressRightNs_);
			break;
		default:
			break;
	}
}

void TraceView::engageTime(qreal baseX, qint64 baseRight)
{
	// The moment the time takes hold: one step back, All given way to the
	// span of everything kept, Follow off.
	takeStep();
	leaveAll();
	timeEngaged_ = true;
	timeBaseX_ = baseX;
	timeBaseRightNs_ = baseRight;
	hold(baseRight);
}

void TraceView::engageValues(qreal baseY)
{
	if (!pressHasValues_)
		return;
	Range base;
	if (!pressLane_.isEmpty()) {
		const auto* lane = numberLane(pressLane_);
		if (!lane || !lane->shown.valid())
			return;
		base = lane->shown;
	} else {
		if (!shown_.valid())
			return;
		base = shown_;
	}
	takeStep();
	valuesEngaged_ = true;
	valueBaseY_ = baseY;
	valueBase_ = base;
	// Manual from the values drawn now, so nothing jumps; Auto (A) at once.
	if (!pressLane_.isEmpty()) {
		laneManual_.insert(pressLane_, base);
	} else {
		valueAuto_ = false;
		manual_ = base;
	}
	Q_EMIT viewChanged();
	update();
}

void TraceView::dragTo(QPointF at)
{
	switch (gesture_) {
		case Gesture::Box:
			boxTo_ = at;
			Q_EMIT cursorChanged();
			update();
			return;
		case Gesture::Plain: {
			// A locked axis joins once the pointer has gone 24 px along it, and
			// follows from that point on, so the picture does not jump.
			const QPointF moved = at - pressAt_;
			if (!timeEngaged_ && std::abs(moved.x()) >= 24)
				engageTime(pressAt_.x() + std::copysign(24.0, moved.x()), rightNs());
			if (!valuesEngaged_ && pressHasValues_ && std::abs(moved.y()) >= 24)
				engageValues(pressAt_.y() + std::copysign(24.0, moved.y()));
			break;
		}
		case Gesture::TimeAxis:
			if (timeStretch_) {
				// Up stretches the time, down squeezes it, about the time at
				// the press: a hundred pixels double or halve it. Out as far as
				// All and no further; at All, squeezing changes nothing.
				const double factor = std::pow(2.0, (at.y() - pressAt_.y()) / 100.0);
				const auto [oldest, newest] = kept();
				const double next = std::clamp(double(pressSpanNs_) * factor, 1e7, longestSeconds() * 1e9);
				if (pressAll_ && factor >= 1) {
					if (stepTaken_) {
						applyState(pressState_);
						if (stepPushed_ && !back_.empty())
							back_.pop_back();
						stepTaken_ = stepPushed_ = false;
						rememberedAtMs_ = 0;
						Q_EMIT viewChanged();
						update();
					}
					return;
				}
				takeStep();
				if (newest && factor > 1 && next >= double(newest - oldest)) {
					showAll_ = true;
					heldAllNs_ = std::max<qint64>(1'000'000'000, newest - oldest);
					frozenNs_ = newest;
					following_ = false;
					Q_EMIT viewChanged();
					update();
					return;
				}
				const qreal widthPx = std::max<qreal>(1, plotArea_.width());
				const double across = std::clamp<double>((pressAt_.x() - plotArea_.left()) / widthPx, 0, 1);
				const qint64 pinned = pressRightNs_ - pressSpanNs_ + qint64(double(pressSpanNs_) * across);
				showAll_ = false;
				heldAllNs_ = 0;
				spanSeconds_ = next / 1e9;
				hold(pinned + qint64(double(pressRightNs_ - pinned) * next / double(pressSpanNs_)));
				return;
			}
			break;
		default:
			break;
	}
	// While an axis is engaged, the point grabbed stays under the pointer.
	if (timeEngaged_) {
		const qreal widthPx = std::max<qreal>(1, plotArea_.width());
		hold(timeBaseRightNs_ - qint64(double(spanNs()) * (at.x() - timeBaseX_) / widthPx));
	}
	if (valuesEngaged_) {
		const auto* lane = pressLane_.isEmpty() ? nullptr : numberLane(pressLane_);
		const qreal heightPx = std::max<qreal>(1, lane ? lane->valueRect.height() : valuesArea_.height());
		const double shift = (valueBase_.high - valueBase_.low) * (at.y() - valueBaseY_) / heightPx;
		const Range moved{valueBase_.low + shift, valueBase_.high + shift};
		if (lane) {
			laneManual_.insert(pressLane_, moved);
		} else {
			valueAuto_ = false;
			manual_ = moved;
		}
		Q_EMIT viewChanged();
		update();
	}
}

void TraceView::endGesture(QPointF at)
{
	gesture_ = Gesture::None;
	gestureButton_ = Qt::NoButton;
	dragging_ = timeEngaged_ = valuesEngaged_ = timeStretch_ = false;
	stepTaken_ = stepPushed_ = false;
	// The label column refits, and Auto may narrow again.
	columnFrozen_ = false;
	if (boxing_) {
		boxing_ = false;
		Q_EMIT cursorChanged();
	}
	lastPointer_ = at;
	const auto region = regionAt(at);
	setCursor(shapeOf(region));
	setHoverRegion(region);
	update();
}

void TraceView::cancelGesture()
{
	// The view as it was at the press: a snapshot, not a step back.
	if (stepTaken_) {
		applyState(pressState_);
		if (stepPushed_ && !back_.empty())
			back_.pop_back();
		rememberedAtMs_ = 0;
	}
	stepTaken_ = stepPushed_ = false;
	dragging_ = timeEngaged_ = valuesEngaged_ = timeStretch_ = false;
	if (boxing_) {
		boxing_ = false;
		Q_EMIT cursorChanged();
	}
	gesture_ = Gesture::Cancelled;
	setCursor(shapeOf(regionAt(lastPointer_)));
	Q_EMIT viewChanged();
	update();
}

void TraceView::mouseUngrabEvent()
{
	// The grab lost mid-gesture (a popup, another window): a move keeps where
	// it got to, a box is dropped without zooming.
	if (gesture_ != Gesture::None)
		endGesture(lastPointer_);
}

void TraceView::mouseReleaseEvent(QMouseEvent* event)
{
	event->accept();
	if (gesture_ == Gesture::None || event->button() != gestureButton_) {
		if (event->buttons() == Qt::NoButton)
			ignoreUntilUp_ = false;
		return;
	}
	const auto kind = gesture_;
	const bool dragged = dragging_;
	const auto at = event->position();
	const auto from = boxFrom_;
	endGesture(at);
	if (event->buttons() != Qt::NoButton)
		ignoreUntilUp_ = true;
	switch (kind) {
		case Gesture::Box:
			// A right click, under 4 px: the graph's menu. Ctrl and a click: nothing.
			if (dragged)
				zoomToBox(from, at);
			else if (event->button() == Qt::RightButton)
				Q_EMIT contextMenuRequested(at);
			break;
		case Gesture::MenuOnly:
			if (!dragged)
				Q_EMIT contextMenuRequested(at);
			break;
		case Gesture::Plain:
			if (!dragged && plotArea_.contains(at)) {
				// A click: on a lane's name focuses its curve (again:
				// unfocuses), on the reference takes it away, anywhere else
				// pins it where the cursor snapped.
				const auto named = std::find_if(numberLanes_.begin(), numberLanes_.end(),
				                                [&](const NumberLane& lane) { return lane.nameRect.contains(at); });
				if (named != numberLanes_.end()) {
					setFocusedPath(focusedPath_ == named->path ? QString() : named->path);
				} else {
					setCursorAt(at.x());
					if (endShown_ && std::abs(at.x() - endX_) <= 4)
						clearEnd();
					else if (referenceShown_ && std::abs(at.x() - referenceX_) <= 4)
						clearReference();
					else if (event->modifiers() & Qt::ShiftModifier)
						pinEnd();
					else
						pinReference();
				}
			}
			break;
		default:
			break;
	}
}

void TraceView::wheelEvent(QWheelEvent* event)
{
	// Every wheel over the graph is the Plot's: nothing behind it scrolls.
	event->accept();
	// While a button is held, the wheel does nothing.
	if (gesture_ != Gesture::None || event->buttons() != Qt::NoButton)
		return;
	QPoint delta = event->angleDelta();
	if (delta.isNull())
		delta = event->pixelDelta();
	const qreal up = delta.y(), sideways = delta.x();
	if (up == 0 && sideways == 0)
		return;
	const auto at = event->position();
	const auto region = regionAt(at);
	const auto modifiers = event->modifiers();
	// Ctrl means the values; Shift, Alt or a sideways wheel mean move instead
	// of zoom - whichever delta came, 120 a notch, fractions in proportion.
	const bool values = modifiers & Qt::ControlModifier;
	const bool move = (modifiers & (Qt::ShiftModifier | Qt::AltModifier)) || up == 0;
	const qreal notches = (up != 0 ? up : sideways) / 120.0;
	lastWheelMs_ = QDateTime::currentMSecsSinceEpoch();
	wheelQuiet_.start();
	pointerY_ = at.y();
	const qreal across = (at.x() - plotArea_.left()) / std::max<qreal>(1, plotArea_.width());
	if (region == QLatin1String("time")) {
		// The time alone: Ctrl changes nothing here.
		if (move)
			pan(-0.1 * notches);
		else
			zoom(std::pow(0.8, notches), across);
	} else if (region == QLatin1String("values")) {
		if (move)
			panValuesAt(0.1 * notches, at);
		else
			zoomValuesAt(std::pow(0.8, notches), at);
	} else if (region == QLatin1String("graph") || region == QLatin1String("laneName")) {
		if (values && move)
			panValuesAt(0.1 * notches, at);
		else if (values)
			zoomValuesAt(std::pow(0.8, notches), at);
		else if (move)
			pan(-0.1 * notches);
		else
			zoom(std::pow(0.8, notches), across);
	}
}

bool TraceView::event(QEvent* event)
{
	// A pinch where the platform gives one (macOS, Wayland): as Ctrl and the
	// wheel, the values about the fingers. Rotation and swipe are not used.
	if (event->type() == QEvent::NativeGesture) {
		auto* gesture = static_cast<QNativeGestureEvent*>(event);
		if (gesture->gestureType() == Qt::ZoomNativeGesture && gesture_ == Gesture::None) {
			const double value = gesture->value();
			if (value > -1)
				zoomValuesAt(1.0 / (1.0 + value), gesture->position());
			event->accept();
			return true;
		}
	}
	return QQuickPaintedItem::event(event);
}

void TraceView::keyPressEvent(QKeyEvent* event)
{
	const bool shift = event->modifiers() & Qt::ShiftModifier;
	const bool control = event->modifiers() & Qt::ControlModifier;
	switch (event->key()) {
		case Qt::Key_Up:
			if (control)
				zoomValues(0.8);
			else
				panValues(0.1);
			break;
		case Qt::Key_Down:
			if (control)
				zoomValues(1.25);
			else
				panValues(-0.1);
			break;
		case Qt::Key_A:
			// Shift+A: with their limits, where there are any.
			if ((event->modifiers() & Qt::ShiftModifier) && limitsKnown_)
				fitLimits();
			else
				autoValues();
			break;
		case Qt::Key_Backspace:
			goBack();
			break;
		case Qt::Key_Left:
			if (event->modifiers() & Qt::AltModifier)
				goBack();
			else if (control)
				stepChange(-1);
			else if (shift)
				stepCursor(-1);
			else
				pan(-0.1);
			break;
		case Qt::Key_Right:
			if (control)
				stepChange(1);
			else if (shift)
				stepCursor(1);
			else
				pan(0.1);
			break;
		case Qt::Key_Return:
		case Qt::Key_Enter:
			if (!cursorShown_)
				stepCursor(0);
			if (shift)
				pinEnd();
			else
				pinReference();
			break;
		case Qt::Key_Escape:
			// During a gesture, the gesture: the view as it was at the press.
			// Else the end first, then the reference, then the keyboard's cursor.
			if (gesture_ == Gesture::Cancelled)
				break;
			if (gesture_ != Gesture::None)
				cancelGesture();
			else if (endShown_)
				clearEnd();
			else if (referenceShown_)
				clearReference();
			else if (cursorShown_)
				hideCursor();
			else
				event->ignore();
			if (!event->isAccepted())
				return;
			break;
		case Qt::Key_Plus:
		case Qt::Key_Equal:
			zoom(0.8);
			break;
		case Qt::Key_Minus:
		case Qt::Key_Underscore:
			zoom(1.25);
			break;
		case Qt::Key_Home:
			toOldest();
			break;
		case Qt::Key_End:
			follow();
			break;
		case Qt::Key_Space:
		case Qt::Key_H:
			// A finished run has no Follow to toggle.
			if (!followable_)
				break;
			if (following_)
				hold(rightNs());
			else
				follow();
			break;
		case Qt::Key_F:
			if (control || (event->modifiers() & Qt::AltModifier)) {
				event->ignore();
				return;
			}
			fitAll();
			break;
		case Qt::Key_1:
			choosePreset(10);
			break;
		case Qt::Key_2:
			choosePreset(60);
			break;
		case Qt::Key_3:
			choosePreset(600);
			break;
		case Qt::Key_4:
			choosePreset(0);
			break;
		default:
			event->ignore();
			return;
	}
	event->accept();
}

void TraceView::setColors(const QVariantList& colors)
{
	colors_ = colors;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setGridColor(const QColor& color)
{
	if (color == gridColor_)
		return;
	gridColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setLabelColor(const QColor& color)
{
	if (color == labelColor_)
		return;
	labelColor_ = color;
	Q_EMIT styleChanged();
	update();
}

void TraceView::setFont(const QFont& font)
{
	if (font == font_)
		return;
	font_ = font;
	Q_EMIT styleChanged();
	update();
}

qint64 TraceView::rightNs() const
{
	if (!following_)
		return frozenNs_;
	// Following, the right edge is the newest reading, or on its way there:
	// it rests when reading stops, never sliding over empty time.
	if (edgeNs_)
		return edgeNs_;
	const auto newest = traces_ ? traces_->newestNs() : 0;
	return newest ? newest : WatchTraces::nowNs();
}

bool TraceView::glides() const
{
	return glide_ && following_ && !showAll_ && layered();
}

int TraceView::frameMs() const
{
	constexpr int slowest = 50;
	if (!edge_->moving() || !glides())
		return slowest;
	const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
	const qreal pixelsPerSecond = plotArea_.width() * ratio / spanSeconds_;
	// 14 ms and the wait for the display's next refresh: 60 frames a second at
	// 60, 120 and 240 Hz.
	return pixelsPerSecond > 0 ? std::clamp(int(1000 / pixelsPerSecond), 14, slowest) : slowest;
}

void TraceView::schedule()
{
	if (traces_)
		edge_->arrived(traces_->newestNs(), WatchTraces::nowNs());
	// Held, the picture stays but how far behind it is still changes.
	if (!frames_.isActive() && isVisible() && traces_ && !traces_->plotted().isEmpty())
		frames_.start(frameMs());
}

void TraceView::tick()
{
	update();
}

void TraceView::update()
{
	composeWanted_ = true;
	polish();
	QQuickPaintedItem::update();
}

void TraceView::updatePolish()
{
	if (composeWanted_)
		compose();
}

void TraceView::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
	QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
	if (newGeometry.size() != oldGeometry.size()) {
		if (curvesLayer_) {
			curvesLayer_->setSize(newGeometry.size());
			overLayer_->setSize(newGeometry.size());
		}
		update();
	}
}

void TraceView::itemChange(ItemChange change, const ItemChangeData& value)
{
	QQuickPaintedItem::itemChange(change, value);
	if (change == ItemSceneChange)
		chooseLayers();
	// Shown again: paint() drew nothing while the view was hidden.
	if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged ||
	    (change == ItemVisibleHasChanged && value.boolValue))
		update();
}

void TraceView::paint(QPainter* painter)
{
	// The scene graph paints a hidden item too - a tab behind another - at
	// every change of its size: nothing to draw until it is shown.
	if (!isVisible())
		return;
	// A paint nobody polished for - a new size or a window's first frame -
	// composes here, as every paint did before PL-2.
	const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
	if (composeWanted_ || under_.empty() || composedSize_ != size() || !qFuzzyCompare(composedRatio_, ratio))
		compose();
	under_.replay(painter);
	// Without the GPU layers - the software scene graph, or a build without
	// Qt Canvas Painter - all three here.
	if (!layered()) {
		if (curveList_)
			paintCurves(painter, *curveList_);
		over_.replay(painter);
	}
}

bool TraceView::layered() const
{
	// chooseLayers()' answer, not curvesLayer_->isVisible(): Qt says false
	// for every child of a hidden item.
	return gpuLayers_;
}

void TraceView::chooseLayers()
{
	// The GPU strokes the curves wherever the scene graph has one (PL-2). The
	// layers are made the first time a window with a GPU takes the item - a
	// QQuickRhiItem on the software scene graph warns that it cannot work -
	// and stacked under every child the host gave the view. Until then, and
	// on the software scene graph, paint() draws all three layers itself.
	// QT_QUICK_BACKEND=software shows in the backend's name, not always in
	// graphicsApi().
#ifdef TELEMETRY_UX_CANVAS_PAINTER
	const bool gpu = window() && QQuickWindow::graphicsApi() != QSGRendererInterface::Software &&
	                 QQuickWindow::sceneGraphBackend() != QLatin1String("software");
	if (gpu && !curvesLayer_) {
		const auto children = childItems();
		curvesLayer_ = new TraceCurves(this);
		overLayer_ = new TraceOverlay(this, [this](QPainter* painter) { over_.replay(painter); });
		if (!children.isEmpty()) {
			curvesLayer_->stackBefore(children.front());
			overLayer_->stackBefore(children.front());
		}
		curvesLayer_->setSize(size());
		overLayer_->setSize(size());
	}
	const bool other = gpu != std::exchange(gpuLayers_, gpu);
	if (curvesLayer_) {
		curvesLayer_->setVisible(gpu);
		overLayer_->setVisible(gpu);
	}
	if (other)
		Q_EMIT viewChanged();
#endif
}

void TraceView::handLayers()
{
	if (!layered())
		return;
#ifdef TELEMETRY_UX_CANVAS_PAINTER
	static_cast<TraceCurves*>(curvesLayer_)->setCurves(curveList_);
#endif
	// Nothing over the curves, now or in the frame before: as large as the
	// Plot, the layer costs as much empty as full.
	if (!over_.blank() || !overBlank_)
		overLayer_->update();
	overBlank_ = over_.blank();
}

void TraceView::compose()
{
	composeWanted_ = false;
	composedSize_ = size();
	composedRatio_ = window() ? window()->effectiveDevicePixelRatio() : 1.0;
	under_.clear();
	over_.clear();
	TraceFrame* painter = &under_;
	const Range shownBefore = shown_;
	const QFontMetricsF metrics(font_);
	const qreal pad = std::max<qreal>(4, std::round(metrics.height() * 0.3));
	const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1.0;
	const qint64 composedAt = WatchTraces::nowNs();
	const auto newestNow = traces_ ? traces_->newestNs() : 0;
	edgeNs_ = newestNow && glides() ? edge_->at(newestNow, composedAt) : 0;
	const qint64 right = rightNs();
	const auto span = spanNs();
	const qint64 left = right - span;
	const auto anchor = traces_ ? traces_->anchor() : WatchTimestamp{};
	// This PC's clock: the anchor's UTC plus the steady clock's difference,
	// kept in fractions of a millisecond so short spans place ticks exactly.
	const auto utcOf = [&anchor](qint64 ns) { return double(anchor.utcMs) + double(ns - anchor.monotonicNs) / double(msNs); };
	const QStringList plotted = traces_ ? traces_->plotted() : QStringList{};
	// Numbers share the value axis; a bool or an enum has a lane.
	QStringList numbers, lanes;
	for (const auto& path : plotted)
		(traces_->categorical(path) ? lanes : numbers) << path;

	// The rows first: the time labels under the plot, and the lanes under the
	// numbers - a row each, at most 40 % of the height (all of it when there
	// are no numbers).
	const qreal labelsHeight = metrics.height() * 2 + pad + bottomInset_;
	const qreal top = pad, bottom = std::max<qreal>(top + 1, height() - labelsHeight);
	const qreal laneShare = numbers.isEmpty() ? 1.0 : 0.4;
	const qreal laneH = lanes.isEmpty() ? 0
	                                    : std::max<qreal>(6, std::min(laneHeight_, (bottom - top) * laneShare / lanes.size()));
	const qreal lanesTop = bottom - laneH * lanes.size();
	// Stacked: a lane of at least 40 px for every number, else one axis.
	const bool fits = !numbers.isEmpty() && (lanesTop - top) / numbers.size() >= 40;
	const bool stackedNow = fits && stacked();

	// The values of paths in view, drawn as k x value + b, into range: five
	// per cent above and below them (a flat line gets a band around it),
	// wider at once, narrower once it has been so for two seconds, or held -
	// never while a button is held or a run of wheel steps goes on, so the
	// curves do not jump under the pointer; at once when it ends.
	const bool holdsRange = gestureHolds();
	const auto fit = [&](const QStringList& paths, Range& range, qint64& narrowSince) {
		Range wanted;
		bool any = false;
		for (const auto& path : paths) {
			const auto* readings = traces_->readings(path);
			if (!readings || readings->empty())
				continue;
			auto from = std::lower_bound(readings->begin(), readings->end(), left,
			                             [](const TraceReading& r, qint64 at) { return r.ns < at; });
			if (from != readings->begin())
				--from;
			for (auto it = from; it != readings->end() && it->ns <= right; ++it) {
				if (std::isnan(it->value))
					continue;
				const double v = std::clamp(traces_->multiplier(path) * it->value + traces_->offset(path), -valueLimit, valueLimit);
				wanted.low = any ? std::min(wanted.low, v) : v;
				wanted.high = any ? std::max(wanted.high, v) : v;
				any = true;
			}
		}
		if (!any)
			return;
		if (wanted.high - wanted.low <= std::abs(wanted.high) * 1e-12) {
			const double half = wanted.high == 0 ? 1 : std::abs(wanted.high) * 0.01;
			wanted.low -= half;
			wanted.high += half;
		} else {
			const double margin = (wanted.high - wanted.low) * 0.05;
			wanted.low -= margin;
			wanted.high += margin;
		}
		const auto now = WatchTraces::nowNs();
		if (!range.valid()) {
			range = wanted;
		} else if (wanted.low < range.low || wanted.high > range.high) {
			range = {std::min(range.low, wanted.low), std::max(range.high, wanted.high)};
			narrowSince = 0;
		} else if (holdsRange) {
			narrowSince = 0;
		} else if (wanted.high - wanted.low < (range.high - range.low) * 0.8) {
			if (!narrowSince)
				narrowSince = now;
			if (now - narrowSince >= 2'000'000'000 || !following_) {
				range = wanted;
				narrowSince = 0;
			}
		} else {
			narrowSince = 0;
		}
	};
	QStringList valueLabels;
	QVector<double> valueTicks;
	std::vector<NumberLane> numberLanes;
	Range values{0, 1};
	if (stackedNow) {
		// A lane a number, each fitted to it alone, with two or three labels
		// that stand whole inside it.
		const qreal each = (lanesTop - top) / numbers.size();
		const qreal inset = std::ceil(metrics.height() / 2) + 1;
		for (int i = 0; i < numbers.size(); ++i) {
			NumberLane lane;
			lane.path = numbers[i];
			lane.rect = QRectF(0, top + i * each, 0, each);
			lane.valueRect = QRectF(0, lane.rect.top() + inset, 0, std::max<qreal>(1, each - 2 * inset));
			fit({lane.path}, laneRange_[lane.path], laneNarrowSince_[lane.path]);
			const auto manual = laneManual_.value(lane.path), fitted = laneRange_.value(lane.path);
			lane.shown = manual.valid() ? manual : fitted.valid() ? fitted : Range{0, 1};
			const double step = niceStep((lane.shown.high - lane.shown.low) /
			                             std::max<qreal>(1, lane.valueRect.height() / (metrics.height() * 1.5)));
			qreal lastY = std::numeric_limits<qreal>::max();
			for (double v = std::ceil(lane.shown.low / step) * step; v <= lane.shown.high + step * 1e-9; v += step) {
				const qreal y = lane.valueRect.bottom() -
				                (v - lane.shown.low) / (lane.shown.high - lane.shown.low) * lane.valueRect.height();
				lane.ticks.push_back(v);
				// A label too close to the one below it is left out.
				const bool apart = lastY - y >= metrics.height();
				lane.labels.push_back(apart ? valueText(v, step) : QString());
				if (apart) {
					lastY = y;
					valueLabels << lane.labels.back();
				}
				if (lane.ticks.size() > 50)
					break;
			}
			numberLanes.push_back(std::move(lane));
		}
	} else {
		// The value range of the numbers in view - only the focused curve's
		// while one is focused.
		fit(numbers.contains(focusedPath_) ? QStringList{focusedPath_} : numbers, range_, narrowSinceNs_);
		values = !valueAuto_ && manual_.valid() ? manual_ : range_.valid() ? range_ : Range{0, 1};
		shown_ = values;
		const double rows = std::max<qreal>(1, (lanesTop - top) / 40.0);
		const double valueStep = niceStep((values.high - values.low) / rows);
		for (double v = std::ceil(values.low / valueStep) * valueStep; v <= values.high + valueStep * 1e-9; v += valueStep) {
			valueTicks.push_back(v);
			valueLabels.push_back(valueText(v, valueStep));
			if (valueTicks.size() > 200)
				break;
		}
	}
	// At least a usual label's width, so the plot does not move sideways
	// whenever the range gains a digit. While a button is held the column
	// keeps its width from the press, so the plot never slides under the
	// pointer; a wider label is cut at the item's edge until the release.
	qreal labelWidth = metrics.horizontalAdvance(QStringLiteral("-000.00"));
	for (const auto& text : std::as_const(valueLabels))
		labelWidth = std::max(labelWidth, metrics.horizontalAdvance(text));
	qreal areaLeft = std::ceil(labelWidth + pad * 2), areaRight = std::max<qreal>(labelWidth + pad * 3, width() - pad);
	if (columnFrozen_ && frozenLeft_ > 0) {
		areaLeft = frozenLeft_;
		areaRight = std::max<qreal>(areaLeft + pad, width() - pad);
	}
	const QRectF area(QPointF(areaLeft, top), QPointF(areaRight, bottom));
	const auto xOf = [&](qint64 ns) { return area.left() + (double(ns - left) / double(span)) * area.width(); };
	// The numbers' part of the area, above the lanes.
	const QRectF numbersArea(area.topLeft(), QPointF(area.right(), lanesTop));
	for (auto& lane : numberLanes) {
		lane.rect = QRectF(area.left(), lane.rect.top(), area.width(), lane.rect.height());
		lane.valueRect = QRectF(area.left(), lane.valueRect.top(), area.width(), lane.valueRect.height());
	}
	// Where a value is drawn: on the shared axis, or - set per number while
	// stacked - in its lane.
	QRectF yArea = numbersArea;
	Range yRange = values;
	const auto yOf = [&](double v) {
		return yArea.bottom() - (v - yRange.low) / (yRange.high - yRange.low) * yArea.height();
	};
	const auto inLaneOf = [&](const QString& path) -> NumberLane* {
		for (auto& lane : numberLanes)
			if (lane.path == path) {
				yArea = lane.valueRect;
				yRange = lane.shown;
				return &lane;
			}
		return nullptr;
	};

	painter->setRenderHint(QPainter::Antialiasing, true);
	painter->setFont(font_);
	// The grid and the value axis.
	QPen grid(gridColor_, 1);
	grid.setCosmetic(true);
	painter->setPen(grid);
	painter->drawRect(area);
	for (int i = 0; i < valueTicks.size() && !numbers.isEmpty(); ++i) {
		const qreal y = std::round(yOf(valueTicks[i])) + 0.5;
		painter->setPen(grid);
		painter->drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
		painter->setPen(labelColor_);
		painter->drawText(QRectF(0, y - metrics.height() / 2, area.left() - pad, metrics.height()),
		                  Qt::AlignRight | Qt::AlignVCenter, valueLabels[i]);
	}
	for (std::size_t i = 0; i < numberLanes.size(); ++i) {
		auto& lane = numberLanes[i];
		inLaneOf(lane.path);
		const QColor color = curveColor(lane.path);
		if (lane.path == focusedPath_) {
			QColor tint = color;
			tint.setAlphaF(0.08);
			painter->fillRect(lane.rect, tint);
		}
		if (i > 0) {
			painter->setPen(grid);
			const qreal y = std::round(lane.rect.top()) + 0.5;
			painter->drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
		}
		QPen tick(gridColor_, 1, Qt::DotLine);
		tick.setCosmetic(true);
		for (int t = 0; t < lane.ticks.size(); ++t) {
			const qreal y = std::round(yOf(lane.ticks[t])) + 0.5;
			painter->setPen(tick);
			painter->drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
			if (lane.labels[t].isEmpty())
				continue;
			painter->setPen(labelColor_);
			painter->drawText(QRectF(0, y - metrics.height() / 2, area.left() - pad, metrics.height()),
			                  Qt::AlignRight | Qt::AlignVCenter, lane.labels[t]);
		}
		// Its colour, a bar between the labels and the plot.
		painter->fillRect(QRectF(area.left() - 3, lane.rect.top() + 2, 2, std::max<qreal>(1, lane.rect.height() - 4)), color);
	}
	yArea = numbersArea;
	yRange = values;

	// Time of day: ticks on whole clock times, labels far enough apart.
	const double pxPerMs = area.width() / (double(span) / msNs);
	qint64 timeStep = timeSteps.back();
	for (const auto step : timeSteps)
		if (step * pxPerMs >= (step < 1000 ? 100.0 : 85.0)) {
			timeStep = step;
			break;
		}
	QStringList timeLabels;
	QVariantList timeLabelRects, dayLabels;
	// A label under its tick, drawn only whole: one the edge would cut reads
	// as another time ("14:14:4"). Its grid line stays either way.
	const auto timeLabel = [&](qreal x, const QString& text, const QString& widest) {
		const qreal w = metrics.horizontalAdvance(widest) + pad;
		if (x - w / 2 < 0 || x + w / 2 > width())
			return false;
		const QRectF box(x - w / 2, area.bottom() + pad / 2, w, metrics.height() * 2);
		timeLabels.push_back(text);
		timeLabelRects.push_back(box);
		painter->setPen(labelColor_);
		painter->drawText(box, Qt::AlignHCenter | Qt::AlignTop, text);
		return true;
	};
	// From the start: the first reading of this run, or a recording's start -
	// the anchor, so a reading has one time from start in every view, across
	// any stop, in the CSV as on the axis.
	const qint64 originNs = anchor.monotonicNs;
	originUtcMs_ = anchor.monotonicNs ? qreal(anchor.utcMs) : 0;
	int ticks = 0;
	if (anchor.monotonicNs && fromStart_) {
		const double leftMs = double(left - originNs) / double(msNs), rightMs = double(right - originNs) / double(msNs);
		for (qint64 at = qint64(std::ceil(leftMs / double(timeStep))) * timeStep; double(at) <= rightMs; at += timeStep) {
			const qreal x = std::round(area.left() + (double(at) - leftMs) * pxPerMs) + 0.5;
			painter->setPen(grid);
			painter->drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
			const auto text = elapsedText(at, timeStep);
			timeLabel(x, text, text);
			if (++ticks > 400)
				break;
		}
	} else if (anchor.monotonicNs) {
		const double leftMs = utcOf(left);
		qint64 previousDay = std::numeric_limits<qint64>::min();
		qint64 previousAt = 0;
		qreal written = 0; // where the label before ends
		wallTimes(leftMs, utcOf(right), timeStep, [&](qint64 at, qint64 local) {
			const qreal x = std::round(area.left() + (double(at) - leftMs) * pxPerMs) + 0.5;
			painter->setPen(grid);
			painter->drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
			const qint64 day = local >= 0 ? local / dayMs : (local - dayMs + 1) / dayMs;
			const auto dayText = [&](const QString& form) { return QLocale().toString(QDate(1970, 1, 1).addDays(day), form); };
			// Steps of days: the day alone, with its year where they are weeks.
			auto text = timeStep < dayMs ? clockText(local, timeStep)
			                             : dayText(timeStep < 28 * dayMs ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
			// Past midnight, the day under the time; dated_, under the first one too.
			const bool first = previousDay == std::numeric_limits<qint64>::min();
			const bool under = timeStep < dayMs && day != previousDay && (dated_ || !first);
			if (under)
				text += QLatin1Char('\n') + dayText(QStringLiteral("d MMM"));
			const auto time = text.section(QLatin1Char('\n'), 0, 0), named = text.section(QLatin1Char('\n'), -1);
			const bool wide = dated_ && metrics.horizontalAdvance(named) > metrics.horizontalAdvance(time);
			// Where an hour is there twice two marks may be closer than a step, and there is no room for the second time.
			const bool closer = previousAt && at - previousAt < timeStep && x - (metrics.horizontalAdvance(wide ? named : time) + pad) / 2 < written;
			const bool stands = !closer && timeLabel(x, text, wide ? named : time);
			previousAt = at;
			if (stands)
				written = timeLabelRects.back().toRectF().right();
			if (stands && dated_ && (under || timeStep >= dayMs)) {
				// Where the day itself stands: under the time, or alone.
				auto box = timeLabelRects.back().toRectF();
				if (under)
					box.moveTop(box.top() + metrics.height());
				box.setHeight(metrics.height());
				const auto date = QDate(1970, 1, 1).addDays(day);
				dayLabels.push_back(QVariantMap{{QStringLiteral("rect"), box}, {QStringLiteral("text"), named},
				                                {QStringLiteral("utcMs"), double(date.startOfDay().toMSecsSinceEpoch())},
				                                {QStringLiteral("untilUtcMs"), double(date.addDays(1).startOfDay().toMSecsSinceEpoch())}});
			}
			// One that the edge cut has said nothing: the next one says the day.
			if (stands || !dated_)
				previousDay = day;
			return ++ticks <= 400;
		});
	}

	// The lines: raw while two readings or fewer fall on each device pixel,
	// else each pixel's first, lowest, highest and last.
	// Where the Watchlist was stopped or the device gone: a band under the
	// curves, captioned with what and when where the words fit (LP-1g).
	int gaps = 0, ends = 0;
	narrowGaps_.clear();
	drawnGapWords_.clear();
	if (traces_) {
		painter->save();
		painter->setClipRect(area);
		for (const auto& pause : traces_->pauses()) {
			// A pause still on runs to now: time after now, panned into, is
			// blank on the grid, no band.
			const qint64 to = pause.toNs ? pause.toNs : std::max(pause.fromNs, std::min(right, WatchTraces::nowNs()));
			if (to <= left || pause.fromNs >= right)
				continue;
			const qreal x0 = xOf(std::max(pause.fromNs, left)), x1 = xOf(std::min(to, right));
			if (gapLineColor_.alpha() > 0) {
				drawHole(*painter, metrics, area,
				         {x0, x1, utcOf(pause.fromNs), utcOf(to),
				          pause.reason == WatchTraces::PauseReason::NotRecorded    ? tr("Not recorded")
				          : pause.reason == WatchTraces::PauseReason::Disconnected ? tr("Disconnected")
				                                                                   : tr("Watchlist stopped"),
				          pause.why, pause.wrong});
				++gaps;
				continue;
			}
			if (x1 - x0 < 1)
				continue;
			const QRectF band(x0, area.top(), x1 - x0, area.height());
			painter->fillRect(band, gapColor_);
			++gaps;
			const auto at = QDateTime::fromMSecsSinceEpoch(qint64(utcOf(pause.fromNs))).toString(QStringLiteral("HH:mm:ss"));
			// Between two runs of a recording (TR-4): the hours nothing was
			// recorded, the second shown when both ends fall in one minute.
			const auto span = [&] {
				const auto from = QDateTime::fromMSecsSinceEpoch(qint64(utcOf(pause.fromNs)));
				const auto till = QDateTime::fromMSecsSinceEpoch(qint64(utcOf(to)));
				// A day and more: the time of day alone would say a part of it.
				if (from.msecsTo(till) >= dayMs) {
					const auto dated = [](const QDateTime& at) { return QLocale().toString(at, QStringLiteral("d MMM HH:mm")); };
					return tr("No recording %1 to %2").arg(dated(from), dated(till));
				}
				const auto form = from.toString(QStringLiteral("HH:mm")) == till.toString(QStringLiteral("HH:mm"))
				                      ? QStringLiteral("HH:mm:ss") : QStringLiteral("HH:mm");
				return tr("No recording %1\u2013%2").arg(from.toString(form), till.toString(form));
			};
			const auto why = pause.reason == WatchTraces::PauseReason::NotRecorded    ? span()
			                 : pause.reason == WatchTraces::PauseReason::Disconnected ? tr("Disconnected %1").arg(at)
			                                                                          : tr("Watchlist stopped %1").arg(at);
			// One curve over two devices is no curve of either.
			const auto words = pause.next == SameDevice::No        ? tr("%1, then another device").arg(why)
			                   : pause.next == SameDevice::NotSaid ? tr("%1, then perhaps another device").arg(why)
			                                                       : why;
			drawnGapWords_.push_back({x0, x1, words});
			if (metrics.horizontalAdvance(words) + 2 * pad <= band.width()) {
				painter->setPen(labelColor_);
				painter->setFont(font_);
				painter->drawText(QPointF(x0 + pad, area.top() + pad + metrics.ascent()), words);
			} else {
				narrowGaps_.push_back({x0, x1, words});
			}
		}
		painter->restore();
	}
	// What bounds a number (VL-3), under the curves and over the gaps' bands:
	// data wins where a reading runs along its limit.
	QVariantList limitsDrawn;
	bool limitsKnown = false;
	const auto drawLimits = [&](const QString& path, const QRectF& clip) {
		const auto bounds = traces_->bounds(path);
		limitsKnown = limitsKnown || !bounds.isEmpty();
		struct Line {
			qreal y;
			bool above, own;
			QStringList names, numbers;
		};
		QVector<Line> lines;
		const double k = traces_->multiplier(path), b = traces_->offset(path);
		for (const auto& bound : bounds) {
			const double v = k * bound.value + b;
			if (!std::isfinite(v) || std::abs(v) > valueLimit)
				continue;
			const qreal y = std::round(yOf(v)) + 0.5;
			if (!(y >= clip.top() && y <= clip.bottom()))
				continue;
			// Its words stand outside what it bounds; a negative multiplier
			// turns the curve over, and its bounds with it.
			const bool above = bound.upper == (k >= 0);
			const auto same = std::find_if(lines.begin(), lines.end(),
			                               [&](const Line& line) { return line.y == y && line.above == above; });
			if (same == lines.end()) {
				lines.push_back({y, above, bound.own, {bound.name}, {bound.number}});
			} else {
				same->own = same->own && bound.own;
				same->names << bound.name;
				same->numbers << bound.number;
			}
		}
		std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& c) { return a.y < c.y; });
		painter->save();
		painter->setClipRect(clip);
		// 1.5 px: the device's 6 on and 4 off, the user's 2 and 3, so whose a
		// line is shows before its words are read. A pattern counts in the
		// pen's widths.
		QPen devices(labelColor_, 1.5, Qt::CustomDashLine), users = devices;
		devices.setDashPattern({6 / 1.5, 4 / 1.5});
		users.setDashPattern({2 / 1.5, 3 / 1.5});
		devices.setCapStyle(Qt::FlatCap);
		users.setCapStyle(Qt::FlatCap);
		QVector<QRectF> placed;
		for (const auto& line : std::as_const(lines)) {
			painter->setPen(line.own ? users : devices);
			painter->drawLine(QPointF(clip.left(), line.y), QPointF(clip.right(), line.y));
			// "max · high limit 300 V" where both stand on one number.
			const bool oneNumber = line.numbers.count(line.numbers.first()) == line.numbers.size();
			QStringList each;
			for (int i = 0; i < line.names.size(); ++i)
				each << tr("%1 %2").arg(line.names[i], line.numbers[i]);
			const auto words = oneNumber ? tr("%1 %2").arg(line.names.join(QStringLiteral(" \u00b7 ")), line.numbers.first())
			                             : each.join(QStringLiteral(" \u00b7 "));
			const qreal w = std::ceil(metrics.horizontalAdvance(words)), h = metrics.height();
			const auto beside = [&](bool above) { return QRectF(clip.right() - pad - w, above ? line.y - h - 1 : line.y + 1, w, h); };
			const auto inside = [&](const QRectF& box) { return box.top() >= clip.top() && box.bottom() <= clip.bottom(); };
			// Past every line near it on that side: none strikes the words out.
			const auto clear = [&](bool above) {
				QRectF box = beside(above);
				for (bool moved = true; moved;) {
					moved = false;
					for (const auto& other : std::as_const(lines))
						if (other.y > box.top() && other.y < box.bottom()) {
							if (above)
								box.moveBottom(other.y - 1);
							else
								box.moveTop(other.y + 1);
							moved = true;
						}
				}
				return box;
			};
			QRectF box = clear(line.above);
			if (!inside(box))
				box = clear(!line.above);
			// Beside another line's words, never over them; where there is no
			// room the line stays and the chip's tooltip names it.
			for (const auto& other : std::as_const(placed))
				if (box.intersects(other))
					box.moveRight(other.left() - 2 * pad);
			if (inside(box) && box.left() >= clip.left() + pad) {
				placed.push_back(box);
				painter->setPen(labelColor_);
				painter->drawText(box, Qt::AlignRight | Qt::AlignVCenter, words);
			} else {
				box = {};
			}
			limitsDrawn << QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("words"), words},
			                           {QStringLiteral("own"), line.own}, {QStringLiteral("y"), line.y}, {QStringLiteral("label"), box}};
		}
		painter->restore();
	};
	if (!traces_ || !traces_->showLimits()) {
		// Hidden by the user.
	} else if (!numberLanes.empty()) {
		for (const auto& lane : numberLanes) {
			inLaneOf(lane.path);
			drawLimits(lane.path, lane.rect);
		}
		yArea = numbersArea;
		yRange = values;
	} else if (const auto path = boundedNumber(); !path.isEmpty()) {
		drawLimits(path, numbersArea);
	}
	int points = 0, raw = 0, curves = 0, dots = 0;
	const double pixels = area.width() * ratio;
	// The curves as data (PL-2): stroked by the GPU layer, or by paintCurves()
	// where the scene graph has no GPU.
	TraceCurveList curveList;
	QRectF curveClip = numbersArea;
	for (const auto& path : std::as_const(numbers)) {
		const auto* readings = traces_->readings(path);
		if (!readings || readings->empty())
			continue;
		if (const auto* lane = inLaneOf(path))
			curveClip = lane->rect;
		auto from = std::lower_bound(readings->begin(), readings->end(), left,
		                             [](const TraceReading& r, qint64 at) { return r.ns < at; });
		if (from != readings->begin())
			--from;
		auto to = std::upper_bound(from, readings->end(), right, [](qint64 at, const TraceReading& r) { return at < r.ns; });
		if (to != readings->end())
			++to;
		const auto count = std::distance(from, to);
		if (count <= 0)
			continue;
		const QColor color = curveColor(path);
		// Drawn as k x value + b; the readings stay as they were read.
		const double k = traces_->multiplier(path), b = traces_->offset(path);
		const auto drawn = [k, b](double v) { return std::clamp(k * v + b, -valueLimit, valueLimit); };
		// The focused curve stands out.
		TraceCurve curve;
		curve.color = color;
		curve.width = path == focusedPath_ ? 2.6 : 1.8;
		curve.clip = curveClip;
		curve.dotRing = dotRingColor_;
		const bool step = traces_->categorical(path);
		++curves;
		QVector<QPointF> line;
		const auto flush = [&] {
			// A lone reading stays a run of one: a dot, so it is seen.
			if (!line.isEmpty())
				curve.lines.push_back(line);
			points += int(line.size());
			line.clear();
		};
		// Whether nothing was read between two readings that follow each other here,
		// `usual` being the step before them. Of a long run not every reading is here:
		// over such a time two that are a piece of it apart had others between them, and
		// how often it was read is known from their number. Where they stand further apart
		// than a piece none was left out, and the step before them is the true one.
		const auto thinned = traces_->thinned(path);
		const auto timeOf = [&](qint64 ns) -> const WatchTraces::Thinned* {
			const auto at = std::lower_bound(thinned.begin(), thinned.end(), ns, [](const auto& time, qint64 when) { return time.throughNs < when; });
			return at != thinned.end() && at->fromNs <= ns && at->pieceNs > 0 ? &*at : nullptr;
		};
		const auto paused = [&](qint64 previous, qint64 usual, qint64 ns) {
			if (ns - previous <= pauseNs)
				return false;
			const auto *before = timeOf(previous), *now = timeOf(ns);
			if (before && usual <= before->pieceNs)
				usual = (before->throughNs - before->fromNs) / std::max<qint64>(1, before->readings);
			return ns - previous > std::max({10 * usual, before ? before->pieceNs : 0, now ? now->pieceNs : 0});
		};
		// Per pixel above twice the width, raw again below one and a half
		// times it, so a following line does not flicker at the boundary.
		bool& perPixel = aggregated_[path];
		perPixel = perPixel ? double(count) > 1.5 * pixels : double(count) > 2.0 * pixels;
		if (!perPixel) {
			++raw;
			qint64 previous = 0, gapAt = 0;
			for (auto it = from; it != to; ++it) {
				if (std::isnan(it->value)) {
					flush();
					previous = 0;
					continue;
				}
				if (previous && paused(previous, gapAt, it->ns))
					flush();
				const QPointF at(xOf(it->ns), yOf(drawn(it->value)));
				if (step && !line.isEmpty())
					line.push_back(QPointF(at.x(), line.back().y()));
				line.push_back(at);
				gapAt = previous ? it->ns - previous : 0;
				previous = it->ns;
			}
			flush();
			// Measurement points: a 5 px dot ringed in the background at each
			// reading, never closer than 6 px to the last one - a dot the
			// line's own width would vanish into it.
			if (traces_->pointsShown(path)) {
				qreal lastX = -1e9;
				for (auto it = from; it != to; ++it) {
					if (std::isnan(it->value) || it->ns < left || it->ns > right)
						continue;
					const qreal x = xOf(it->ns);
					if (x - lastX < 6)
						continue;
					curve.dots.push_back(QPointF(x, yOf(drawn(it->value))));
					lastX = x;
					++dots;
				}
			}
		} else {
			// Per pixel column: from its lowest to its highest reading, joined
			// to the last of the column before - a bar the pen's width, filled.
			// It covers what a line through each column's first, lowest,
			// highest and last covers, at a small part of the cost: stroking
			// such a line, thousands of columns long, took a second a curve.
			const int columns = std::max(1, int(std::ceil(area.width() * ratio)));
			const qreal thick = curve.width;
			int column = -1;
			qint64 previous = 0, gapAt = 0;
			double low = 0, high = 0, last = 0;
			std::optional<qreal> joined; // the column before's last, none after a break
			QVector<QRectF> bars;
			const auto emitColumn = [&] {
				if (column < 0)
					return;
				const qreal x = area.left() + (column + 0.5) / ratio;
				qreal top = yOf(drawn(high)), bottom = yOf(drawn(low));
				if (top > bottom)
					std::swap(top, bottom);
				if (joined) {
					top = std::min(top, *joined);
					bottom = std::max(bottom, *joined);
				}
				bars.push_back(QRectF(x - thick / 2, top - thick / 2, thick, bottom - top + thick));
				joined = yOf(drawn(last));
				points += 4;
			};
			const auto flushBars = [&] {
				curve.bars += bars;
				bars.clear();
				joined.reset();
			};
			// Columns without a reading between two with one: a curve denser than the pixels as a
			// whole may be sparse in a part of it. The line goes through them, but for a pause.
			const auto bridge = [&](int from, int to, qreal y) {
				const qreal begin = *joined;
				for (int at = from + 1; at < to; ++at) {
					const qreal next = step ? begin : begin + (y - begin) * (at - from) / (to - from);
					bars.push_back(QRectF(area.left() + (at + 0.5) / ratio - thick / 2, std::min(*joined, next) - thick / 2, thick,
					                      std::abs(next - *joined) + thick));
					joined = next;
				}
			};
			for (auto it = from; it != to; ++it) {
				if (std::isnan(it->value)) {
					emitColumn();
					column = -1;
					previous = 0;
					flushBars();
					continue;
				}
				// Readings beyond either edge belong to no pixel in view.
				if (it->ns < left || it->ns > right)
					continue;
				const int at = std::clamp(int((xOf(it->ns) - area.left()) * ratio), 0, columns - 1);
				if (at != column) {
					emitColumn();
					if (column >= 0 && at > column + 1) {
						if (paused(previous, gapAt, it->ns))
							flushBars();
						else
							bridge(column, at, yOf(drawn(it->value)));
					}
					column = at;
					low = high = last = it->value;
				} else {
					low = std::min(low, it->value);
					high = std::max(high, it->value);
					last = it->value;
				}
				gapAt = previous ? it->ns - previous : 0;
				previous = it->ns;
			}
			emitColumn();
			flushBars();
		}
		// A value no longer watched ends in an open circle at its last reading.
		if (!traces_->watched(path)) {
			auto last = to;
			while (last != from) {
				--last;
				if (!std::isnan(last->value))
					break;
			}
			if (last != to && !std::isnan(last->value) && last->ns >= left && last->ns <= right) {
				curve.end = QPointF(xOf(last->ns), yOf(drawn(last->value)));
				++ends;
			}
		}
		curveList.push_back(std::move(curve));
	}
	curveList_ = std::make_shared<const TraceCurveList>(std::move(curveList));
	// Above the curves (PL-2): the lanes, the reference and the cursor, the
	// box - a layer of its own, with the state it draws in recorded again.
	painter = &over_;
	painter->setRenderHint(QPainter::Antialiasing, true);
	painter->setFont(font_);
	painter->save();
	painter->setClipRect(area);
	QStringList named;
	for (const auto& lane : numberLanes)
		named << lane.path;
	for (int lane = 0; lane < lanes.size(); ++lane)
		named << lanes[lane];
	const auto laneName = laneNames(named);
	// A lane's name in text ink beside a short line in its curve's colour:
	// the swatch carries identity, the words stay readable on any hue (NT-1).
	const qreal swatch = std::round(metrics.averageCharWidth() * 1.5);
	for (auto& lane : numberLanes) {
		// "Voltage (V)": the lane's unit, dropped while it is drawn with a
		// multiplier or an offset, which its chip says (VL-3f P1).
		const auto unit = traces_->unit(lane.path);
		const auto leaf = unit.isEmpty() || traces_->multiplier(lane.path) != 1 || traces_->offset(lane.path) != 0
		                      ? laneName.value(lane.path)
		                      : QStringLiteral("%1 (%2)").arg(laneName.value(lane.path), unit);
		const qreal w = std::min(swatch + pad + metrics.horizontalAdvance(leaf) + pad * 2, area.width() / 2);
		lane.nameRect = QRectF(area.left() + 2, lane.rect.top() + 2, w, metrics.height());
		QColor fill = chipColor_;
		fill.setAlphaF(0.85);
		painter->fillRect(lane.nameRect, fill);
		const qreal mid = std::round(lane.nameRect.center().y());
		QPen mark(curveColor(lane.path), 2);
		mark.setCapStyle(Qt::FlatCap);
		painter->setPen(mark);
		painter->drawLine(QPointF(lane.nameRect.left() + pad, mid), QPointF(lane.nameRect.left() + pad + swatch, mid));
		painter->setPen(laneTextColor_);
		painter->drawText(lane.nameRect.adjusted(pad + swatch + pad, 0, -pad, 0), Qt::AlignLeft | Qt::AlignVCenter,
		                  metrics.elidedText(leaf, Qt::ElideMiddle, std::max<qreal>(0, w - swatch - pad * 3)));
	}
	QStringList laneLabels, laneStates;
	const qreal inset = std::max<qreal>(2, std::round(laneH * 0.15));
	for (int lane = 0; lane < lanes.size(); ++lane) {
		const auto& path = lanes[lane];
		const QRectF row(area.left(), lanesTop + lane * laneH, area.width(), laneH);
		QPen separator(gridColor_, 1);
		separator.setCosmetic(true);
		painter->setPen(separator);
		painter->drawLine(QPointF(row.left(), std::round(row.top()) + 0.5), QPointF(row.right(), std::round(row.top()) + 0.5));
		// Its name in the value labels' column.
		const auto leaf = laneName.value(path);
		laneLabels << leaf;
		painter->save();
		painter->setClipping(false);
		painter->setPen(labelColor_);
		painter->drawText(QRectF(0, row.top(), area.left() - pad, row.height()), Qt::AlignRight | Qt::AlignVCenter,
		                  metrics.elidedText(leaf, Qt::ElideMiddle, area.left() - pad));
		painter->restore();
		const auto* readings = traces_->readings(path);
		if (!readings || readings->empty())
			continue;
		++curves;
		++raw;
		const QColor color = curveColor(path);
		const bool flag = traces_->stateText(path, 1.0) == QStringLiteral("true");
		auto from = std::lower_bound(readings->begin(), readings->end(), left,
		                             [](const TraceReading& r, qint64 at) { return r.ns < at; });
		if (from != readings->begin())
			--from;
		const auto newest = traces_->newestNs();
		// Runs of one state: from a reading to the next, the last held to
		// the newest reading of any value.
		for (auto it = from; it != readings->end() && it->ns <= right; ) {
			if (std::isnan(it->value)) {
				++it;
				continue;
			}
			auto end = std::next(it);
			while (end != readings->end() && !std::isnan(end->value) && end->value == it->value)
				++end;
			const qint64 until = end == readings->end() ? newest : end->ns;
			const qreal x0 = std::max(area.left(), xOf(it->ns)), x1 = std::min(area.right(), xOf(until));
			if (x1 > area.left() && x0 < area.right()) {
				const QRectF band(x0, row.top() + inset, std::max<qreal>(1, x1 - x0), laneH - 2 * inset);
				if (flag) {
					if (it->value != 0) {
						painter->fillRect(band, color);
					} else {
						QPen low(color, 1);
						low.setCosmetic(true);
						painter->setPen(low);
						painter->drawLine(QPointF(band.left(), band.bottom() - 0.5), QPointF(band.right(), band.bottom() - 0.5));
					}
				} else {
					painter->fillRect(band, laneFillColor_);
					painter->fillRect(QRectF(band.left(), band.top(), band.width(), 2), color);
					painter->fillRect(QRectF(band.left(), band.top(), 1, band.height()), color);
					const auto name = traces_->stateText(path, it->value);
					if (band.width() >= 24 && laneH >= 12) {
						painter->setPen(laneTextColor_);
						painter->drawText(band.adjusted(4, 2, -2, 0), Qt::AlignLeft | Qt::AlignVCenter,
						                  metrics.elidedText(name, Qt::ElideRight, band.width() - 6));
						if (!laneStates.contains(name))
							laneStates << name;
					}
				}
			}
			it = end;
		}
	}

	// The reference, dashed, and the cursor with a dot on each number's
	// reading at or before it.
	const auto lineAt = [&](qint64 ns) { return std::round(xOf(ns)) + 0.5; };
	qreal cursorX = -1, referenceX = -1, endX = -1;
	if (referenceShown_ && endShown_) {
		const auto from = std::max(std::min(referenceNs_, endNs_), left), to = std::min(std::max(referenceNs_, endNs_), right);
		if (to > from) {
			QColor band = referenceColor_;
			band.setAlphaF(0.1);
			painter->fillRect(QRectF(QPointF(xOf(from), area.top()), QPointF(xOf(to), area.bottom())), band);
		}
		if (endNs_ >= left && endNs_ <= right) {
			endX = lineAt(endNs_);
			QPen dashed(referenceColor_, 1, Qt::DashLine);
			dashed.setCosmetic(true);
			painter->setPen(dashed);
			painter->drawLine(QPointF(endX, area.top()), QPointF(endX, area.bottom()));
		}
	}
	if (referenceShown_ && referenceNs_ >= left && referenceNs_ <= right) {
		referenceX = lineAt(referenceNs_);
		QPen dashed(referenceColor_, 1, Qt::DashLine);
		dashed.setCosmetic(true);
		painter->setPen(dashed);
		painter->drawLine(QPointF(referenceX, area.top()), QPointF(referenceX, area.bottom()));
	}
	if (cursorShown_ && cursorNs_ >= left && cursorNs_ <= right) {
		cursorX = lineAt(cursorNs_);
		QPen line(cursorColor_, 1);
		line.setCosmetic(true);
		painter->setPen(line);
		painter->drawLine(QPointF(cursorX, area.top()), QPointF(cursorX, area.bottom()));
		for (const auto& path : std::as_const(numbers)) {
			const auto* readings = traces_->readings(path);
			const auto* at = readings ? atOrBefore(*readings, cursorNs_) : nullptr;
			if (!at || std::isnan(at->value) || at->ns < left)
				continue;
			auto* lane = inLaneOf(path);
			const QColor color = curveColor(path);
			painter->setPen(QPen(dotRingColor_, 1));
			painter->setBrush(color);
			const double drawnAt = traces_->multiplier(path) * at->value + traces_->offset(path);
			const qreal y = yOf(std::clamp(drawnAt, -valueLimit, valueLimit));
			painter->drawEllipse(QPointF(xOf(at->ns), y), 3.5, 3.5);
			if (lane)
				lane->cursorY = y;
		}
		painter->setBrush(Qt::NoBrush);
	}
	painter->restore();

	bool changed = timeLabels != timeLabels_ || valueLabels != valueLabels_ || points != drawnPoints_ ||
	               raw != rawCurves_ || curves != drawnCurves_ || area != plotArea_ ||
	               laneLabels != laneLabels_ || laneStates != laneStates_ || timeLabelRects != timeLabelRects_ || dayLabels != dayLabels_;
	laneLabels_ = laneLabels;
	laneStates_ = laneStates;
	timeLabels_ = timeLabels;
	timeLabelRects_ = timeLabelRects;
	dayLabels_ = dayLabels;
	valueLabels_ = valueLabels;
	drawnPoints_ = points;
	rawCurves_ = raw;
	drawnCurves_ = curves;
	// The box being drawn (Ctrl and a drag): its frame, and its size in time
	// and values.
	QRectF boxCaption;
	QString boxWords;
	if (boxing_) {
		const QRectF box = QRectF(boxFrom_, boxTo_).normalized().intersected(area);
		painter->save();
		QColor fill = referenceColor_;
		fill.setAlphaF(0.12);
		painter->fillRect(box, fill);
		QPen frame(referenceColor_, 1, Qt::DashLine);
		frame.setCosmetic(true);
		painter->setPen(frame);
		painter->setBrush(Qt::NoBrush);
		painter->drawRect(box);
		const double seconds = double(span) / 1e9 * box.width() / std::max<qreal>(1, area.width());
		QString size = QString::number(seconds, 'f', seconds < 10 ? 3 : 1) + QStringLiteral(" s");
		const NumberLane* boxLane = nullptr;
		for (const auto& lane : numberLanes)
			if (boxFrom_.y() >= lane.rect.top() && boxFrom_.y() < lane.rect.bottom())
				boxLane = &lane;
		const Range sized = boxLane ? boxLane->shown : shown_;
		const qreal sizedHeight = boxLane ? boxLane->valueRect.height() : valuesArea_.height();
		const qreal boxHeight = boxLane ? box.intersected(boxLane->valueRect).height() : box.height();
		if ((boxLane || numberLanes.empty()) && !numbers.isEmpty() && boxHeight >= 8 && sized.valid() && sizedHeight > 0) {
			const auto tall = QString::number((sized.high - sized.low) * boxHeight / sizedHeight, 'g', 3);
			// Narrower than 8 px, the box zooms only the values.
			size = box.width() >= 8 ? size + QStringLiteral(" × ") + tall : tr("%1 tall").arg(tall);
		}
		// On a chip, as the cursor's time is: framed in the reference colour,
		// at the corner under the pointer - outside the box where it fits,
		// always inside the plot area - where the eye already is.
		painter->setFont(font_);
		const qreal w = metrics.horizontalAdvance(size) + pad, h = chipHeight_ > 0 ? chipHeight_ : metrics.height() + pad / 2;
		const QPointF corner(std::clamp(boxTo_.x(), area.left(), area.right()), std::clamp(boxTo_.y(), area.top(), area.bottom()));
		const bool rightward = boxTo_.x() >= boxFrom_.x(), downward = boxTo_.y() >= boxFrom_.y();
		const qreal gap = pad / 2;
		const qreal outX = rightward ? corner.x() + gap : corner.x() - gap - w, inX = rightward ? corner.x() - w : corner.x();
		const qreal outY = downward ? corner.y() + gap : corner.y() - gap - h, inY = downward ? corner.y() - h : corner.y();
		QPointF at(inX, inY);
		for (const QPointF place : {QPointF(outX, outY), QPointF(inX, outY), QPointF(outX, inY)})
			if (place.x() >= area.left() && place.x() + w <= area.right() && place.y() >= area.top() && place.y() + h <= area.bottom()) {
				at = place;
				break;
			}
		at = QPointF(std::clamp(at.x(), area.left(), std::max(area.left(), area.right() - w)),
		             std::clamp(at.y(), area.top(), std::max(area.top(), area.bottom() - h)));
		const QRectF chip(at, QSizeF(w, h));
		QPen edge(referenceColor_, 1);
		edge.setCosmetic(true);
		painter->setPen(edge);
		painter->setBrush(chipColor_);
		// Type.radius.
		painter->drawRoundedRect(chip.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
		painter->setPen(laneTextColor_);
		painter->drawText(chip, Qt::AlignCenter, size);
		painter->restore();
		boxCaption = chip;
		boxWords = size;
	}
	changed = changed || boxCaption != boxCaptionRect_ || boxWords != boxCaption_ || shownBefore.low != shown_.low ||
	          shownBefore.high != shown_.high;
	boxCaptionRect_ = boxCaption;
	boxCaption_ = boxWords;
	plotArea_ = area;
	hasNumbers_ = !numbers.isEmpty();
	const bool limitsChanged = limitsDrawn != limitLinesShown_ || limitsKnown != limitsKnown_;
	limitLinesShown_ = limitsDrawn;
	limitsKnown_ = limitsKnown;
	const bool dotsChanged = dots != drawnDots_ || gaps != drawnGaps_ || ends != drawnEnds_;
	drawnDots_ = dots;
	drawnGaps_ = gaps;
	drawnEnds_ = ends;
	valuesArea_ = numbersArea;
	rightUtcMs_ = qreal(utcOf(right));
	const auto newest = traces_ ? traces_->newestNs() : 0;
	const qreal behind = !following_ && newest > right ? qreal(newest - right) / 1e9 : 0;
	const bool behindChanged = !qFuzzyCompare(behind + 1, behindSeconds_ + 1);
	behindSeconds_ = behind;
	const bool linesMoved = !qFuzzyCompare(cursorX + 2, cursorX_ + 2) || !qFuzzyCompare(referenceX + 2, referenceX_ + 2) ||
	                        !qFuzzyCompare(endX + 2, endX_ + 2);
	cursorX_ = cursorX;
	referenceX_ = referenceX;
	endX_ = endX;
	// A path no longer plotted forgets how it was drawn.
	for (auto it = aggregated_.begin(); it != aggregated_.end();)
		it = plotted.contains(it.key()) ? std::next(it) : aggregated_.erase(it);
	for (auto it = laneRange_.begin(); it != laneRange_.end();)
		it = numbers.contains(it.key()) ? std::next(it) : laneRange_.erase(it);
	bool pruned = false;
	for (auto it = laneManual_.begin(); it != laneManual_.end();) {
		if (numbers.contains(it.key())) {
			++it;
		} else {
			it = laneManual_.erase(it);
			pruned = true;
		}
	}
	QVariantList lanesShown;
	for (const auto& lane : numberLanes) {
		QStringList labels;
		for (const auto& label : lane.labels)
			if (!label.isEmpty())
				labels << label;
		lanesShown << QVariantMap{{QStringLiteral("path"), lane.path}, {QStringLiteral("rect"), lane.rect},
		                          {QStringLiteral("valueRect"), lane.valueRect}, {QStringLiteral("nameRect"), lane.nameRect},
		                          {QStringLiteral("low"), lane.shown.low}, {QStringLiteral("high"), lane.shown.high},
		                          {QStringLiteral("labels"), labels}, {QStringLiteral("cursorY"), lane.cursorY},
		                          {QStringLiteral("manual"), laneManual_.contains(lane.path)}};
	}
	const bool lanesChanged = lanesShown != numberLanesShown_ || fits != stackFits_;
	// Stacked or not decides what Auto means: a view change.
	const bool layoutSwitched = numberLanes.empty() != numberLanes_.empty();
	numberLanes_ = std::move(numberLanes);
	numberLanesShown_ = lanesShown;
	stackFits_ = fits;
	if (layoutSwitched || pruned)
		QMetaObject::invokeMethod(this, &TraceView::viewChanged, Qt::QueuedConnection);
	if (changed || following_ || behindChanged || linesMoved || dotsChanged || lanesChanged || limitsChanged) {
		// The host's bindings cost more than the frame itself. While the edge
		// only glides they hear of it as often as of new readings, and of the
		// frame it comes to rest in - at once only where something the host
		// draws moves with the picture, or a button is held.
		const bool gliding = edgeNs_ && edge_->moving() && !linesMoved && gesture_ == Gesture::None;
		if (!gliding || composedAt - drawnAt_ >= 50 * msNs) {
			drawnAt_ = composedAt;
			QMetaObject::invokeMethod(this, &TraceView::drawn, Qt::QueuedConnection);
		}
	}
	// The layers take the new frame on the GUI thread; a compose in paint()
	// (the render thread, the GUI thread held) hands them over after the sync.
	if (QThread::currentThread() == thread()) {
		handLayers();
		// Short of the newest reading, the edge moves on without a new one.
		if (edgeNs_ && edge_->moving() && !frames_.isActive() && isVisible())
			frames_.start(std::max(1, frameMs() - int((WatchTraces::nowNs() - composedAt) / msNs)));
	} else {
		QMetaObject::invokeMethod(this, &TraceView::handLayers, Qt::QueuedConnection);
	}
}
// A hole with its edges and its words: the longest that fit it; pointed at, all of them.
void TraceView::drawHole(TraceFrame& painter, const QFontMetricsF& metrics, const QRectF& area, const Hole& hole)
{
	const qreal x0 = hole.x0, x1 = hole.x1;
	// However short it is, it is seen: three pixels at the least.
	const QRectF band(x1 - x0 < 3 ? (x0 + x1) / 2 - 1.5 : x0, area.top(), std::max<qreal>(3, x1 - x0), area.height());
	const auto edge = hole.wrong && gapWrongColor_.alpha() > 0 ? gapWrongColor_ : gapLineColor_;
	painter.fillRect(band, gapColor_);
	if (band.width() >= 6) {
		auto lines = gapLineColor_;
		lines.setAlphaF(0.32F * lines.alphaF());
		QPen hatch(lines, 1);
		hatch.setCosmetic(true);
		painter.setPen(hatch);
		for (qreal c = std::floor((band.left() - band.height()) / 8) * 8; c < band.right(); c += 8) {
			const qreal from = std::max(band.left(), c), till = std::min(band.right(), c + band.height());
			if (till > from)
				painter.drawLine(QPointF(from, band.bottom() - (from - c)), QPointF(till, band.bottom() - (till - c)));
		}
	}
	painter.fillRect(QRectF(band.left(), area.top(), 1, area.height()), edge);
	painter.fillRect(QRectF(band.right() - 1, area.top(), 1, area.height()), edge);
	// A tab on top: what is a hairline over days is found by it.
	painter.fillRect(QRectF(band.center().x() - std::max<qreal>(3, band.width() / 2), area.top(), std::max<qreal>(6, band.width()), 3), edge);

	const auto from = QDateTime::fromMSecsSinceEpoch(qint64(hole.fromUtcMs)), till = QDateTime::fromMSecsSinceEpoch(qint64(hole.toUtcMs));
	const auto seconds = qint64((hole.toUtcMs - hole.fromUtcMs + 500) / 1000), minutes = (seconds + 30) / 60, hours = (minutes + 30) / 60;
	const auto lasted = seconds < 60    ? tr("%1 s").arg(seconds)
	                    : minutes < 60  ? tr("%1 min").arg(minutes)
	                    : hours < 48    ? tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'))
	                    : hours % 24    ? tr("%1 days %2 h").arg(hours / 24).arg(hours % 24)
	                                    : tr("%1 days").arg(hours / 24);
	// The day of both ends where they are not of one day; the seconds where a minute says nothing.
	const bool oneDay = from.date() == till.date();
	const auto form = oneDay && from.secsTo(till) < 120 ? QStringLiteral("HH:mm:ss") : QStringLiteral("HH:mm");
	const auto when = [&](const QDateTime& at) { return oneDay ? at.toString(form) : QLocale().toString(at.date(), QStringLiteral("d MMM ")) + at.toString(form); };
	const auto times = (oneDay ? QStringLiteral("%1\u2013%2") : QStringLiteral("%1 \u2013 %2")).arg(when(from), when(till));
	const auto line = tr("%1 %2, %3").arg(hole.name, times, lasted), all = hole.why.isEmpty() ? line : tr("%1: %2").arg(line, hole.why);
	drawnGapWords_.push_back({band.left(), band.right(), all});
	narrowGaps_.push_back({band.left() - 3, band.right() + 3, all});

	const qreal pad = 6;
	const auto fits = [&](const QString& text) { return metrics.horizontalAdvance(text) + 2 * pad <= band.width(); };
	QStringList lines = fits(line)    ? QStringList{line}
	                    : fits(times) ? QStringList{hole.name, times, lasted}
	                    : fits(hole.name) ? QStringList{hole.name, lasted}
	                    : fits(lasted) ? QStringList{lasted}
	                                   : QStringList{};
	// Each part of the reason that fits: one of two sentences is worth more than none.
	if (const auto parts = hole.why.split(QStringLiteral("; "), Qt::SkipEmptyParts); !lines.isEmpty())
		for (const auto& part : parts)
			if (const auto words = part.left(1).toUpper() + part.mid(1); fits(words))
				lines << words;
	painter.setFont(font_);
	for (int i = 0; i < lines.size(); ++i) {
		const QPointF at(band.left() + pad, area.top() + pad + 3 + metrics.ascent() + i * metrics.height());
		// Words over the hatching are read on the band's own ground.
		painter.fillRect(QRectF(at.x() - 2, at.y() - metrics.ascent(), metrics.horizontalAdvance(lines[i]) + 4, metrics.height()), gapColor_);
		painter.setPen(labelColor_);
		painter.drawText(at, lines[i]);
	}
}

QString TraceView::gapWordsAt(qreal x) const
{
	for (const auto& gap : drawnGapWords_)
		if (x >= gap.x0 && x <= gap.x1)
			return gap.words;
	return {};
}

QString TraceView::gapCaptionAt(qreal x) const
{
	for (const auto& gap : narrowGaps_)
		if (x >= gap.x0 && x <= gap.x1)
			return gap.words;
	return {};
}
} // namespace telemetry::ux
