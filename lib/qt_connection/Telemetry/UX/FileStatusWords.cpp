/*
 * @file FileStatusWords.cpp
 * @brief The device file service's statuses in plain words (S4-F).
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "FileStatusWords.hpp"
#include <Telemetry/UX/Wording.hpp>
#include <QtCore/QCoreApplication>

namespace telemetry::ux::file_status_words {
namespace {
struct Entry {
	const char* words;
	const char* name;
};

// Every enumerator, so a new one does not compile quietly into "refused".
Entry entry(resource::Status status)
{
	switch (status) {
		case resource::Status::Ok:
			return {"", "Ok"};
		case resource::Status::InvalidFile:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device has no such file"), "InvalidFile"};
		case resource::Status::NotReadable:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device does not allow reading it"), "NotReadable"};
		case resource::Status::NotWritable:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device does not allow writing it"), "NotWritable"};
		case resource::Status::InvalidCursor:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device lost its place in the list"), "InvalidCursor"};
		case resource::Status::CursorExpired:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device lost its place in the list"), "CursorExpired"};
		case resource::Status::BufferTooSmall:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device's answer did not fit"), "BufferTooSmall"};
		case resource::Status::InvalidData:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device refused the content"), "InvalidData"};
		case resource::Status::InternalError:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device reported an internal error"), "InternalError"};
		case resource::Status::NoRoom:
			return {QT_TRANSLATE_NOOP("StatusWords", "there is no room on the device"), "NoRoom"};
		case resource::Status::Busy:
			return {QT_TRANSLATE_NOOP("StatusWords", "the device cannot do it just now, try again in a moment"), "Busy"};
	}
	// A device made later than this program: the number is all there is to say of it.
	return {QT_TRANSLATE_NOOP("StatusWords", "the device reported an error this program does not know (number %1)"), nullptr};
}
} // namespace

QString why(resource::Status status)
{
	const auto found = entry(status);
	if (!found.name)
		return QCoreApplication::translate("StatusWords", found.words).arg(static_cast<unsigned>(status));
	return *found.words ? QCoreApplication::translate("StatusWords", found.words) : QString();
}

QString term(resource::Status status)
{
	if (status == resource::Status::Ok)
		return {};
	const auto found = entry(status);
	const auto code = static_cast<unsigned>(status);
	return found.name ? QStringLiteral("resource %1 (%2)").arg(QLatin1String(found.name)).arg(code)
	                  : QStringLiteral("resource %1").arg(code);
}

QString said(resource::Status status)
{
	return Wording::withTerm(why(status), term(status));
}
} // namespace telemetry::ux::file_status_words
