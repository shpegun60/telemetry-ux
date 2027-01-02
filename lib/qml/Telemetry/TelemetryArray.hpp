/*
 * @file TelemetryArray.hpp
 * @brief A whole array of the device, read at once: samples of a signal, the lines of a spectrum.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   TelemetryArray { id: wave; session: dev; path: "scope/Samples"; interval: 200 }
 *   TelemetryArrayPlot { array: wave; step: 1 / 31250; stepUnit: "s" }
 *
 * One reading is one request, so its numbers are what the device gave in one
 * answer. That they belong together is the device's to see to: a getter that
 * copies a finished frame, not the buffer a conversion is filling.
 *
 * Arrays on one path are read once for all of them, at the shortest interval
 * asked, and never faster than the device answers. One array of a session is on
 * its way at a time, and after it the line is left to what else is read for as
 * long as it took: on a slow line an array is the longest thing there is.
 */
#ifndef TELEMETRY_UX_TELEMETRY_ARRAY_HPP
#define TELEMETRY_UX_TELEMETRY_ARRAY_HPP
#pragma once
#include "SessionElement.hpp"
#include <Telemetry/UX/Status.hpp>
#include <telemetry/type/WireTypes.hpp>
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QVariant>
#include <cstdint>
#include <functional>
#include <optional>

namespace telemetry::ux {
class ArrayReader;

class TelemetryArray : public SessionElement {
	Q_OBJECT
	QML_ELEMENT
	// An array of numbers: a Field, or an array inside one ("scope/Frame.samples").
	Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
	// In milliseconds.
	Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY intervalChanged)
	// Whether it is asked for; on by default. Off, what was read last stays, as
	// it was then: a snapshot being looked at, a page not in sight.
	// May still change.
	Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
	// The last reading is good and of this connection; if not, problem says why.
	Q_PROPERTY(bool available READ available NOTIFY availableChanged)
	Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
	Q_PROPERTY(telemetry::ux::states::Status status READ status NOTIFY statusChanged)
	// The last reading, kept while there is nothing newer. An integer past 2^53
	// is rounded, a bool is 0 or 1, an enum its code.
	Q_PROPERTY(QList<double> values READ values NOTIFY valuesChanged)
	Q_PROPERTY(int count READ count NOTIFY countChanged)
	// When the answer with them came, on this computer's clock; invalid before
	// the first. May still change.
	Q_PROPERTY(QDateTime readAt READ readAt NOTIFY valuesChanged)
	// What the device declares for its numbers: "" and undefined for nothing.
	Q_PROPERTY(QString unit READ unit NOTIFY unitChanged)
	Q_PROPERTY(QVariant low READ low NOTIFY rangeChanged)
	Q_PROPERTY(QVariant high READ high NOTIFY rangeChanged)
public:
	explicit TelemetryArray(QObject* parent = nullptr);
	~TelemetryArray() override;

	QString path() const;
	void setPath(const QString& path);
	int interval() const;
	void setInterval(int milliseconds);
	bool active() const;
	void setActive(bool active);
	bool available() const;
	QString problem() const;
	Status status() const;
	const QList<double>& values() const;
	int count() const;
	QString unit() const;
	QVariant low() const;
	QVariant high() const;
	QDateTime readAt() const;
	// A number as text with every digit, as the panels write one; "" past the
	// last. May still change.
	Q_INVOKABLE QString textAt(int index) const;

Q_SIGNALS:
	void pathChanged();
	void intervalChanged();
	// May still change.
	void activeChanged();
	void availableChanged();
	void problemChanged();
	void statusChanged();
	// For every reading, the same numbers again too.
	void valuesChanged();
	void countChanged();
	void unitChanged();
	void rangeChanged();

private:
	friend class ArrayReader;
	friend class TelemetryArrayView;
	struct State {
		bool available = false;
		Status status = Status::Idle;
		QString problem, unit;
		QVariant low, high;
		QList<double> values;
		// The same as they came, for their text.
		QByteArray bytes;
		quint32 width = 0;
		ScalarCode code = ScalarCode::Bool;
		// A number as it is drawn with so many digits after the point as the device says; none where it says nothing.
		std::function<QString(std::uint64_t)> drawn;
		QDateTime readAt;
		quint64 reading = 0;
	};
	std::optional<std::uint64_t> bitsAt(int index) const;
	// The number for a cursor; "" where the device says nothing of its digits.
	QString drawnAt(int index) const;
	void moved() override;
	void lost() override;
	void join();
	void leave();
	void take(const State& state, bool moved = false);
	// The same while it is not active: what it shows stays, the device's going
	// and coming back is told.
	void rest(const State& state);

	QPointer<ArrayReader> reader_;
	QString path_;
	State state_;
	int interval_ = 500;
	bool active_ = true;
};

} // namespace telemetry::ux
#endif
