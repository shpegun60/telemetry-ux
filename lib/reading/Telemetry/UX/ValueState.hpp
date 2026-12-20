/*
 * @file ValueState.hpp
 * @brief One value of the device as an element shows it.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * TelemetryField's properties say what each of these is.
 */
#ifndef TELEMETRY_UX_VALUE_STATE_HPP
#define TELEMETRY_UX_VALUE_STATE_HPP
#pragma once
#include <Telemetry/UX/Status.hpp>
#include <QtCore/QString>
#include <QtCore/QVariant>

namespace telemetry::ux {

struct ValueState {
	Status status = Status::Idle;
	Outcome writeOutcome = Outcome::None;
	bool available = false, outOfRange = false, writable = false, writing = false;
	QString text, unit, problem, writeOutcomeText;
	QVariant value, wanted, low, high;
};

} // namespace telemetry::ux
#endif
