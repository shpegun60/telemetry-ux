/*
 * @file TelemetryArrayStep.cpp
 * @brief What one step of an array is, as a person types it.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryArrayStep.hpp"
#include "StepUnits.hpp"
#include <QtCore/QRegularExpression>
#include <cmath>

namespace telemetry::ux {
namespace {
// "0,1" is a tenth to whoever writes numbers so. "1,000" is a thousand to
// others, and is asked about.
bool number(QString written, double& value, bool& unclear)
{
	const auto comma = written.indexOf(u',');
	if (comma >= 0) {
		unclear = written.size() - comma == 4 && comma <= 3 && written[0] != u'0' && comma > 0;
		written[comma] = u'.';
	}
	bool read = false;
	value = written.toDouble(&read);
	return read && std::isfinite(value) && !unclear;
}
} // namespace

TelemetryArrayStep::TelemetryArrayStep(QObject* parent) : QObject(parent)
{}

QString TelemetryArrayStep::text() const
{
	return text_;
}

void TelemetryArrayStep::setText(const QString& text)
{
	if (text_ == text)
		return;
	text_ = text;
	read();
	Q_EMIT changed();
}

void TelemetryArrayStep::read()
{
	known_ = false;
	problem_.clear();
	unit_.clear();
	writtenUnit_.clear();
	step_ = over_ = under_ = 1;
	const auto typed = text_.simplified();
	if (typed.isEmpty())
		return;
	static const QRegularExpression form(QStringLiteral(
	    R"(^([+\-\x{2212}]?)(\d+(?:[.,]\d*)?(?:[eE][+-]?\d+)?|[.,]\d+)(?: ?/ ?(\d+(?:[.,]\d*)?(?:[eE][+-]?\d+)?))? ?(.*)$)"));
	const auto parts = form.match(typed);
	if (!parts.hasMatch()) {
		problem_ = tr("Begin with a number: 0.1 ms, 1/6400 s, 50 Hz.");
		return;
	}
	bool unclear = false;
	double over = 0, under = 1;
	const auto refusedNumber = [&](const QString& written) {
		problem_ = unclear ? tr("Is %1 a thousand or one? Write it without the comma.").arg(written)
		                   : tr("%1 is no number this can take.").arg(written);
	};
	if (!number(parts.captured(2), over, unclear))
		return refusedNumber(parts.captured(2));
	if (!parts.captured(3).isEmpty() && !number(parts.captured(3), under, unclear))
		return refusedNumber(parts.captured(3));
	const auto unit = parts.captured(4);
	static const QRegularExpression word(QStringLiteral(R"(^[^\s\d.,;:+\-*/][^\s,;:]{0,11}$)"));
	if (!unit.isEmpty() && !word.match(unit).hasMatch()) {
		problem_ = tr("\u201c%1\u201d is no unit: one word after the number, as in 0.1 ms.").arg(unit);
		return;
	}
	const auto read = step_units::read(unit);
	const double step = over * read.times / under;
	if (!parts.captured(1).isEmpty() && parts.captured(1) != QStringLiteral("+")) {
		problem_ = tr("A step is more than 0: the numbers follow one another.");
		return;
	}
	if (!(step > 0) || !std::isfinite(step)) {
		problem_ = under == 0 || std::isfinite(step) ? tr("A step is more than 0: the numbers follow one another.")
		                                             : tr("%1 is no number this can take.").arg(parts.captured(2));
		return;
	}
	known_ = true;
	step_ = step;
	unit_ = read.unit;
	writtenUnit_ = unit;
	over_ = over;
	under_ = under;
}

bool TelemetryArrayStep::known() const
{
	return known_;
}

QString TelemetryArrayStep::problem() const
{
	return problem_;
}

double TelemetryArrayStep::step() const
{
	return step_;
}

QString TelemetryArrayStep::unit() const
{
	return unit_;
}

// Twelve digits: 3 * 0.1 is 0.3, and a fraction keeps enough of its own.
QString TelemetryArrayStep::placeText(int index) const
{
	return QString::number(index * over_ / under_, 'g', 12);
}

QString TelemetryArrayStep::table(const TelemetryArray* array) const
{
	if (!array || array->count() == 0)
		return {};
	QStringList lines;
	lines.reserve(array->count() + 1);
	const auto named = [](const QString& name, const QString& unit) { return unit.isEmpty() ? name : name + u" (" + unit + u')'; };
	lines.append((known_ && !writtenUnit_.isEmpty() ? writtenUnit_ : tr("Place")) + u'\t' + named(array->path(), array->unit()));
	for (int index = 0; index < array->count(); ++index)
		lines.append(placeText(index) + u'\t' + array->textAt(index));
	return lines.join(u'\n') + u'\n';
}

} // namespace telemetry::ux
