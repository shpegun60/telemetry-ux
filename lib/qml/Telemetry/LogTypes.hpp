/*
 * @file LogTypes.hpp
 * @brief The log's models as QML knows them, where they come from a TelemetryLog; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The models are Qt Core alone (Telemetry/UX/EventLog.hpp), so they know nothing of QML themselves.
 */
#ifndef TELEMETRY_UX_LOG_TYPES_HPP
#define TELEMETRY_UX_LOG_TYPES_HPP
#pragma once
#include <Telemetry/UX/EventLog.hpp>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux::qml_log {

struct LogModelType {
	Q_GADGET
	QML_FOREIGN(telemetry::ux::LogModel)
	QML_NAMED_ELEMENT(LogModel)
	QML_UNCREATABLE("A TelemetryLog has it: its lines.")
};

struct ProblemsModelType {
	Q_GADGET
	QML_FOREIGN(telemetry::ux::ProblemsModel)
	QML_NAMED_ELEMENT(ProblemsModel)
	QML_UNCREATABLE("A TelemetryLog has it: its problems.")
};

// LogFilterModel { log: dev.log.lines; text: "refused 28"; minimumSeverity: Telemetry.Warning }, for a
// ListView of one's own. May still change.
struct LogFilterModelType {
	Q_GADGET
	QML_FOREIGN(telemetry::ux::LogFilterModel)
	QML_NAMED_ELEMENT(LogFilterModel)
};

} // namespace telemetry::ux::qml_log
#endif
