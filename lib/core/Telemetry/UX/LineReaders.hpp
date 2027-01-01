/*
 * @file LineReaders.hpp
 * @brief Whether anybody reads values over a connection, by their own account; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * Whoever asks a device again and again, or has it send by itself, has a LineReaders and says whether he does so now, between two requests as well. So whoever nobody waits for, a file
 * that is read by itself, need not begin beside him. Nobody is told of anything.
 *
 * Of one thread: whoever was made in another one is not asked. A session, and all that reads through it, lives in one.
 */
#ifndef TELEMETRY_UX_LINE_READERS_HPP
#define TELEMETRY_UX_LINE_READERS_HPP
#pragma once
#include <QtCore/qnamespace.h>
#include <functional>

namespace telemetry::ux {

class LineReaders final {
public:
	// Whether it reads on this connection, by its storage.
	using Reads = std::function<bool(const void* line)>;
	explicit LineReaders(Reads reads);
	~LineReaders();
	Q_DISABLE_COPY_MOVE(LineReaders)

	[[nodiscard]] static bool any(const void* line);

private:
	Reads reads_;
	Qt::HANDLE thread_;
};

} // namespace telemetry::ux
#endif
