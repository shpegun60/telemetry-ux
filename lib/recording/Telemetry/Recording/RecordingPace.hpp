// When nothing came for a long time, for whoever records what comes. MIT.
#ifndef TELEMETRY_RECORDING_RECORDING_PACE_HPP
#define TELEMETRY_RECORDING_RECORDING_PACE_HPP
#pragma once
#include <Telemetry/Recording/RecordingStore.hpp>
#include <algorithm>
#include <utility>

namespace telemetry::recording {

// A recorder whose values are read by a clock, its own or the device's, knows when the next reading is due. Where three
// are missing though the connection stood, it begins a session more with the reason "silence" before the reading that came at
// last, and the time between is a break with its reason, "nothing came", in the list and on the graph, where a straight line
// stood over it. TelemetryRecorder does so. Only what is known makes a break: the time a device takes to answer is its own and
// its line's, so it is no silence, and a slow one has no break at each of its readings. May still change.
class RecordingPace {
public:
    // A shorter one is none: a computer that is busy reads late.
    static constexpr qint64 leastNs = 5'000'000'000;
    // A request is given up after this. Where more went by between the two, it was no answer that took it: the computer slept.
    static constexpr qint64 answerNs = 30'000'000'000;

    // Of each reading that is recorded, in the order they come: whether nothing came for long since the one before it.
    // sleptNs: RecordingStore::sleptNs(). periodMs: how often they are to come, 0 for one after another; -1 where nobody
    // can say (WatchFrame::periodMs), and then there is no silence before it nor before the next.
    bool silentBefore(const RecordedFrame& reading, qint64 sleptNs, qint64 periodMs)
    {
        look(reading, sleptNs, std::max(periodMs_, periodMs));
        const bool known = periodMs_ >= 0 && periodMs >= 0;
        periodMs_ = periodMs;
        return std::exchange(silent_, false) && known;
    }
    // Of an answer with none of the recorded values in it: something came. Of a long list on a slow line the recorded
    // ones may come once in a minute, and the others all the time.
    void alsoCame(const RecordedFrame& other, qint64 sleptNs) { look(other, sleptNs, periodMs_); }
    // Another session, or another run: the next reading has none before it.
    void forget() { *this = {}; }

private:
    void look(const RecordedFrame& reading, qint64 sleptNs, qint64 periodMs)
    {
        const auto now = reading.completedNs + sleptNs, last = std::exchange(lastNs_, now);
        const auto answering = std::clamp<qint64>(reading.completedNs - reading.startedNs, 0, answerNs);
        silent_ = silent_ || (last && now - last - answering > std::max(leastNs, 3 * periodMs * 1'000'000));
    }
    qint64 lastNs_ = 0, periodMs_ = -1; // of the last one that was recorded; -1 before the first as well
    bool silent_ = false;
};

} // namespace telemetry::recording
#endif
