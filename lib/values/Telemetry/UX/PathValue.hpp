/*
 * @file PathValue.hpp
 * @brief What a path is on one device: its value's place, type, range and names; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Found once for a connection; after that a reading is its bits and nothing is
 * looked up by name.
 */
#ifndef TELEMETRY_UX_PATH_VALUE_HPP
#define TELEMETRY_UX_PATH_VALUE_HPP
#pragma once
#include "ValueLimitsWords.hpp"
#include <Telemetry/UX/WatchFrame.hpp>
#include <Telemetry/UX/WatchKey.hpp>
#include "WatchLeaves.hpp"
#include "WatchlistModel.hpp"
#include <QtCore/QHash>
#include <QtCore/QVariant>

namespace telemetry::ux {

// A scalar's or an enum's type as a frame's row carries it; invalid for others.
[[nodiscard]] WatchValueType watchType(const runtime::RuntimeSchema& schema, TypeId id);

struct PathValue {
	QString path;
	// Why it names no single value of this device; "" when it does, and only
	// then is there the rest.
	QString refusal;
	WatchEntry entry;
	// Its own type, and where it is in its Field's bytes.
	WatchValueType type;
	ScalarCode scalar = ScalarCode::Bool;
	quint32 offset = 0, fieldBytes = 0;
	// The device takes it, and why not when the reason is another than that.
	bool writable = false;
	QString writeRefusal;
	value_limits::Facts facts;
	// An enum's, by the code's bits at its width.
	QHash<quint64, QString> names;
	// The enum's own name, for words about it; empty for any other type.
	QString enumName;

	explicit operator bool() const
	{
		return refusal.isEmpty();
	}
	[[nodiscard]] WatchKey key() const
	{
		return entry.key;
	}
	// A bool or an enum: words, drawn in a lane of its own.
	[[nodiscard]] bool states() const
	{
		return type.enumeration || scalar == ScalarCode::Bool;
	}
};

// leaves is numbered anew when it is of another schema, which must still be there:
// it is cleared, or goes, with the connection.
[[nodiscard]] PathValue pathValue(const runtime::RuntimeSchema& schema, WatchLeaves& leaves, const QString& path);

// A reading in words and as QML's number, bool or code: nothing where a double
// would round it.
struct ShownValue {
	QString text;
	QVariant value;
	bool outOfRange = false;
	// The text as it is drawn, with as many digits after the point as the device says; "" where that is text.
	// May still change.
	QString rounded;
};
[[nodiscard]] ShownValue shown(const PathValue& of, const WatchValueBits& bits);

// What a program asks to be written - a number, a bool, an enum's name or code,
// or a text as a panel takes it - as the value's own bits, or why not.
struct AskedValue {
	WatchValueBits bits;
	QString refusal;
};
[[nodiscard]] AskedValue asked(const PathValue& of, const QVariant& value);

} // namespace telemetry::ux
#endif
