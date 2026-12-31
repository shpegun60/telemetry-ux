/*
 * @file RecordingStop.cpp
 * @brief What stopped a recording that nobody stopped, for the file and for a person.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "RecordingStop.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QStorageInfo>

namespace telemetry::ux {
namespace {
QString tr(const char* text)
{
	return QCoreApplication::translate("RecordingStop", text);
}
} // namespace

RecordingStop RecordingStop::of(const recording::RecordingStore::Progress& progress, const QString& file, bool written)
{
	// SQLite's own code says what it was; without one it is not the disk but another writer, or a file that is none of
	// ours, and its own words say so.
	const int code = progress.sqlErrorCode.toInt() & 0xff;
	const auto disk = QDir::toNativeSeparators(QStorageInfo(QFileInfo(file).absolutePath()).rootPath());
	const auto place = disk.size() > 1 && disk.endsWith(QDir::separator()) ? disk.chopped(1) : disk;
	const auto look = tr("Look whether %1 is there and may be written, and close what else has the file open.").arg(place);
	if (code == 13)
		return {QStringLiteral("stopped:full"), tr("the disk is full"), tr("Make room on %1.").arg(place)};
	if (code == 8)
		return {QStringLiteral("stopped:readonly"), tr("the file may not be written"), look};
	if (code == 5 || code == 6)
		return {QStringLiteral("stopped:locked"), tr("another program holds the file"),
		        tr("Close the other program: a backup or a database viewer, say.")};
	if (code || written)
		return {QStringLiteral("stopped:disk"), tr("the file could not be written"), look};
	return {};
}

RecordingStop RecordingStop::slow()
{
	return {QStringLiteral("stopped:slow"), tr("the disk does not keep up with the recording"),
	        tr("Record fewer values, or less often, or on a faster disk.")};
}

} // namespace telemetry::ux
