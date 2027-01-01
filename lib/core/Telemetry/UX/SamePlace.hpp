/*
 * @file SamePlace.hpp
 * @brief Whether two whole paths that may differ in capitals are one place of this computer; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Windows and macOS have both kinds of folders: in most settings.csv and Settings.csv are one file, in some they are two. Only the disk can say, so it is asked, and only where the
 * names do differ in that. Where neither is there it cannot say: they are one on Windows, and two elsewhere.
 */
#ifndef TELEMETRY_UX_SAME_PLACE_HPP
#define TELEMETRY_UX_SAME_PLACE_HPP
#pragma once
#include <QtCore/QString>
#include <filesystem>
#include <system_error>

namespace telemetry::ux::disk {

inline bool samePlace(const QString& one, const QString& other)
{
	if (one == other)
		return true;
	if (one.compare(other, Qt::CaseInsensitive) != 0)
		return false;
	const std::filesystem::path first(one.toStdU16String()), second(other.toStdU16String());
	std::error_code none;
	const bool there = std::filesystem::exists(first, none), also = std::filesystem::exists(second, none);
	if (there || also)
		return there && also && std::filesystem::equivalent(first, second, none);
#ifdef Q_OS_WIN
	return true;
#else
	return false;
#endif
}

} // namespace telemetry::ux::disk
#endif
