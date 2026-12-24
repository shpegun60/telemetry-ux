// What is recorded of a device's values: their description as the device declares
// them, and a completed read as a recording holds it. One place for the Telemetry
// Client's Watchlist recording and for TelemetryRecorder. MIT.
#ifndef TELEMETRY_UX_RECORDED_VALUES_HPP
#define TELEMETRY_UX_RECORDED_VALUES_HPP
#pragma once
#include <Telemetry/Recording/RecordingStore.hpp>
#include <Telemetry/UX/WatchFrame.hpp>
#include <Telemetry/UX/WatchLeaves.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <optional>

namespace telemetry::ux {

struct RecordedValue {
    recording::RecordedField field;
    WatchValueType type; // what a frame's row of it must be
};

// Describes values of one device, each by its series (WatchKey: a whole Field's
// id, or a value's inside one) and its path; nothing for one that is no number,
// bool or enum. The names of enums share one bounded budget, so one of these is
// made for a session's values and no more.
class RecordedValues {
public:
    explicit RecordedValues(const integration::qt::ConnectionStorage& device);
    std::optional<RecordedValue> describe(quint64 series, const QString& path);

private:
    const integration::qt::ConnectionStorage& device_;
    WatchLeaves leaves_;
    // A quarter of what a session's description may weigh: the rest stays for the paths.
    qsizetype enumBudget_ = qsizetype(recording::recordingDescriptionBytes / 4);
};

// A completed read, its rows in their order with their exact bytes; sequence
// and session as the frame's and the caller's.
recording::RecordedFrame recordedFrame(const WatchFrame& frame, qint64 session);

} // namespace telemetry::ux
#endif
