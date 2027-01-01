/*
 * @file LineTurns.hpp
 * @brief Who asks a device again and again over one connection, and when next; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Whoever polls has a LineTurns and answers for itself when it is asked: when its next request leaves, how often, how long the last one had the line. So whoever nobody
 * waits for, a file that is read by itself, leaves the line free by then, and need not guess it from what goes over the line. Nobody is told of anything.
 *
 * Of one thread: whoever was made in another one is not asked. A session, and all that reads through it, lives in one.
 */
#ifndef TELEMETRY_UX_LINE_TURNS_HPP
#define TELEMETRY_UX_LINE_TURNS_HPP
#pragma once
#include <QtCore/qnamespace.h>
#include <functional>
#include <vector>

namespace telemetry::ux {

struct LineTurn {
	// When its next request leaves, by nowNs(); 0 while one is on its way, or is due.
	qint64 nextNs = 0;
	// From one to the next in milliseconds; 0, one after the other; -1, this one and no more.
	int everyMs = -1;
	// How long the last one had the line.
	qint64 tookNs = 0;
	// The device sends by itself, so many bytes at a time. What cannot leave it at its time, for an answer is on the line still, is left out.
	int sentBytes = 0;
};

class LineTurns final {
public:
	// Adds the turns it has on this connection, by its storage; none where it is of another one, or asks for nothing.
	using Ask = std::function<void(const void* line, std::vector<LineTurn>& turns)>;
	explicit LineTurns(Ask ask);
	~LineTurns();
	Q_DISABLE_COPY_MOVE(LineTurns)

	[[nodiscard]] static std::vector<LineTurn> of(const void* line);
	[[nodiscard]] static qint64 nowNs() noexcept;

private:
	Ask ask_;
	Qt::HANDLE thread_;
};

} // namespace telemetry::ux
#endif
