/*
 * @file TelemetryArrayStep.hpp
 * @brief What one step of an array is, as a person types it: "0.1 ms", "50 Hz".
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   TelemetryArrayStep { id: typed; text: field.text }
 *   TelemetryArrayPlot { array: wave; step: typed.step; stepUnit: typed.unit }
 *
 * A device does not say how far apart the numbers of its array are, nor in
 * what: the time between two samples, the width of a spectrum's line. The
 * person who knows types it. May still change.
 */
#ifndef TELEMETRY_UX_TELEMETRY_ARRAY_STEP_HPP
#define TELEMETRY_UX_TELEMETRY_ARRAY_STEP_HPP
#pragma once
#include "TelemetryArray.hpp"

namespace telemetry::ux {

class TelemetryArrayStep : public QObject {
	Q_OBJECT
	QML_ELEMENT
	// A number or a fraction, and its unit: "0.1 ms", "1/6400 s", "50 Hz", "2".
	// Empty: nothing is known of it.
	Q_PROPERTY(QString text READ text WRITE setText NOTIFY changed)
	// Whether the text says a step; problem says in words why it does not, and
	// is "" for an empty one.
	Q_PROPERTY(bool known READ known NOTIFY changed)
	Q_PROPERTY(QString problem READ problem NOTIFY changed)
	// For a plot: the step in the unit without its prefix, 0.0001 and "s". 1 and
	// "" while the step is not known: a number stands at its place in the array.
	Q_PROPERTY(double step READ step NOTIFY changed)
	Q_PROPERTY(QString unit READ unit NOTIFY changed)
public:
	explicit TelemetryArrayStep(QObject* parent = nullptr);

	QString text() const;
	void setText(const QString& text);
	bool known() const;
	QString problem() const;
	double step() const;
	QString unit() const;
	// Where a number of the array stands, in the unit as it was typed: "12.8".
	Q_INVOKABLE QString placeText(int index) const;
	// The array's last reading for a spreadsheet: a title line, then the place
	// and the value of each number, a tab between.
	Q_INVOKABLE QString table(const telemetry::ux::TelemetryArray* array) const;

Q_SIGNALS:
	void changed();

private:
	void read();

	QString text_, problem_, unit_, writtenUnit_;
	double step_ = 1, over_ = 1, under_ = 1;
	bool known_ = false;
};

} // namespace telemetry::ux
#endif
