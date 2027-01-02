/*
 * @file SessionLog.cpp
 * @brief What a TelemetrySession writes into its log by itself.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "SessionLog.hpp"
#include "TelemetrySession.hpp"
#include <Telemetry/UX/SessionProblems.hpp>
#include <Telemetry/UX/ValueReader.hpp>
#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <utility>

namespace telemetry::ux {
using integration::qt::ConnectionSession;

namespace {
const QString connectionKey = QStringLiteral("session.connection");
const QString missingKey = QStringLiteral("session.missing");

// "written · 2.6 s": how long, of what was seen under way.
QString timed(const QString& words, qint64 ms)
{
	return ms < LogModel::progressThresholdMs
	           ? words
	           : TelemetryLog::tr("%1 · %2 s").arg(words, QLocale().toString(double(ms) / 1000.0, 'f', 1));
}

// "not confirmed · the reply was lost, and it may have run": what comes after the verb.
QString whyOf(const QString& words)
{
	const auto dot = words.indexOf(QStringLiteral(" · "));
	return dot < 0 ? words : words.mid(dot + 3);
}
} // namespace

SessionLog::SessionLog(TelemetrySession& session, bool again, TelemetryLog* programs)
    : session_(session), again_(again && !programs), own_(programs ? nullptr : std::make_unique<TelemetryLog>()), log_(programs ? *programs : *own_),
      lost_(session, *log_.problems())
{
	lost_.follow(session.provider());
	if (programs)
		return;
	auto* connection = session.connection();
	there_ = connection->ready() || connection->filesOnly();
	named_ = there_;
	log_.lines()->setDevice(session.shownName());
	// Before the problems hear of it: a connection that is back is said as that, not as the end of a problem.
	connect(connection, &ConnectionSession::stateChanged, this, &SessionLog::look);
	connection_ = log_.follow(connection);
	connection_->setEndSaid(true);
	connect(&session, &TelemetrySession::stateChanged, this, &SessionLog::look);
	connect(&session, &TelemetrySession::deviceChanged, this, &SessionLog::name);
	connect(&session, &TelemetrySession::missingChanged, this, &SessionLog::missing);
	log_.follow(session.provider());
	if (again) {
		look();
		connect(log_.problems(), &ProblemsModel::fixAsked, this, [this](const QString& key) {
			if (key == connectionKey)
				(void)session_.open();
		});
	}
}

void SessionLog::say(int severity, const QString& text, const QString& key)
{
	LogEvent event;
	event.severity = severity;
	event.source = TelemetryLog::tr("Connection");
	event.text = text;
	event.key = key;
	log_.lines()->post(std::move(event));
}

void SessionLog::opening(const QString& where)
{
	say(Severity::Info, TelemetryLog::tr("Connecting to %1…").arg(where));
}

// Not before: as it begins, the session tells the state and the reason of the attempt before.
void SessionLog::opened()
{
	asked_ = !there_;
	look();
}

void SessionLog::refused(const QString& why)
{
	asked_ = false;
	say(Severity::Error, why);
}

void SessionLog::cancelled()
{
	asked_ = false;
	if (session_.trying())
		say(Severity::Info, TelemetryLog::tr("Connecting was cancelled"));
}

void SessionLog::look()
{
	const auto* connection = session_.connection();
	const bool there = connection->ready() || connection->filesOnly();
	auto* problems = log_.problems();
	const QPointer<SessionLog> alive(this);
	if (there) {
		asked_ = false;
		if (std::exchange(there_, true))
			return;
		// Of a device that comes and goes one line counts the breaks and says that it is back.
		named_ = connection_->repeats();
		if (named_)
			return log_.lines()->setDevice(session_.shownName());
		say(Severity::Info, TelemetryLog::tr("Connected"), QStringLiteral("connection:%1").arg(++connections_));
		name();
		return;
	}
	// Asked for by hand, and there is still no device: the problem that stands says it, but writes no line.
	if (asked_ && !connection->connecting()) {
		asked_ = false;
		if (problems->has(connectionKey))
			say(Severity::Error, session_.problem());
	}
	connection_->setTryingEvery(!session_.trying() ? 0 : session_.reconnectInterval() > 0 ? session_.reconnectInterval() : session_.triesAgain() ? SessionProblems::tryingApart : 0);
	// A device with another description would only be refused again.
	if (alive && again_)
		connection_->setAgainText(session_.refused() ? QString() : TelemetryLog::tr("Connect again"));
	if (!alive || !std::exchange(there_, false))
		return;
	if (connection->lastError().isEmpty() && !connection->recoveryRequired())
		say(Severity::Info, TelemetryLog::tr("Disconnected"));
	// What it lacked goes with it: nothing was put right.
	problems->withdraw(missingKey);
}

// It says its name a moment after it is connected: the same line has it then.
void SessionLog::name()
{
	const auto device = session_.shownName();
	if (device.isEmpty())
		return;
	const QPointer<SessionLog> alive(this);
	log_.lines()->setDevice(device);
	if (alive && there_ && !std::exchange(named_, true))
		say(Severity::Info, TelemetryLog::tr("Connected to %1").arg(device), QStringLiteral("connection:%1").arg(connections_));
}

void SessionLog::missing()
{
	const auto paths = session_.missing();
	auto* problems = log_.problems();
	if (paths.isEmpty())
		problems->resolve(missingKey);
	else
		problems->raise(missingKey, Severity::Warning, TelemetryLog::tr("Device"),
		                paths.size() == 1 ? TelemetryLog::tr("This device has no %1").arg(paths.front())
		                                  : TelemetryLog::tr("%L1 values of this window are not on this device").arg(paths.size()),
		                QString::fromLatin1(SessionProblems::scope), paths.size() == 1 ? QStringList{} : paths);
}

void SessionLog::wrote(const WriteNews& news)
{
	LogEvent event;
	event.result = news.outcome;
	event.source = TelemetryLog::tr("Field");
	event.kind = QStringLiteral("value");
	event.path = news.path;
	event.values = QStringLiteral("= ") + news.value;
	event.text = news.outcome == Outcome::None ? news.words : timed(news.words, news.tookMs);
	event.key = QStringLiteral("write:%1.%2").arg(serial_).arg(news.number);
	event.join = true;
	log_.lines()->post(std::move(event));
	if (news.lost)
		lost_.lost(TelemetryLog::tr("Field"), whyOf(news.words), {{1, news.path, QStringLiteral("= ") + news.value, {{news.path, news.value}}}});
	else if (news.outcome != Outcome::None && news.outcome != Outcome::Refused)
		lost_.sent(1, news.path);
}

void SessionLog::began(LoggedCall& call)
{
	call.number = ++calls_;
	call.begun.start();
	post(call, Outcome::None, call.command ? TelemetryLog::tr("executing…") : TelemetryLog::tr("calling…"), {});
}

void SessionLog::ended(const LoggedCall& call, Outcome outcome, const QString& words, const QString& answer, bool lost)
{
	const int category = call.command ? 2 : 3;
	const QPointer<SessionLog> alive(this);
	if (lost)
		lost_.lost(call.command ? TelemetryLog::tr("Command") : TelemetryLog::tr("Service"), whyOf(words), {{category, call.path, call.request, {}}}, call.asked);
	else if (call.number && outcome != Outcome::None && outcome != Outcome::Refused)
		lost_.sent(category, call.path, call.asked);
	if (!alive)
		return;
	const auto ms = call.begun.isValid() ? call.begun.elapsed() : 0;
	if (outcome == Outcome::Done && !call.command)
		post(call, outcome,
		     ms < LogModel::progressThresholdMs ? TelemetryLog::tr("called · %L1 ms").arg(ms) : timed(TelemetryLog::tr("called"), ms), answer);
	else
		post(call, outcome,
		     timed(outcome == Outcome::Done       ? TelemetryLog::tr("executed")
		           : outcome == Outcome::Accepted ? TelemetryLog::tr("accepted · not confirmed finished")
		                                          : words,
		           ms),
		     answer);
}

void SessionLog::post(const LoggedCall& call, Outcome outcome, const QString& words, const QString& answer)
{
	LogEvent event;
	event.result = outcome;
	event.source = call.command ? TelemetryLog::tr("Command") : TelemetryLog::tr("Service");
	event.kind = call.command ? QStringLiteral("command") : QStringLiteral("service");
	event.path = call.path;
	event.values = answer.isEmpty()         ? call.request
	               : call.request.isEmpty() ? QStringLiteral("→ ") + answer
	                                        : call.request + QStringLiteral(" → ") + answer;
	event.text = words;
	if (call.number)
		event.key = QStringLiteral("call:%1.%2").arg(serial_).arg(call.number);
	log_.lines()->post(std::move(event));
}

} // namespace telemetry::ux
