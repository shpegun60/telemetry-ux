/*
 * @file TelemetryArray.cpp
 * @brief A whole array of the device, over the session's array reader.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryArray.hpp"
#include "ArrayReader.hpp"
#include <algorithm>
#include <utility>

namespace telemetry::ux {

TelemetryArray::TelemetryArray(QObject* parent) : QObject(parent)
{}

TelemetryArray::~TelemetryArray()
{
	detach();
}

TelemetrySession* TelemetryArray::session() const
{
	return session_;
}

void TelemetryArray::setSession(TelemetrySession* session)
{
	if (session_ == session)
		return;
	detach();
	session_ = session;
	const QPointer<TelemetryArray> alive(this);
	attach();
	if (alive)
		Q_EMIT sessionChanged();
}

QString TelemetryArray::path() const
{
	return path_;
}

void TelemetryArray::setPath(const QString& path)
{
	if (path_ == path)
		return;
	detach();
	path_ = path;
	const QPointer<TelemetryArray> alive(this);
	attach();
	if (alive)
		Q_EMIT pathChanged();
}

int TelemetryArray::interval() const
{
	return interval_;
}

void TelemetryArray::setInterval(int milliseconds)
{
	milliseconds = std::max(1, milliseconds);
	if (interval_ == milliseconds)
		return;
	interval_ = milliseconds;
	if (reader_)
		reader_->later();
	Q_EMIT intervalChanged();
}

void TelemetryArray::attach()
{
	// Another path's reading is not this one's.
	const QPointer<TelemetryArray> alive(this);
	take({});
	if (!alive || !session_ || path_.isEmpty() || reader_)
		return;
	reader_ = session_->arrays();
	reader_->add(*this);
}

void TelemetryArray::detach()
{
	if (reader_)
		reader_->remove(*this);
	reader_ = nullptr;
}

void TelemetryArray::take(const State& state)
{
	// Both kept: what hears one of these may move this to another path or
	// destroy it.
	const State now = state, was = std::exchange(state_, state);
	const QPointer<TelemetryArray> alive(this);
	const auto tell = [&alive](bool differs, void (TelemetryArray::*signal)()) {
		if (differs && alive)
			Q_EMIT (alive->*signal)();
	};
	tell(was.unit != now.unit, &TelemetryArray::unitChanged);
	tell(was.low != now.low || was.high != now.high, &TelemetryArray::rangeChanged);
	tell(was.values.size() != now.values.size(), &TelemetryArray::countChanged);
	tell(was.reading != now.reading, &TelemetryArray::valuesChanged);
	tell(was.available != now.available, &TelemetryArray::availableChanged);
	tell(was.problem != now.problem, &TelemetryArray::problemChanged);
}

bool TelemetryArray::available() const
{
	return state_.available;
}

QString TelemetryArray::problem() const
{
	return state_.problem;
}

const QList<double>& TelemetryArray::values() const
{
	return state_.values;
}

int TelemetryArray::count() const
{
	return int(state_.values.size());
}

QString TelemetryArray::unit() const
{
	return state_.unit;
}

QVariant TelemetryArray::low() const
{
	return state_.low;
}

QVariant TelemetryArray::high() const
{
	return state_.high;
}

} // namespace telemetry::ux
