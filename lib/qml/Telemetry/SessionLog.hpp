/*
 * @file SessionLog.hpp
 * @brief What a TelemetrySession writes into its log by itself; not installed.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * - One line for each connection that is made, with the device's name in it once it has said it, and one for
 *   each that ends. One that is lost is a problem; while the session tries again it is one line, not one for
 *   each attempt.
 * - What the elements name and the device does not have, as a problem.
 * - Each write and each call of the elements: quick writes of one value join, a refusal never does.
 * - What of all this was sent and not answered, as problems until each is settled (LostChanges).
 */
#ifndef TELEMETRY_UX_SESSION_LOG_HPP
#define TELEMETRY_UX_SESSION_LOG_HPP
#pragma once
#include "LostChanges.hpp"
#include "TelemetryLog.hpp"
#include <Telemetry/UX/Status.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <memory>

namespace telemetry::ux {
class TelemetrySession;
struct WriteNews;

// A call from its being made to its end.
struct LoggedCall {
	bool command = true;
	QString path, request;
	quint64 number = 0;
	QElapsedTimer begun;
	// A person was asked about what may have run already, and sent it.
	bool asked = false;
};

class SessionLog final : public QObject {
public:
	// again: open() of this session makes the connection anew, so its problem has the link. programs: the log of a
	// program that has a connection of its own and says itself what becomes of it; only the elements' writes and
	// calls go in then.
	SessionLog(TelemetrySession& session, bool again, TelemetryLog* programs);

	TelemetryLog& log() { return log_; }
	// A provider whose panels may lose an answer, too: its lines are in the log already.
	void follow(DynamicConfiguratorProvider* provider) { lost_.follow(provider); }
	// Why this Command or Service may have run on this device already, in words; "" for none.
	QString mayHaveRun(bool command, const QString& path) const { return lost_.repeatWords({{command ? 2 : 3, path}}); }
	// open() begins: where the device is. And has begun: how it ends is said, whatever stood there before.
	void opening(const QString& where);
	void opened();
	// It could not even begin; or close() was called while it was being tried.
	void refused(const QString& why);
	void cancelled();
	void wrote(const WriteNews& news);
	void began(LoggedCall& call);
	// words: "refused · ...", or how else it was not done or is not known; not looked at when it was.
	// lost: it was sent, and the answer that somebody waited for never came.
	void ended(const LoggedCall& call, Outcome outcome, const QString& words, const QString& answer = {}, bool lost = false);

private:
	void look();
	void name();
	void missing();
	void say(int severity, const QString& text, const QString& key = {});
	void post(const LoggedCall& call, Outcome outcome, const QString& words, const QString& answer);

	// Of all sessions: two of them may write into one log.
	static inline quint64 sessions = 0;
	const quint64 serial_ = ++sessions;
	TelemetrySession& session_;
	const bool again_;
	const std::unique_ptr<TelemetryLog> own_;
	TelemetryLog& log_;
	LostChanges lost_;
	SessionProblems* connection_ = nullptr;
	// asked_: open() was called, and nothing has come of it yet.
	bool there_ = false, named_ = false, asked_ = false;
	quint64 connections_ = 0, calls_ = 0;
};

} // namespace telemetry::ux
#endif
