/*
 * @file CalledAmong.hpp
 * @brief What a file of a device is called where a person reads of it; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_CALLED_AMONG_HPP
#define TELEMETRY_UX_CALLED_AMONG_HPP
#pragma once
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <algorithm>

namespace telemetry::ux {

// "plan.csv", or "/cfg/plan.csv" where another of `all`, the device's paths, has that name too. Every sentence that names one of them has it from here.
inline QString calledAmong(const QString& path, const QStringList& all)
{
	const auto name = path.section(QLatin1Char('/'), -1), end = QLatin1Char('/') + name;
	const bool twin = std::any_of(all.cbegin(), all.cend(), [&](const QString& each) { return (each.endsWith(end) || each == name) && each != path; });
	return twin ? path : name;
}

} // namespace telemetry::ux
#endif
