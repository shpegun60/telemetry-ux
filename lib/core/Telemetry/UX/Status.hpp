/*
 * @file Status.hpp
 * @brief How things stand, and how something asked ended, for a program to compare.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The same for everything that shows or asks: a value, an array, a call, a plot, a
 * recorder, the session. The words beside it (problem, writeOutcomeText, outcomeText) are
 * for a person and are translated; a program compares these:
 *
 *   visible: volts.status === Telemetry.NoDevice
 *   if (gain.writeOutcome === Telemetry.Unknown) ...
 */
#ifndef TELEMETRY_UX_STATUS_HPP
#define TELEMETRY_UX_STATUS_HPP
#pragma once
#include <QtCore/QObject>

namespace telemetry::ux {
namespace states {
Q_NAMESPACE

enum class Status {
	Idle,       // nothing is asked: no session, no path, not active, not open
	Waiting,    // asked and not there yet: connecting, the first reading, a file begun
	Ok,         // as it was asked
	NoDevice,   // no device is connected
	NoSuchPath, // this device has nothing of that kind at that path
	NotAllowed, // this program does not change the device (allowChanges)
	Failed      // asked and refused, by the device, the connection or the disk
};
Q_ENUM_NS(Status)

enum class Outcome {
	None,     // nothing was asked yet, or it is on its way
	Done,     // the device has it, or ran it
	Accepted, // a Command the device took, and has not said is finished
	Refused,  // known not done as asked: refused here or by the device, never sent, or it ran and failed there
	Unknown,  // it was sent, and may have been done: never a refusal
	Differs   // written, and the device read back another value
};
Q_ENUM_NS(Outcome)

// How bad an event of the log or a problem is: Telemetry.Warning. In C++ the same numbers are
// Severity's (EventLog.hpp). May still change.
enum class Level {
	Info,
	Warning,
	Error
};
Q_ENUM_NS(Level)
} // namespace states

using states::Level;
using states::Outcome;
using states::Status;
} // namespace telemetry::ux
#endif
