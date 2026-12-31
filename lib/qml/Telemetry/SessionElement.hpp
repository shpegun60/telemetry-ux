/*
 * @file SessionElement.hpp
 * @brief What every element over a TelemetrySession is: about one session, and with one life.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The same for TelemetryField, TelemetryArray, TelemetryCommand, TelemetryService,
 * TelemetryTraces and TelemetryRecorder, and held for all of them by
 * tests/qml_life:
 *
 *   - What hears an element's signal may do anything: destroy that element,
 *     another one or the session, move it to another path or another session.
 *     Everything of a change is set before the first of its signals.
 *   - What a device brings is told from a turn of the event loop of its own,
 *     never from inside the session's work. Only what a program does itself - a
 *     property set, a method called - may tell before it returns.
 *   - A session destroyed is a connection that ended for good: session is null,
 *     nothing goes on saying it is available, writable, busy or recording, and
 *     what was read last stays, as it does while a device is away. A session
 *     taken away, or another path, takes it along.
 */
#ifndef TELEMETRY_UX_SESSION_ELEMENT_HPP
#define TELEMETRY_UX_SESSION_ELEMENT_HPP
#pragma once
#include "TelemetrySession.hpp"
#include <QtCore/QPointer>
#include <QtCore/QStringList>

namespace telemetry::ux {

class SessionElement : public QObject {
	Q_OBJECT
	QML_ANONYMOUS
	Q_PROPERTY(telemetry::ux::TelemetrySession* session READ session WRITE setSession NOTIFY
	               sessionChanged)
public:
	~SessionElement() override;
	TelemetrySession* session() const;
	void setSession(TelemetrySession* session);

Q_SIGNALS:
	void sessionChanged();

protected:
	explicit SessionElement(QObject* parent);
	// session() is another one now, or none: the element turns to it. What it
	// had of the one before is nobody's, and its connections are off already.
	virtual void moved() = 0;
	// The session was destroyed under it, a turn ago, and its readers with it.
	virtual void lost() = 0;
	// Of the paths it names, those the device connected now has nothing for:
	// the session's missing. None when all are there, or no device is.
	void lacks(const QStringList& paths);
	// What this element did broke off with the connection and goes on when the device is back: the
	// session looks for it, where its program wants that (TelemetrySession::reconnect).
	void wants(bool device);
	// Why nothing can be had of a device while none is connected, in words.
	QString absence() const;

private:
	QPointer<TelemetrySession> session_;
	bool lacking_ = false, wanting_ = false;
};

} // namespace telemetry::ux
#endif
