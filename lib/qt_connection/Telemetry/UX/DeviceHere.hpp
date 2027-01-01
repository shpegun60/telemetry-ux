/*
 * @file DeviceHere.hpp
 * @brief Which device a connection has, as it says it.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_DEVICE_HERE_HPP
#define TELEMETRY_UX_DEVICE_HERE_HPP
#pragma once
#include <Telemetry/UX/SameDevice.hpp>

namespace telemetry::integration::qt { class ConnectionSession; }

namespace telemetry::ux {
// The one place that takes a device's ID and its name from a connection: whatever else a
// person reads of it comes out of this, so it is called the same everywhere (shown(),
// words()). Nothing is in it without a device. Its description is the caller's to add, where
// that matters. tests/qml_session/run.py finds who goes past it. May still change.
DeviceSaid deviceHere(const integration::qt::ConnectionSession& session);
} // namespace telemetry::ux
#endif
