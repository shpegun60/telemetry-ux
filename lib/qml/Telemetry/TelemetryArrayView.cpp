/*
 * @file TelemetryArrayView.cpp
 * @brief Draws an array against its index: a line, or a bar for each number.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryArrayView.hpp"
#include "StepUnits.hpp"
#include <QtCore/QLocale>
#include <QtGui/QFontMetricsF>
#include <QtGui/QPainter>
#include <algorithm>
#include <cmath>
#include <limits>

namespace telemetry::ux {
namespace {

// The ticks from the first to the last by the step, as many as the axis has room
// for: it ends where the step no longer moves the tick (a step under the spacing
// of doubles at it) and after a few hundred, whatever the program's range.
template <class Each>
void eachTick(double tick, double last, double step, Each&& each)
{
	for (int count = 0; count < 512 && tick <= last; ++count) {
		each(tick);
		const double next = tick + step;
		if (!(next > tick))
			break;
		tick = next;
	}
}
// 1, 2 or 5 times a power of ten: at most that many steps over a span.
double niceStep(double span, int most)
{
	const double rough = span / std::max(1, most);
	const double power = std::pow(10.0, std::floor(std::log10(rough)));
	for (const double each : {1.0, 2.0, 5.0})
		if (each * power >= rough * (1 - 1e-9))
			return each * power;
	return 10 * power;
}

// A tick as its step needs it written: "0.25", "1200"; one minus sign
// everywhere, the typographic one.
QString tickText(double value, double step)
{
	const int decimals = std::clamp(int(std::ceil(-std::log10(step) - 1e-9)), 0, 9);
	auto text = QLocale::c().toString(std::abs(value) < step * 1e-6 ? 0.0 : value, 'f', decimals);
	text.remove(u',');
	return text.replace(u'-', QChar(0x2212));
}

QString numberText(double value)
{
	if (!std::isfinite(value))
		return QString(QChar(0x2013));
	auto text = value == std::round(value) && std::abs(value) < 1e9 ? QString::number(value, 'f', 0) : QString::number(value, 'g', 6);
	return text.replace(u'-', QChar(0x2212));
}
} // namespace

TelemetryArrayView::TelemetryArrayView(QQuickItem* parent) : QQuickPaintedItem(parent)
{
	setAntialiasing(true);
	const auto again = [this] { update(); };
	connect(this, &TelemetryArrayView::placesChanged, this, again);
	connect(this, &TelemetryArrayView::formChanged, this, again);
	connect(this, &TelemetryArrayView::styleChanged, this, again);
	connect(this, &TelemetryArrayView::cursorChanged, this, again);
	connect(this, &TelemetryArrayView::placesChanged, this, &TelemetryArrayView::sayCursor);
}

TelemetryArray* TelemetryArrayView::array() const
{
	return array_;
}

void TelemetryArrayView::setArray(TelemetryArray* array)
{
	if (array_ == array)
		return;
	if (array_)
		disconnect(array_, nullptr, this, nullptr);
	array_ = array;
	fitted_ = false;
	if (array) {
		connect(array, &TelemetryArray::valuesChanged, this, [this] {
			fit();
			sayCursor();
		});
		connect(array, &TelemetryArray::countChanged, this, [this] {
			fitted_ = false;
			if (cursor_ >= (array_ ? array_->count() : 0))
				setCursor(-1);
			update();
		});
		connect(array, &TelemetryArray::unitChanged, this, [this] {
			sayCursor();
			update();
		});
	}
	fit();
	sayCursor();
	Q_EMIT arrayChanged();
}

// The value axis round the numbers, on round ticks.
void TelemetryArrayView::fit()
{
	double low = std::numeric_limits<double>::infinity(), high = -low;
	if (array_)
		for (const double value : array_->values())
			if (std::isfinite(value)) {
				low = std::min(low, value);
				high = std::max(high, value);
			}
	if (low > high) {
		low = 0;
		high = 1;
	}
	// A bar is as long as its number: from zero.
	if (form_ == Bars) {
		low = std::min(low, 0.0);
		high = std::max(high, 0.0);
	}
	if (high - low <= std::max(std::abs(low), std::abs(high)) * 1e-9) {
		const double room = high == 0 ? 1 : std::abs(high) * 0.1;
		low -= form_ == Bars ? 0 : room;
		high += room;
	}
	const double step = niceStep(high - low, 5);
	low = std::floor(low / step + 1e-9) * step;
	high = std::ceil(high / step - 1e-9) * step;
	const bool wider = low < low_ || high > high_;
	small_ = !wider && high - low < (high_ - low_) * 0.6 ? small_ + 1 : 0;
	if (!fitted_ || small_ >= 10) {
		low_ = low;
		high_ = high;
		small_ = 0;
	} else if (wider) {
		low_ = std::min(low, low_);
		high_ = std::max(high, high_);
	}
	fitted_ = array_ && array_->count() > 0;
	if (from_.isValid())
		low_ = from_.toDouble();
	if (to_.isValid())
		high_ = to_.toDouble();
	if (!(high_ > low_))
		high_ = low_ + 1;
	update();
}

TelemetryArrayView::Scale TelemetryArrayView::scale() const
{
	const int count = array_ ? array_->count() : 0;
	const auto shown = step_units::shown(std::max(std::abs(first_), std::abs(first_ + step_ * std::max(0, count - 1))), stepUnit_);
	return {shown.times, shown.name};
}

QRectF TelemetryArrayView::area() const
{
	const QFontMetricsF metrics(font_);
	const double step = niceStep(high_ - low_, 5);
	double widest = 0;
	eachTick(std::ceil(low_ / step - 1e-9) * step, high_ + step * 1e-6, step,
	         [&](double tick) { widest = std::max(widest, metrics.horizontalAdvance(tickText(tick, step))); });
	if (array_)
		widest = std::max(widest, metrics.horizontalAdvance(array_->unit()));
	const double left = widest + 8, below = metrics.height() + 6, above = metrics.height() + 6;
	return {left, above, std::max(1.0, width() - left - 4), std::max(1.0, height() - above - below)};
}

double TelemetryArrayView::placeOf(const QRectF& plot, double index) const
{
	const int count = array_ ? array_->count() : 0;
	// A bar has its own width; a line runs from edge to edge.
	if (form_ == Bars)
		return plot.left() + plot.width() * (index + 0.5) / std::max(1, count);
	return plot.left() + (count > 1 ? plot.width() * index / (count - 1) : plot.width() / 2);
}

int TelemetryArrayView::indexAt(double x) const
{
	const int count = array_ ? array_->count() : 0;
	if (!count)
		return -1;
	const auto plot = area();
	const double share = (x - plot.left()) / plot.width();
	const double index = form_ == Bars ? std::floor(share * count) : std::round(share * (count - 1));
	return int(std::clamp(index, 0.0, double(count - 1)));
}

void TelemetryArrayView::paint(QPainter* painter)
{
	const auto plot = area();
	const QFontMetricsF metrics(font_);
	painter->setFont(font_);
	const auto yOf = [&](double value) {
		return plot.bottom() - (std::clamp(value, low_, high_) - low_) / (high_ - low_) * plot.height();
	};
	// The values' lines and numbers, quiet under the curve.
	const QPen grid(gridColor_, 1);
	const double step = niceStep(high_ - low_, 5);
	eachTick(std::ceil(low_ / step - 1e-9) * step, high_ + step * 1e-6, step, [&](double tick) {
		const double y = std::round(yOf(tick)) + 0.5;
		painter->setPen(grid);
		painter->drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
		painter->setPen(labelColor_);
		const auto text = tickText(tick, step);
		painter->drawText(QPointF(plot.left() - 6 - metrics.horizontalAdvance(text), y + metrics.capHeight() / 2), text);
	});
	const int count = array_ ? array_->count() : 0;
	if (array_ && !array_->unit().isEmpty()) {
		painter->setPen(labelColor_);
		painter->drawText(QPointF(plot.left() - 6 - metrics.horizontalAdvance(array_->unit()), metrics.ascent()), array_->unit());
	}
	if (!count)
		return;
	// The places' numbers under it, the unit with the last.
	const auto scale = this->scale();
	const double begin = first_ * scale.unit, span = step_ * scale.unit * std::max(1, count - 1);
	const double places = niceStep(std::abs(span), std::max(2, int(plot.width() / 90)));
	const double least = std::min(begin, begin + span), most = std::max(begin, begin + span);
	eachTick(std::ceil(least / places - 1e-9) * places, most + places * 1e-6, places, [&](double tick) {
		const double x = std::round(placeOf(plot, (tick - begin) / (step_ * scale.unit))) + 0.5;
		painter->setPen(grid);
		painter->drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
		painter->setPen(labelColor_);
		auto text = tickText(tick, places);
		if (tick + places > most + places * 1e-6 && !scale.name.isEmpty())
			text += u' ' + scale.name;
		const double wide = metrics.horizontalAdvance(text);
		painter->drawText(QPointF(std::clamp(x - wide / 2, 0.0, std::max(0.0, width() - wide)), height() - metrics.descent() - 1), text);
	});

	const auto& values = array_->values();
	painter->save();
	painter->setClipRect(plot.adjusted(-2, -2, 2, 2));
	if (form_ == Bars) {
		const double slot = plot.width() / count, wide = std::max(1.0, slot >= 4 ? slot - 2 : slot);
		const double zero = yOf(0);
		// Narrower than a pixel, several share one: as long as the longest.
		const int per = std::max(1, int(std::ceil(1 / slot)));
		for (int index = 0; index < count; index += per) {
			double longest = 0;
			for (int at = index; at < std::min(count, index + per); ++at)
				if (std::isfinite(values[at]) && std::abs(values[at]) > std::abs(longest))
					longest = values[at];
			const double y = yOf(longest);
			painter->fillRect(QRectF(placeOf(plot, index) - wide / 2, std::min(y, zero), wide, std::max(1.0, std::abs(y - zero))), curveColor_);
		}
	} else {
		QPolygonF line;
		painter->setPen(QPen(curveColor_, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		const auto stroke = [&] {
			if (line.size() == 1)
				painter->drawPoint(line.first());
			else if (!line.isEmpty())
				painter->drawPolyline(line);
			line.clear();
		};
		const int columns = std::max(1, int(plot.width()));
		if (count <= 2 * columns) {
			for (int index = 0; index < count; ++index) {
				if (std::isfinite(values[index]))
					line.append(QPointF(placeOf(plot, index), yOf(values[index])));
				else
					stroke();
			}
		} else {
			// Each column from the least to the greatest of its numbers, in the
			// order they came.
			for (int column = 0; column < columns; ++column) {
				const int begins = int(qint64(column) * count / columns), ends = int(qint64(column + 1) * count / columns);
				int lowest = -1, highest = -1;
				for (int at = begins; at < ends; ++at) {
					if (!std::isfinite(values[at]))
						continue;
					if (lowest < 0 || values[at] < values[lowest])
						lowest = at;
					if (highest < 0 || values[at] > values[highest])
						highest = at;
				}
				if (lowest < 0) {
					stroke();
					continue;
				}
				for (const int at : {std::min(lowest, highest), std::max(lowest, highest)})
					line.append(QPointF(placeOf(plot, at), yOf(values[at])));
			}
		}
		stroke();
	}
	painter->restore();
	if (cursor_ < 0 || cursor_ >= count)
		return;
	const double x = std::round(placeOf(plot, cursor_)) + 0.5;
	painter->setPen(QPen(cursorColor_, 1));
	painter->drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
	if (std::isfinite(values[cursor_])) {
		painter->setPen(QPen(cursorColor_, 2));
		painter->setBrush(curveColor_);
		painter->drawEllipse(QPointF(x, yOf(values[cursor_])), 4, 4);
	}
}

void TelemetryArrayView::sayCursor()
{
	QString text;
	if (array_ && cursor_ >= 0 && cursor_ < array_->count()) {
		// As the axis has it; a place too small for the axis' unit in its own,
		// so that a line of a spectrum in kHz stands at 50 Hz, not at 0.05 kHz.
		auto scale = this->scale();
		const double place = first_ + step_ * cursor_;
		if (place != 0 && std::abs(place * scale.unit) < 1) {
			const auto own = step_units::shown(std::abs(place), stepUnit_);
			scale = {own.times, own.name};
		}
		text = numberText(place * scale.unit);
		if (!scale.name.isEmpty())
			text += u' ' + scale.name;
		// With as many digits after the point as the device says; all of them are in what is copied.
		auto drawn = array_->drawnAt(cursor_);
		text += u' ' + QString(QChar(0x00b7)) + u' ' + (drawn.isEmpty() ? numberText(array_->values()[cursor_]) : drawn.replace(u'-', QChar(0x2212)));
		if (!array_->unit().isEmpty())
			text += u' ' + array_->unit();
	}
	if (cursorText_ == text)
		return;
	cursorText_ = text;
	Q_EMIT cursorTextChanged();
}

double TelemetryArrayView::first() const
{
	return first_;
}

void TelemetryArrayView::setFirst(double first)
{
	if (first_ == first || !std::isfinite(first))
		return;
	first_ = first;
	Q_EMIT placesChanged();
}

double TelemetryArrayView::step() const
{
	return step_;
}

void TelemetryArrayView::setStep(double step)
{
	if (step_ == step || !std::isfinite(step) || step == 0)
		return;
	step_ = step;
	Q_EMIT placesChanged();
}

QString TelemetryArrayView::stepUnit() const
{
	return stepUnit_;
}

void TelemetryArrayView::setStepUnit(const QString& unit)
{
	if (stepUnit_ == unit)
		return;
	stepUnit_ = unit;
	Q_EMIT placesChanged();
}

TelemetryArrayView::Form TelemetryArrayView::form() const
{
	return form_;
}

void TelemetryArrayView::setForm(Form form)
{
	if (form_ == form)
		return;
	form_ = form;
	fitted_ = false;
	fit();
	Q_EMIT formChanged();
}

QVariant TelemetryArrayView::from() const
{
	return from_;
}

void TelemetryArrayView::setFrom(const QVariant& from)
{
	if (from_ == from)
		return;
	from_ = from;
	fitted_ = false;
	fit();
	Q_EMIT spanChanged();
}

QVariant TelemetryArrayView::to() const
{
	return to_;
}

void TelemetryArrayView::setTo(const QVariant& to)
{
	if (to_ == to)
		return;
	to_ = to;
	fitted_ = false;
	fit();
	Q_EMIT spanChanged();
}

int TelemetryArrayView::cursor() const
{
	return cursor_;
}

void TelemetryArrayView::setCursor(int index)
{
	index = array_ && index >= 0 && array_->count() ? std::min(index, array_->count() - 1) : -1;
	if (cursor_ == index)
		return;
	cursor_ = index;
	sayCursor();
	Q_EMIT cursorChanged();
}

QString TelemetryArrayView::cursorText() const
{
	return cursorText_;
}

double TelemetryArrayView::axisLow() const
{
	return low_;
}

double TelemetryArrayView::axisHigh() const
{
	return high_;
}

} // namespace telemetry::ux
