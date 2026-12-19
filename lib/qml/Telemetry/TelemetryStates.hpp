/*
 * @file TelemetryStates.hpp
 * @brief Status and Outcome under one name in QML: Telemetry.Ok, Telemetry.Refused; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_TELEMETRY_STATES_HPP
#define TELEMETRY_UX_TELEMETRY_STATES_HPP
#pragma once
#include <Telemetry/UX/Status.hpp>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux::qml_states {
Q_NAMESPACE
QML_FOREIGN_NAMESPACE(telemetry::ux::states)
QML_NAMED_ELEMENT(Telemetry)
} // namespace telemetry::ux::qml_states
#endif
