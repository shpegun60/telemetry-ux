/*
 * @file TelemetryLog.hpp
 * @brief What happened in a program and what is wrong in it now: the log of a session, or one of the program's own.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   TelemetryLogPanel { log: dev.log }
 *   Button { text: "Start"; onClicked: { pump.execute(); dev.log.add("Started by hand") } }
 *
 *   session->log()->error("The pump runs dry", "Pump");     // C++, from any thread
 *
 * A TelemetrySession makes its own, with the connection's life, every write and every call of its elements and
 * of its panels in it. A program without a device, or one with something of its own to tell, declares a TelemetryLog.
 * It is in memory and ends with the program; one that wants a file writes it from added().
 *
 * May still change.
 */
#ifndef TELEMETRY_UX_TELEMETRY_LOG_HPP
#define TELEMETRY_UX_TELEMETRY_LOG_HPP
#pragma once
#include <Telemetry/UX/EventLog.hpp>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtQml/qqmlregistration.h>

namespace telemetry::integration::qt {
class ConnectionSession;
}

namespace telemetry::ux {
class DynamicConfiguratorProvider;
class RangeProblems;
class SessionProblems;

class TelemetryLog : public QObject {
	Q_OBJECT
	QML_ELEMENT
	// Every event, the newest first, as a model: for a ListView of one's own, text(), saveTo().
	Q_PROPERTY(telemetry::ux::LogModel* lines READ lines CONSTANT)
	// What is wrong now: count, errorCount, warningCount.
	Q_PROPERTY(telemetry::ux::ProblemsModel* problems READ problems CONSTANT)
public:
	explicit TelemetryLog(QObject* parent = nullptr);
	~TelemetryLog() override;

	LogModel* lines() { return &lines_; }
	ProblemsModel* problems() { return &problems_; }

	// A line of the program's own; how bad it is, is the name of the call. source says where from:
	// "Program" when it does not. From any thread; it is on the screen at the window's next turn, with
	// the time of the call. More lines than one are one event: the others are its list.
	Q_INVOKABLE void add(const QString& text, const QString& source = {});
	Q_INVOKABLE void warning(const QString& text, const QString& source = {});
	Q_INVOKABLE void error(const QString& text, const QString& source = {});

	// For a program in C++ that has its connection and its provider already: the connection's problems from now
	// on, and the writes, the calls and the values out of their range of the provider's panels. The
	// lines "Connected" and "Disconnected" are the program's. A TelemetrySession does all of it itself.
	SessionProblems* follow(integration::qt::ConnectionSession* connection);
	void follow(DynamicConfiguratorProvider* provider);

Q_SIGNALS:
	// Once for every event, an operation when it has ended: number, time, timeText, severity, source, kind,
	// path, values, text, detail and line, as the model's roles.
	void added(const QVariantMap& line);

private:
	void say(int severity, const QString& text, const QString& source);

	LogModel lines_;
	ProblemsModel problems_;
	RangeProblems* ranges_ = nullptr;
};

} // namespace telemetry::ux
#endif
