/*
 * @file StepUnits.hpp
 * @brief Which units take a prefix (ms, kHz), and how one is written and read; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_STEP_UNITS_HPP
#define TELEMETRY_UX_STEP_UNITS_HPP
#pragma once
#include <QtCore/QString>

namespace telemetry::ux::step_units {

// A number's unit in the prefix that reads best: 0.0128 s is 12.8 ms.
struct Shown {
	double times = 1; // what a number in the unit is multiplied by
	QString name;     // "ms"
};
// For a number of this size. A unit that takes none is shown as it is: "%",
// "min", and one that has a prefix already.
[[nodiscard]] Shown shown(double most, const QString& unit);

// A unit as a person writes it, by the unit it is a multiple of: "ms" is
// 0.001 of "s", "khz" 1000 of "Hz". One that is not known is itself.
struct Read {
	double times = 1;
	QString unit;
};
[[nodiscard]] Read read(const QString& written);

} // namespace telemetry::ux::step_units
#endif
