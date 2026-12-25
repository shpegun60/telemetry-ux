/*
 * @file TelemetryField.cpp
 * @brief One value of the device by its path, over the session's one reader.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryField.hpp"
#include "Telling.hpp"
#include <Telemetry/UX/ValueReader.hpp>
#include <algorithm>
#include <utility>

namespace telemetry::ux {

class TelemetryField::Client final : public ValueClient {
public:
	explicit Client(TelemetryField& owner) : owner_(owner)
	{}

	int wantedInterval() const override
	{
		return owner_.interval_;
	}

	void take(const ValueState& state) override
	{
		owner_.take(state);
	}

private:
	TelemetryField& owner_;
};

TelemetryField::TelemetryField(QObject* parent) : SessionElement(parent), client_(std::make_unique<Client>(*this))
{}

TelemetryField::~TelemetryField()
{
	leave();
}

void TelemetryField::moved()
{
	leave();
	join();
}

void TelemetryField::lost()
{
	if (path_.isEmpty())
		return;
	auto state = state_;
	if (state.writing) {
		state.writeOutcome = Outcome::Unknown;
		state.writeOutcomeText = tr("The connection ended before the device confirmed it.");
	}
	// Its session is gone: no session at all, as one never given reads (Idle, nothing
	// to say), with the last reading kept as it was marked.
	state.status = Status::Idle;
	state.available = state.writable = state.writing = false;
	state.wanted = state.value;
	state.problem.clear();
	take(state);
}

QString TelemetryField::path() const
{
	return path_;
}

void TelemetryField::setPath(const QString& path)
{
	if (path_ == path)
		return;
	leave();
	path_ = path;
	const Telling tell(*this);
	join();
	tell(&TelemetryField::pathChanged);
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

// What another has had read of that path already, or nothing: the reading of the
// path before is not this one's.
void TelemetryField::join()
{
	reader_ = session() && !path_.isEmpty() ? session()->reader() : nullptr;
	take(reader_ ? reader_->add(path_, *client_) : ValueState{});
}

void TelemetryField::leave()
{
	if (reader_)
		reader_->remove(path_, *client_);
	reader_ = nullptr;
}

void TelemetryField::take(const ValueState& state)
{
	// Both kept: what hears one of these may write, move this to another path
	// or destroy it.
	const ValueState now = state, was = std::exchange(state_, state);
	lacks(now.status == Status::NoSuchPath ? QStringList{path_} : QStringList{});
	const Telling tell(*this);
	tell(&TelemetryField::availableChanged, was.available != now.available);
	tell(&TelemetryField::textChanged, was.text != now.text);
	tell(&TelemetryField::valueChanged, was.value != now.value);
	tell(&TelemetryField::wantedChanged, was.wanted != now.wanted);
	tell(&TelemetryField::unitChanged, was.unit != now.unit);
	tell(&TelemetryField::rangeChanged, was.low != now.low || was.high != now.high);
	tell(&TelemetryField::outOfRangeChanged, was.outOfRange != now.outOfRange);
	tell(&TelemetryField::problemChanged, was.problem != now.problem);
	tell(&TelemetryField::statusChanged, was.status != now.status);
	tell(&TelemetryField::writableChanged, was.writable != now.writable);
	tell(&TelemetryField::writingChanged, was.writing != now.writing);
	tell(&TelemetryField::writeOutcomeTextChanged, was.writeOutcomeText != now.writeOutcomeText);
	tell(&TelemetryField::writeOutcomeChanged, was.writeOutcome != now.writeOutcome);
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

Status TelemetryField::status() const
{
	return state_.status;
}

bool TelemetryField::writable() const
{
	return state_.writable;
}

bool TelemetryField::writing() const
{
	return state_.writing;
}

QString TelemetryField::writeOutcomeText() const
{
	return state_.writeOutcomeText;
}

Outcome TelemetryField::writeOutcome() const
{
	return state_.writeOutcome;
}

bool TelemetryField::write(const QVariant& value)
{
	const Telling tell(*this);
	// Its own: what hears of the write may move this to another path.
	const auto path = path_;
	const auto problem = reader_ ? reader_->write(path, value) : tr("It names no value: session and path say which.");
	if (problem.isEmpty())
		return true;
	if (!tell || path_ != path)
		return false;
	auto state = state_;
	state.writeOutcomeText = problem;
	state.writeOutcome = Outcome::Refused;
	take(state);
	// Nothing changed here, but the control that asked stands elsewhere.
	tell(&TelemetryField::wantedChanged);
	return false;
}

} // namespace telemetry::ux
