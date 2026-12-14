/*
 * @file TelemetryField.hpp
 * @brief One value of the device by its path, for a widget of one's own.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   TelemetryField { id: voltage; session: dev; path: "measure/Voltage" }
 *   Label { text: voltage.available ? voltage.text + " " + voltage.unit : "–" }
 *   Slider { value: gain.wanted ?? 0; onMoved: gain.write(value) }
 *
 * Every TelemetryField of a session is read by one reader, in the device's
 * grouped reads: a hundred widgets are a few requests, a path two of them show
 * is read once, and one whose widget is destroyed - by a Loader, a Repeater, a
 * page left - is read no more; hidden alone, it is. The path
 * is the one every panel shows and copies; a value inside a struct or an array
 * too ("device/Config.gain", "data/Samples[3]").
 *
 * Each property tells of its own change only: a control that holds a place or a
 * text of the person's is not set back by something else about the value.
 */
#ifndef TELEMETRY_UX_TELEMETRY_FIELD_HPP
#define TELEMETRY_UX_TELEMETRY_FIELD_HPP
#pragma once
#include "TelemetrySession.hpp"
#include <QtCore/QPointer>
#include <QtCore/QVariant>

namespace telemetry::ux {
class SessionReader;

class TelemetryField : public QObject {
	Q_OBJECT
	QML_ELEMENT
	Q_PROPERTY(telemetry::ux::TelemetrySession* session READ session WRITE setSession NOTIFY sessionChanged)
	Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
	// How often it is read, in milliseconds; 0, as the session's fieldInterval.
	// Read once for everyone who shows it, at the shortest interval asked.
	Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY intervalChanged)
	// The last reading is good and of this connection. False: text and value
	// keep what was read last, and problem says why there is nothing newer.
	Q_PROPERTY(bool available READ available NOTIFY availableChanged)
	// The value in words: every digit of a number, "true", an enum's name; ""
	// before the first reading.
	Q_PROPERTY(QString text READ text NOTIFY textChanged)
	// A number, a bool, or an enum's code; undefined before the first reading
	// and for a 64-bit integer past what a number holds exactly - text has it.
	Q_PROPERTY(QVariant value READ value NOTIFY valueChanged)
	// What a control shows: what was last asked with write(), until the device
	// has it and it is read back; the device's value otherwise. A slider bound
	// to value would be pulled back by every reading while it moves. A write
	// the device or this session refuses tells it again: the control returns.
	Q_PROPERTY(QVariant wanted READ wanted NOTIFY wantedChanged)
	// What the device declares: its unit (""), its range (undefined), and
	// whether the reading is past it.
	Q_PROPERTY(QString unit READ unit NOTIFY unitChanged)
	Q_PROPERTY(QVariant low READ low NOTIFY rangeChanged)
	Q_PROPERTY(QVariant high READ high NOTIFY rangeChanged)
	Q_PROPERTY(bool outOfRange READ outOfRange NOTIFY outOfRangeChanged)
	Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
	// The device takes it and the session allows changes (allowChanges).
	Q_PROPERTY(bool writable READ writable NOTIFY writableChanged)
	// A write waits, runs, or was made and is not read back yet: once false,
	// value is the device's after it. And why the last one was not made, ""
	// when it was.
	Q_PROPERTY(bool writing READ writing NOTIFY writingChanged)
	Q_PROPERTY(QString writeProblem READ writeProblem NOTIFY writeProblemChanged)
public:
	explicit TelemetryField(QObject* parent = nullptr);
	~TelemetryField() override;

	TelemetrySession* session() const;
	void setSession(TelemetrySession* session);
	QString path() const;
	void setPath(const QString& path);
	int interval() const;
	void setInterval(int milliseconds);
	bool available() const;
	QString text() const;
	QVariant value() const;
	QVariant wanted() const;
	QString unit() const;
	QVariant low() const;
	QVariant high() const;
	bool outOfRange() const;
	QString problem() const;
	bool writable() const;
	bool writing() const;
	QString writeProblem() const;

	// Writes a number, a bool, an enum's name or code, or a text as a panel
	// takes it, then reads it back. Writes go one after another; of several to
	// one path only the newest waits, so a slider may call it as it moves.
	// False, with writeProblem saying why, when nothing will be sent.
	Q_INVOKABLE bool write(const QVariant& value);

Q_SIGNALS:
	void sessionChanged();
	void pathChanged();
	void intervalChanged();
	void availableChanged();
	void textChanged();
	void valueChanged();
	void wantedChanged();
	void unitChanged();
	void rangeChanged();
	void outOfRangeChanged();
	void problemChanged();
	void writableChanged();
	void writingChanged();
	void writeProblemChanged();

private:
	friend class SessionReader;
	struct State {
		bool available = false, outOfRange = false, writable = false, writing = false;
		QString text, unit, problem, writeProblem;
		QVariant value, wanted, low, high;
	};

	void attach();
	void detach();
	void take(const State& state);

	QPointer<TelemetrySession> session_;
	QPointer<SessionReader> reader_;
	QString path_;
	int interval_ = 0;
	State state_;
};

} // namespace telemetry::ux
#endif
