// Local paths as recordings are kept under: one place for links and
// for names past MAX_PATH. MIT.
#ifndef TELEMETRY_RECORDING_LOCAL_PATH_HPP
#define TELEMETRY_RECORDING_LOCAL_PATH_HPP
#pragma once

#include <QtCore/QString>

namespace telemetry::recording {
// Whether path, or any folder above it, is a symbolic link, a junction, a
// shortcut or an alias: a recording never passes one.
bool linkedComponent(const QString& path);

// A folder may lie deeper than Windows' MAX_PATH (260). Qt's file APIs reach
// it; SQLite and QLockFile's unlock need this name (LocalPath.cpp says why).
// Hand it only to SQLite and QLockFile; show and compare the plain path.
QString extendedLengthPath(const QString& path);

// Whether file names a database inside a folder and nowhere else:
// "measurements.sqlite", "2026/pump 3.sqlite"; no "..", no empty or absolute
// part, nothing Windows takes for another file. A host that keeps its recordings
// in a layout of its own checks that itself, before.
bool databaseName(const QString& file);
} // namespace telemetry::recording
#endif
