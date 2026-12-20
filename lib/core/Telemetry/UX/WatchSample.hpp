// Typed facts beside a Watchlist row's display text. Qt-only. MIT.
#ifndef TELEMETRY_UX_WATCH_SAMPLE_HPP
#define TELEMETRY_UX_WATCH_SAMPLE_HPP
#pragma once

#include <QtCore/QString>
#include <QtCore/QVariant>
#include <cmath>

namespace telemetry::ux {
// A Watchlist reading as a number, taken from the typed value and never parsed
// back from its display text. exact is false when a double cannot carry the
// value without loss (an integer beyond 2^53 - 1) or it is not a finite number
// (NaN, infinity) or not numeric at all; such a value must not be plotted.
struct WatchSample {
	double value = 0;
	bool exact = false;

	static WatchSample ofSigned(long long v) noexcept
	{
		constexpr long long limit = 9007199254740991LL; // 2^53 - 1
		return {static_cast<double>(v), v >= -limit && v <= limit};
	}

	static WatchSample ofUnsigned(unsigned long long v) noexcept
	{
		constexpr unsigned long long limit = 9007199254740991ULL;
		return {static_cast<double>(v), v <= limit};
	}

	static WatchSample ofFloating(double v) noexcept
	{
		return {v, std::isfinite(v)};
	}

	// The model role value: a double when exact, otherwise no value.
	QVariant role() const
	{
		return exact ? QVariant(value) : QVariant();
	}
};

// The most rows one Watchlist holds, in both providers: whole Fields and values
// inside struct or array Fields. One polling cycle then needs at most 256
// ReadMany portions of 32 plus one FieldRead per struct or array Field
// watched; adding past it reports "capacity". 1024 until 15 November 2026,
// when the owner let it grow (WL-7): a cycle of 1024 values took 41 ms on
// Windows once an exchange stopped waiting for the session's timer.
inline constexpr int watchlistRowLimit = 8192;
} // namespace telemetry::ux
#endif
