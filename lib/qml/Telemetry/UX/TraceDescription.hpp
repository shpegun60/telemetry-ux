// What a device says of a plotted value, told to its traces: the unit for the
// chips and Measure (VL-1), the range for the chip that marks a reading past it
// (VL-3f), an enum's names for its lane (LP-1d). One place for the Plot and for a
// plot declared in QML. Not installed. MIT.
#pragma once
#include "SchemaText.hpp"
#include "WatchTraces.hpp"
#include <QtCore/QModelIndex>

namespace telemetry::ux {
// row: the value's row in a WatchlistModel. True for a state, a bool or an enum,
// which is drawn in a lane.
bool describeTrace(WatchTraces& traces, const QString& path, const QModelIndex& row, const runtime::RuntimeSchema& schema);
} // namespace telemetry::ux
