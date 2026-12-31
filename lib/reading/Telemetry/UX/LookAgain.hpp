/*
 * @file LookAgain.hpp
 * @brief When a connection that is gone is asked for again: after a pause of 1, 2, 5 and 10 seconds, and of ten from then on.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_UX_LOOK_AGAIN_HPP
#define TELEMETRY_UX_LOOK_AGAIN_HPP
#pragma once
#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

namespace telemetry::ux {

// Whoever lost a connection and wants it back calls start(); each time one is to be asked for, due() says so, and
// whoever hears it opens the connection as he did before. It ends by itself once a device is there, and with stop().
// The first try is soon, for a cable is often put back at once, and the later ones are far apart, for a device that is
// off is off for hours; each pause begins with the end of the try before, which takes some ten seconds itself where nobody
// answers. One that comes and goes does not begin the row anew: only a connection that held for as long as
// the longest pause does, so that nothing that begins with a connection begins more often than that.
//
// Nothing is sent from here, and nothing that was sent is sent again. One per ConnectionSession, made by its owner and
// destroyed before it. TelemetrySession::reconnect is this; a program that opens its connections itself has it here.
// May still change.
class LookAgain : public QObject {
	Q_OBJECT
	Q_PROPERTY(bool looking READ looking NOTIFY lookingChanged)
public:
	static constexpr int longestMs = 10000;

	explicit LookAgain(integration::qt::ConnectionSession* session, QObject* parent = nullptr);

	// One pause for all tries, in milliseconds; 0, as it begins: they grow apart.
	void setEvery(int milliseconds);
	[[nodiscard]] int every() const noexcept;
	Q_INVOKABLE void start();
	Q_INVOKABLE void stop();
	// From start() until there is a device or stop(): it does not come and go with each try.
	[[nodiscard]] bool looking() const noexcept;
	// Of the tries since a connection last held.
	[[nodiscard]] static int pauseBefore(int tries) noexcept;

Q_SIGNALS:
	void due();
	void lookingChanged();

private:
	void follow();
	void wait();

	QPointer<integration::qt::ConnectionSession> session_;
	QTimer next_;
	QElapsedTimer since_;
	int every_ = 0, tries_ = 0;
	bool looking_ = false, there_ = false;
};

} // namespace telemetry::ux
#endif
