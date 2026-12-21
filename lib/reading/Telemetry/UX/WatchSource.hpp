/*
 * @file WatchSource.hpp
 * @brief What a polling list reads a connection through, and who reads it in turn.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_WATCH_SOURCE_HPP
#define TELEMETRY_UX_WATCH_SOURCE_HPP
#pragma once
#include <Telemetry/UX/DynamicWatchlist.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QByteArray>
#include <QtCore/QSet>
#include <functional>

namespace telemetry::ux {

// The session's reads for a DynamicWatchlist: ReadMany, a struct's or an
// array's values, Batches of them, the device's pushes. Of the device connected
// now; one that is gone answers nothing.
[[nodiscard]] WatchlistSource watchSource(integration::qt::ConnectionSession* session);

// A connection about to be closed on purpose: while its reads are held, every
// source made by watchSource() (and the panels' Batch and previews) reports
// busy, so nothing new is begun and what is on the wire finishes. A hold
// belongs to the session and goes when it is let go or the session does.
void holdReads(integration::qt::ConnectionSession* session, bool hold);
[[nodiscard]] bool readsHeld(const integration::qt::ConnectionSession* session);

// One that polls a connection beside the others on it.
class ReadingTurn {
public:
	virtual ~ReadingTurn() = default;
	// A device was admitted; detached, when it goes.
	virtual void attach(WatchlistSource source) = 0;
	virtual void detach() = 0;
	// Its turn, after the session has progressed.
	virtual void poll() = 0;
	[[nodiscard]] virtual bool pending() const = 0;
	// What it reads now, by WatchKey, and a number that moves when that does.
	[[nodiscard]] virtual QSet<WatchKey> reads() const = 0;
	[[nodiscard]] virtual quint64 revision() const = 0;
};

// The connection as those who read it share it.
class ReadingHost {
public:
	virtual ~ReadingHost() = default;
	[[nodiscard]] virtual integration::qt::ConnectionSession* session() const = 0;
	virtual void add(ReadingTurn& turn) = 0;
	virtual void remove(ReadingTurn& turn) = 0;
	// A read ended: whoever else shows these values may take them.
	virtual void read(const WatchFrame& frame) = 0;
	// A whole Field's bytes to the device. Once it is taken what others read
	// before is old. done runs in the middle of the session's work: noexcept,
	// and it only keeps what it is given.
	using Written = std::function<void(client::Status status, std::uint8_t dispatch, std::uint8_t endpoint)>;
	[[nodiscard]] virtual client::Submission write(quint32 field, const QByteArray& value, Written done) = 0;
};

// That write itself, through the session's Workbench.
[[nodiscard]] client::Submission writeField(integration::qt::ConnectionSession* session, quint32 field, const QByteArray& value,
                                            ReadingHost::Written done);

} // namespace telemetry::ux
#endif
