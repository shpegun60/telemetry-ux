/*
 * @file TelemetryField.cpp
 * @brief One value of the device by its path, over the session's one reader.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryField.hpp"
#include "FieldReader.hpp"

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
	Q_EMIT sourceChanged();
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
	Q_EMIT sourceChanged();
}

void TelemetryField::attach()
{
	// Another path's reading is not this one's.
	take({});
	if (!session_ || path_.isEmpty())
		return;
	reader_ = session_->fields();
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
	if (state_ == state)
		return;
	state_ = state;
	Q_EMIT changed();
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
	take(state);
	return false;
}

} // namespace telemetry::ux
