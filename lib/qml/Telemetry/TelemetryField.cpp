/*
 * @file TelemetryField.cpp
 * @brief One value of the device by its path, over the session's one reader.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryField.hpp"
#include "SessionReader.hpp"
#include <algorithm>
#include <utility>

namespace telemetry::ux {

TelemetryField::TelemetryField(QObject* parent) : QObject(parent)
{}

TelemetryField::~TelemetryField()
{
	detach();
}

TelemetrySession* TelemetryField::session() const
{
	return session_;
}

void TelemetryField::setSession(TelemetrySession* session)
{
	if (session_ == session)
		return;
	detach();
	session_ = session;
	attach();
	Q_EMIT sessionChanged();
}

QString TelemetryField::path() const
{
	return path_;
}

void TelemetryField::setPath(const QString& path)
{
	if (path_ == path)
		return;
	detach();
	path_ = path;
	attach();
	Q_EMIT pathChanged();
}

int TelemetryField::interval() const
{
	return interval_;
}

void TelemetryField::setInterval(int milliseconds)
{
	milliseconds = std::max(0, milliseconds);
	if (interval_ == milliseconds)
		return;
	interval_ = milliseconds;
	if (reader_)
		reader_->later();
	Q_EMIT intervalChanged();
}

void TelemetryField::attach()
{
	// Another path's reading is not this one's.
	take({});
	if (!session_ || path_.isEmpty())
		return;
	reader_ = session_->reader();
	reader_->add(*this);
}

void TelemetryField::detach()
{
	if (reader_)
		reader_->remove(*this);
	reader_ = nullptr;
}

void TelemetryField::take(const State& state)
{
	// Both kept: what hears one of these may write, move this to another path
	// or destroy it.
	const State now = state, was = std::exchange(state_, state);
	const QPointer<TelemetryField> alive(this);
	const auto tell = [&alive](bool differs, void (TelemetryField::*signal)()) {
		if (differs && alive)
			Q_EMIT (alive->*signal)();
	};
	tell(was.available != now.available, &TelemetryField::availableChanged);
	tell(was.text != now.text, &TelemetryField::textChanged);
	tell(was.value != now.value, &TelemetryField::valueChanged);
	tell(was.wanted != now.wanted, &TelemetryField::wantedChanged);
	tell(was.unit != now.unit, &TelemetryField::unitChanged);
	tell(was.low != now.low || was.high != now.high, &TelemetryField::rangeChanged);
	tell(was.outOfRange != now.outOfRange, &TelemetryField::outOfRangeChanged);
	tell(was.problem != now.problem, &TelemetryField::problemChanged);
	tell(was.writable != now.writable, &TelemetryField::writableChanged);
	tell(was.writing != now.writing, &TelemetryField::writingChanged);
	tell(was.writeProblem != now.writeProblem, &TelemetryField::writeProblemChanged);
}

bool TelemetryField::available() const
{
	return state_.available;
}

QString TelemetryField::text() const
{
	return state_.text;
}

QVariant TelemetryField::value() const
{
	return state_.value;
}

QVariant TelemetryField::wanted() const
{
	return state_.wanted;
}

QString TelemetryField::unit() const
{
	return state_.unit;
}

QVariant TelemetryField::low() const
{
	return state_.low;
}

QVariant TelemetryField::high() const
{
	return state_.high;
}

bool TelemetryField::outOfRange() const
{
	return state_.outOfRange;
}

QString TelemetryField::problem() const
{
	return state_.problem;
}

bool TelemetryField::writable() const
{
	return state_.writable;
}

bool TelemetryField::writing() const
{
	return state_.writing;
}

QString TelemetryField::writeProblem() const
{
	return state_.writeProblem;
}

bool TelemetryField::write(const QVariant& value)
{
	const auto problem = reader_ ? reader_->write(path_, value) : tr("It names no value: session and path say which.");
	if (problem.isEmpty())
		return true;
	auto state = state_;
	state.writeProblem = problem;
	const QPointer<TelemetryField> alive(this);
	take(state);
	// Nothing changed here, but the control that asked stands elsewhere.
	if (alive)
		Q_EMIT wantedChanged();
	return false;
}

} // namespace telemetry::ux
