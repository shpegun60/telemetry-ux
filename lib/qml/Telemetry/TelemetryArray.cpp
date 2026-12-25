/*
 * @file TelemetryArray.cpp
 * @brief A whole array of the device, over the session's array reader.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryArray.hpp"
#include "ArrayReader.hpp"
#include "Telling.hpp"
#include <algorithm>
#include <utility>

namespace telemetry::ux {

TelemetryArray::TelemetryArray(QObject* parent) : SessionElement(parent)
{}

TelemetryArray::~TelemetryArray()
{
	leave();
}

void TelemetryArray::moved()
{
	leave();
	join();
}

void TelemetryArray::lost()
{
	if (path_.isEmpty())
		return;
	auto state = state_;
	state.available = false;
	// Its session is gone: no session, as one never given reads.
	state.status = Status::Idle;
	state.problem.clear();
	take(state);
}

QString TelemetryArray::path() const
{
	return path_;
}

void TelemetryArray::setPath(const QString& path)
{
	if (path_ == path)
		return;
	leave();
	path_ = path;
	const Telling tell(*this);
	join();
	tell(&TelemetryArray::pathChanged);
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

// What another has had read of that path already, or nothing: the reading of the
// path before is not this one's.
void TelemetryArray::join()
{
	reader_ = session() && !path_.isEmpty() ? session()->arrays() : nullptr;
	take(reader_ ? reader_->add(*this) : State{}, true);
}

void TelemetryArray::leave()
{
	if (reader_)
		reader_->remove(*this);
	reader_ = nullptr;
}

// Moved: this reads another entry now, whose count of readings is its own and
// may equal the one before's; its numbers are told when they differ.
void TelemetryArray::take(const State& state, bool moved)
{
	// Both kept: what hears one of these may move this to another path or
	// destroy it.
	const State now = state, was = std::exchange(state_, state);
	lacks(now.status == Status::NoSuchPath ? QStringList{path_} : QStringList{});
	const Telling tell(*this);
	tell(&TelemetryArray::unitChanged, was.unit != now.unit);
	tell(&TelemetryArray::rangeChanged, was.low != now.low || was.high != now.high);
	tell(&TelemetryArray::countChanged, was.values.size() != now.values.size());
	tell(&TelemetryArray::valuesChanged, was.reading != now.reading || (moved && was.values != now.values));
	tell(&TelemetryArray::availableChanged, was.available != now.available);
	tell(&TelemetryArray::problemChanged, was.problem != now.problem);
	tell(&TelemetryArray::statusChanged, was.status != now.status);
}

bool TelemetryArray::available() const
{
	return state_.available;
}

QString TelemetryArray::problem() const
{
	return state_.problem;
}

Status TelemetryArray::status() const
{
	return state_.status;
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
