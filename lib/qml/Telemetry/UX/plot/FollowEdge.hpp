// The right edge of a Plot that follows the newest reading. MIT.
#ifndef TELEMETRY_UX_FOLLOW_EDGE_HPP
#define TELEMETRY_UX_FOLLOW_EDGE_HPP
#pragma once

#include <QtCore/QtGlobal>
#include <algorithm>

namespace telemetry::ux {
// Readings come in steps, some twenty times a second; an edge that stands on
// the newest one moves the picture in the same steps. While they come steadily
// this one moves with the clock instead, as far behind it as the readings are
// late just before the next arrives, so the next is there when the edge needs
// it. It never passes the newest reading - when reading stops it comes to rest
// there - and never moves back. Readings that come rarely, or by another clock,
// keep the step.
//
// Times are nanoseconds of one steady clock. Used by TraceView; no part of the
// library's API.
class FollowEdge {
public:
	// Readings further apart than this are stepped to, not glided to: the
	// picture would lag by as much.
	static constexpr qint64 longestLagNs = 400'000'000;
	// Arrivals this regular before the edge glides.
	static constexpr int steadyArrivals = 4;

	void reset() { *this = {}; }

	// newest is the newest reading's time now, as readings arrive.
	void arrived(qint64 newest, qint64 now)
	{
		if (newest < newest_)
			reset(); // other readings, or these cleared
		if (newest == newest_)
			return;
		const qint64 late = newest_ ? now - newest_ : 0;
		const bool steady = late > 0 && late <= longestLagNs && newest <= now;
		newest_ = newest;
		if (!steady) {
			arrivals_ = 0;
			lag_ = 0;
			return;
		}
		// At once to a later arrival, slowly back from it: a changing lag is a
		// changing speed.
		lag_ = late > lag_ ? late : lag_ - (lag_ - late) / 100;
		arrivals_ = std::min(arrivals_ + 1, steadyArrivals);
	}

	// Where the edge stands at now; newest as arrived() was told, or newer.
	qint64 at(qint64 newest, qint64 now)
	{
		if (newest < newest_)
			reset();
		if (arrivals_ < steadyArrivals)
			edge_ = newest;
		else
			edge_ = std::max(edge_, std::min(newest_, now - lag_));
		return edge_;
	}

	// Short of the newest reading: the next frame moves it on.
	[[nodiscard]] bool moving() const { return arrivals_ >= steadyArrivals && edge_ < newest_; }

private:
	qint64 newest_ = 0, edge_ = 0, lag_ = 0;
	int arrivals_ = 0;
};
} // namespace telemetry::ux

#endif
