// How often readings come, for whoever records them: a time in which nothing came although it was asked for. MIT.
#ifndef TELEMETRY_RECORDING_RECORDING_PACE_HPP
#define TELEMETRY_RECORDING_RECORDING_PACE_HPP
#pragma once
#include <QtCore/QtGlobal>
#include <algorithm>
#include <utility>

namespace telemetry::recording {

// A recorder that reads by a clock, its own or the device's, knows when the next reading is due. Where many are missing though the connection stood, it begins a
// session more with the reason "silence" before the reading that came at last, and the time between is a break with its
// reason, "nothing came", in the list and on the graph, where a straight line stood over it. TelemetryRecorder does so. May
// still change.
class RecordingPace {
public:
    // A shorter one is none: a computer that is busy reads late.
    static constexpr qint64 leastNs = 5'000'000'000;

    // Of each reading that is recorded, in the order they come: whether nothing came before it for longer than three readings
    // take and than leastNs, by the interval that was asked for and by how long it took of late, for a slow line has its own
    // pace. byClock: false for one that the device sends only when a value has changed, where a silence may say that none has
    // (WatchFrame::changedOnly).
    bool silentBefore(qint64 ns, qint64 intervalMs, bool byClock)
    {
        const auto last = std::exchange(last_, std::max(last_, ns));
        const auto away = last && ns > last ? ns - last : 0;
        const bool silent = byClock && byClock_ && known_ > 2 && away > std::max({leastNs, 3 * intervalMs * 1'000'000, 3 * usual_});
        // One that is there again and again is the pace.
        usual_ = std::max(away, usual_ / 10 * 9);
        known_ += away > 0 && known_ < 3;
        byClock_ = byClock;
        return silent;
    }
    // Another session, or another run: the next reading has none before it.
    void forget() { *this = {}; }

private:
    qint64 last_ = 0, usual_ = 0;
    int known_ = 0; // how many times between two readings
    bool byClock_ = true;
};

} // namespace telemetry::recording
#endif
