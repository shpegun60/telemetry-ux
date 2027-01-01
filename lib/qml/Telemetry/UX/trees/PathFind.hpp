/*
 * @file PathFind.hpp
 * @brief Finding in a plain list of paths as the Device tree and the "+ Add" rows find.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * A list of values has no groups among its rows, so a text that names a group means the values in it: "device" finds
 * device/Config.Gain, as the tree opens the group it found. Otherwise the rule is TreeFilter::findIn()'s: "/" and "." are one
 * separator, and the segments of the text stand in those of a path in order, with gaps, the last one in the value's own name:
 * "metrology / harm.H3" finds metrology/harmonics/phaseA/H3.
 *
 *   readonly property var found: PathFind.rows(paths, filter.text).map(at => paths[at])
 *
 * May still change.
 */
#ifndef TELEMETRY_UX_PATH_FIND_HPP
#define TELEMETRY_UX_PATH_FIND_HPP
#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {
class PathFind : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON
public:
	using QObject::QObject;
	// Which of the paths the text finds, by their places: the one it names whole, those whose name begins with its last
	// segment, those that have it further on, and then the values of the groups it finds; each in their own order. Every one
	// for a text without a segment.
	Q_INVOKABLE static QList<int> rows(const QStringList& paths, const QString& text);
};
} // namespace telemetry::ux
#endif
