/*
 * @file RecordingStop.hpp
 * @brief What stopped a recording that nobody stopped, for the file and for a person.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_RECORDING_STOP_HPP
#define TELEMETRY_RECORDING_STOP_HPP
#pragma once
#include <Telemetry/Recording/RecordingStore.hpp>
#include <QtCore/QString>

namespace telemetry::ux {

// A recording that the disk stopped is tried again every retryMs, as the same run: a night is long, and the backup that had
// the file is over in a minute. TelemetryRecorder does so, and a recorder of a program's own has here what to write and to
// say. May still change.
struct RecordingStop {
	static constexpr int retryMs = 10000;

	// The reason of the session that comes after it (RecordedSession::reason), "stopped:full", which the list of runs has
	// in words. Empty where it was not the disk: another writer has the file, or it is none of this kind, as `error` says.
	QString kind;
	// Inside a sentence, "the disk is full"; and what to do, a sentence.
	QString words, advice;

	// Of a store that failed. written: the run is in the file already.
	static RecordingStop of(const recording::RecordingStore::Progress& progress, const QString& file, bool written);
	// The queue was full (RecordingStore::Submission::RetainedAtCapacity).
	static RecordingStop slow();
};

} // namespace telemetry::ux
#endif
