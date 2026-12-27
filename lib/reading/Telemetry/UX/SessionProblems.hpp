/*
 * @file SessionProblems.hpp
 * @brief The connection's problems, kept in a ProblemsModel while they last.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The one adapter between a ConnectionSession and Problems, so nothing about
 * the connection is reported twice:
 * - "session.connection" (error): opening or using the connection failed;
 *   resolved when the device answers again, including in files-only mode.
 *   While it is being made again it keeps its reason, until there is another.
 * - "session.limitation" (warning): files only - no descriptor, or one this
 *   program cannot use - in the session's own words.
 * - "session.identity" (warning): the identity file could not be read.
 * - "session.unsolicited" (warning, SUB-2): the device sent values no
 *   subscription of this connection asked for, with how many times; its
 *   words follow the count at most four times a second.
 * All of scope "device": closing a working connection deliberately clears
 * them. A recorded failure or recovery obligation remains until reconnect.
 */
#ifndef TELEMETRY_UX_SESSION_PROBLEMS_HPP
#define TELEMETRY_UX_SESSION_PROBLEMS_HPP
#pragma once

#include <Telemetry/UX/EventLog.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

namespace telemetry::ux {
class SessionProblems final : public QObject {
	Q_OBJECT
public:
	SessionProblems(integration::qt::ConnectionSession* session, ProblemsModel* problems, QObject* parent = nullptr);

	static constexpr const char* scope = "device";
	// Why there is no connection, in words for a person: lastError(), but for the one that tells a
	// program what to call, when it tries again by itself and meets another device. May still change.
	static QString reason(const integration::qt::ConnectionSession& session);
	static bool anotherDevice(const integration::qt::ConnectionSession& session);
	// How long the count of unsolicited pushes may lag behind the session.
	static constexpr int unsolicitedEveryMs = 250;

	// How often the connection is made again by itself, in milliseconds, as long as it is; 0, as it
	// begins: it is not. The problem then says so. May still change.
	void setTryingEvery(int milliseconds);
	// The link of the problem that makes the connection again, "Connect again", there while nobody
	// tries by himself, or where that only waits for the device that went; ProblemsModel::fixAsked() says that it was pressed. "", as it begins: none.
	// May still change.
	void setAgainText(const QString& words);
	// Whoever keeps the log says himself that the connection is there, or is given up: its problem
	// then leaves without a line of its own. May still change.
	void setEndSaid(bool said);

private:
	void update();
	void raiseConnection();
	void offerAgain();

	QPointer<integration::qt::ConnectionSession> session_;
	QPointer<ProblemsModel> problems_;
	QTimer unsolicitedLater_;
	// Why there is no connection, while there is none; and what is said beside it.
	QString why_, againText_;
	int tryingEvery_ = 0;
	bool endSaid_ = false;
};
} // namespace telemetry::ux
#endif
