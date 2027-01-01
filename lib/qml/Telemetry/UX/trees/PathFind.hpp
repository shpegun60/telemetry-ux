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
 * nearest() is the second try, for a text that finds nothing: "mtrspd" is motor/Speed. Its rows are never mixed with those that
 * are found, and nobody takes one without choosing it: with phaseA/H3 and phaseB/H3 a near one among the right ones would be
 * taken for one of them.
 *
 * May still change.
 */
#ifndef TELEMETRY_UX_PATH_FIND_HPP
#define TELEMETRY_UX_PATH_FIND_HPP
#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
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

	// One that is near, by its place among the names, and where the typed letters stand in it: {start, length} each.
	struct Near {
		int at = 0;
		QVariantList runs;
	};
	// Those of the names, paths or plain words, that have the typed letters in their order with anything between, the nearest
	// first, `most` at the most. A letter that begins a segment or a word in a name (motorSpeed, motor_speed) counts more, and
	// so do letters side by side, and those in the name itself; of two alike the shorter one is first. "/" and "." are a
	// separator here too. Letters all over a long path are not near: what is much further than the first is left out.
	[[nodiscard]] static QList<Near> nearestOf(const QStringList& names, const QString& text, int most);
	// The same for QML: [{at, runs}].
	Q_INVOKABLE static QVariantList nearest(const QStringList& names, const QString& text, int most = 8);
};
} // namespace telemetry::ux
#endif
