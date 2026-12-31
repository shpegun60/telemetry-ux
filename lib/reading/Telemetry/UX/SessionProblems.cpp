/*
 * @file SessionProblems.cpp
 * @brief The connection's problems, kept in a ProblemsModel while they last.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "SessionProblems.hpp"
#include <QtCore/QDateTime>
#include <QtCore/QLocale>
#include <utility>

namespace telemetry::ux {
namespace qt = integration::qt;

namespace {
const QString connectionKey = QStringLiteral("session.connection");

// It broke off in the middle of a request, and is to go on there and nowhere else until a person says so.
bool waitsForTheLast(const qt::ConnectionSession& session)
{
	return session.recoveryRequired() && session.lastError().contains(QLatin1String("giveUpRecovery()"));
}
} // namespace

SessionProblems::SessionProblems(qt::ConnectionSession* session, ProblemsModel* problems, QObject* parent)
    : QObject(parent), session_(session), problems_(problems)
{
	unsolicitedLater_.setSingleShot(true);
	unsolicitedLater_.setInterval(unsolicitedEveryMs);
	connect(&unsolicitedLater_, &QTimer::timeout, this, &SessionProblems::update);
	if (session_) {
		connect(session_, &qt::ConnectionSession::stateChanged, this, &SessionProblems::update);
		connect(session_, &qt::ConnectionSession::identityChanged, this, &SessionProblems::update);
		// A device may send such pushes many times a second: the words
		// follow the count, not every push.
		connect(session_, &qt::ConnectionSession::unsolicitedPushed, this, [this] {
			if (!unsolicitedLater_.isActive())
				unsolicitedLater_.start();
		});
	}
	update();
}

QString SessionProblems::reason(const qt::ConnectionSession& session)
{
	// Of the address alone: nobody has looked which device is there.
	return waitsForTheLast(session) ? tr("This is not where the connection was that broke off. To connect here, press Connect.") : session.lastError();
}

void SessionProblems::setTryingEvery(int milliseconds)
{
	if (std::exchange(tryingEvery_, milliseconds) != milliseconds && !why_.isEmpty() && problems_)
		raiseConnection();
}

void SessionProblems::setAgainText(const QString& words)
{
	if (std::exchange(againText_, words) != words && !why_.isEmpty() && problems_)
		offerAgain();
}

void SessionProblems::offerAgain()
{
	problems_->offer(connectionKey, tryingEvery_ != 0 && !(session_ && waitsForTheLast(*session_)) ? QString{} : againText_);
}

void SessionProblems::setEndSaid(bool said)
{
	endSaid_ = said;
}

void SessionProblems::raiseConnection()
{
	auto words = why_;
	if (tryingEvery_ != 0) {
		if (!words.endsWith(QLatin1Char('.')))
			words += QLatin1Char('.');
		words = tryingEvery_ > 0 ? tr("%1 Trying again every %2 s.").arg(words, QLocale().toString(tryingEvery_ / 1000.0))
		                         : tr("%1 Trying again by itself.").arg(words);
	}
	const QPointer<SessionProblems> alive(this);
	const auto raise = repeats() ? &ProblemsModel::raiseSaid : &ProblemsModel::raise;
	(problems_->*raise)(connectionKey, Severity::Error, tr("Connection"), words, QString::fromLatin1(scope), {});
	if (alive && problems_ && !againText_.isEmpty())
		offerAgain();
}

// The device was there and is gone, and nobody asked for that.
void SessionProblems::broke()
{
	goneAt_ = QDateTime::currentDateTime();
	if (breaks_ == 0 || !back_.isValid() || back_.hasExpired(spellMs)) {
		breaks_ = 1;
		spellSince_ = goneAt_;
		++spell_;
		return;
	}
	++breaks_;
	sayBreaks({});
}

void SessionProblems::sayBreaks(const QString& ending)
{
	auto* log = problems_ ? problems_->log() : nullptr;
	if (!log)
		return;
	LogEvent event;
	event.severity = Severity::Warning;
	event.source = tr("Connection");
	event.text = tr("The connection broke off %1 times since %2, the last at %3.")
	                 .arg(QString::number(breaks_), spellSince_.toString(QStringLiteral("HH:mm:ss")), goneAt_.toString(QStringLiteral("HH:mm:ss"))) +
	             ending;
	event.key = QStringLiteral("connection.breaks:%1.%2").arg(quintptr(this), 0, 16).arg(spell_);
	log->post(std::move(event));
}

void SessionProblems::update()
{
	const QPointer<SessionProblems> alive(this);
	const auto session = session_;
	const auto problems = problems_;
	if (!session || !problems)
		return;
	if (const bool there = session->ready() || session->filesOnly(); there != there_) {
		there_ = there;
		if (!there)
			session->lastError().isEmpty() && !session->recoveryRequired() ? void(breaks_ = 0) : broke();
		else if (breaks_ > 0) {
			back_.start();
			if (repeats())
				sayBreaks(tr(" It is back after %1 s.").arg(QLocale().toString(double(goneAt_.msecsTo(QDateTime::currentDateTime())) / 1000, 'f', 1)));
		}
	}
	const auto device = QString::fromLatin1(scope);
	const bool ready = session->ready() || session->filesOnly();
	const bool recovery = session->recoveryRequired();
	const auto why = reason(*session);
	// Files-only connections have no same-peer recovery obligation even when
	// their link fails. The recorded error distinguishes that failure from
	// closing a working connection deliberately.
	const bool failed = !ready && !session->connecting() && !why.isEmpty();
	if (!ready && !session->connecting() && !recovery && !failed) {
		why_.clear();
		// It is given up, and not put right: there is still no connection.
		problems->withdraw(connectionKey);
		// Where the end is said by another, what was wrong with the device goes with it, too.
		if (alive && problems && endSaid_)
			for (const auto& key : {connectionKey, QStringLiteral("session.limitation"), QStringLiteral("session.identity"), QStringLiteral("session.unsolicited")})
				if (alive && problems)
					problems->withdraw(key);
		if (alive && problems)
			problems->resolveScope(device);
		return;
	}
	if (failed || (recovery && !session->connecting())) {
		// The session forgets its reason with each new attempt, and has none for one that
		// was stopped: what is known goes on being said until there is another.
		if (!why.isEmpty())
			why_ = why;
		else if (why_.isEmpty())
			why_ = tr("Connection dropped.");
		raiseConnection();
	} else if (ready) {
		why_.clear();
		endSaid_ || repeats() ? problems->withdraw(connectionKey) : problems->resolve(connectionKey);
	}
	// Model publication calls the host synchronously. It can close this
	// adapter, the connection or Problems; later stages need live objects and
	// fresh session facts when that publication also changed the connection.
	if (!alive || !session || !problems)
		return;
	const auto limitationKey = QStringLiteral("session.limitation");
	if (session->filesOnly() && session->limitation() != qt::ConnectionSession::Limitation::None)
		problems->raise(limitationKey, Severity::Warning, tr("Device"), session->limitationText(), device);
	else if (session->ready() || session->filesOnly())
		problems->resolve(limitationKey);
	if (!alive || !session || !problems)
		return;
	const auto identityKey = QStringLiteral("session.identity");
	if (const auto problem = session->identityProblem(); !problem.isEmpty())
		problems->raise(identityKey, Severity::Warning, tr("Device"), problem, device);
	else
		problems->resolve(identityKey);
	if (!alive || !session || !problems)
		return;
	const auto unsolicitedKey = QStringLiteral("session.unsolicited");
	if (const auto count = session->unsolicitedPushes(); count > 0 && session->ready())
		problems->raise(unsolicitedKey, Severity::Warning, tr("Device"),
		                count == 1 ? tr("The device sent values without a subscription (1 push).")
		                           : tr("The device sent values without a subscription (%L1 pushes).").arg(count),
		                device);
	else
		problems->resolve(unsolicitedKey);
}
} // namespace telemetry::ux
