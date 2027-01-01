/*
 * @file LostChanges.cpp
 * @brief The changes a TelemetrySession sent and has no answer to, until each is settled.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "LostChanges.hpp"
#include "TelemetryLog.hpp"
#include "TelemetrySession.hpp"
#include <Telemetry/UX/DeviceHere.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/SchemaText.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QLocale>
#include <algorithm>
#include <utility>

namespace telemetry::ux {
using integration::qt::ConnectionSession;

namespace {
// "serial:COM6" is COM6 to a person, "tcp:10.0.0.5:5577" is 10.0.0.5:5577.
QString addressOf(const QString& target)
{
	return target.mid(target.indexOf(QLatin1Char(':')) + 1);
}

// "14:32", and with its day when that is not today.
QString when(const QDateTime& at)
{
	const auto time = at.time().toString(QStringLiteral("HH:mm"));
	return at.date() == QDate::currentDate() ? time : QLocale().toString(at.date(), QLocale::ShortFormat) + QLatin1Char(' ') + time;
}

QString lineOf(const LostChanges::Change& change)
{
	return change.values.isEmpty() ? change.path : change.path + QLatin1Char(' ') + change.values;
}

// A value at path is part of what was written at `whole`.
bool within(const QString& path, const QString& whole)
{
	return path.startsWith(whole) &&
	       (path.size() == whole.size() || path[whole.size()] == QLatin1Char('.') || path[whole.size()] == QLatin1Char('['));
}
} // namespace

// Kept until the session has done its work.
struct LostChanges::Answer {
	QString path, text;
	quint64 connection = 0;
	bool good = false;
};

LostChanges::LostChanges(TelemetrySession& session, ProblemsModel& problems) : session_(session), problems_(&problems)
{
	again_.setSingleShot(true);
	again_.setInterval(againMs);
	connect(&again_, &QTimer::timeout, this, &LostChanges::read);
	connect(session.connection(), &ConnectionSession::stateChanged, this, &LostChanges::look);
	connect(session.connection(), &ConnectionSession::identityChanged, this, &LostChanges::look);
	connect(&DeviceNames::instance(), &DeviceNames::changed, this, &LostChanges::call);
	connect(problems_, &ProblemsModel::fixAsked, this, [this](const QString& key) {
		if (lost_.removeIf([&key](const Lost& each) { return each.key == key; }) && problems_)
			problems_->withdraw(key);
	});
	look();
}

LostChanges::~LostChanges()
{
	for (const auto& each : std::as_const(providers_))
		if (each)
			each->setUnanswered({});
	// Nobody is left who could settle them; the Log has their lines.
	const auto gone = std::exchange(lost_, {});
	for (const auto& each : gone)
		if (problems_)
			problems_->withdraw(each.key);
}

void LostChanges::follow(DynamicConfiguratorProvider* provider)
{
	if (!provider)
		return;
	providers_.append(provider);
	provider->setUnanswered([this](const QList<std::pair<int, QString>>& changes) { return repeatWords(changes); });
	connect(provider, &DynamicConfiguratorProvider::operationOutcome, this, &LostChanges::hear);
	connect(provider, &DynamicConfiguratorProvider::batchOutcome, this, &LostChanges::hear);
}

void LostChanges::hear(const QVariantMap& outcome)
{
	QList<Change> unanswered;
	const auto changes = outcome.value(QStringLiteral("changes")).toList();
	const QPointer<LostChanges> alive(this);
	for (const auto& each : changes) {
		const auto change = each.toMap();
		Change one{change.value(QStringLiteral("category")).toInt(), change.value(QStringLiteral("path")).toString(),
		           change.value(QStringLiteral("values")).toString(), {}};
		if (!change.value(QStringLiteral("lost")).toBool()) {
			sent(one.category, one.path, true);
			if (!alive)
				return;
			continue;
		}
		const auto wrote = change.value(QStringLiteral("wrote")).toMap();
		for (auto at = wrote.cbegin(); at != wrote.cend(); ++at)
			one.wrote.insert(at.key(), at.value().toString());
		unanswered.append(std::move(one));
	}
	if (!unanswered.isEmpty())
		lost(outcome.value(QStringLiteral("source")).toString(), outcome.value(QStringLiteral("why")).toString(), std::move(unanswered), true);
}

bool LostChanges::Lost::settles() const
{
	return std::all_of(changes.cbegin(), changes.cend(), [](const Change& each) { return !each.wrote.isEmpty(); });
}

SameDevice LostChanges::same(const Lost& lost) const
{
	if (lost.connection == connection_)
		return SameDevice::Yes;
	return lost.device.reading ? SameDevice::NotSaid : sameDevice(lost.device, here_);
}

bool LostChanges::readsHere(const Lost& lost) const
{
	return lost.settles() && same(lost) == SameDevice::Yes;
}

// "Pump 3 (COM6)", or what is known of the two.
QString LostChanges::whose(const Lost& lost)
{
	const auto name = lost.device.words();
	if (lost.byId)
		return TelemetryLog::tr("%1 (%2, %3)").arg(name, lost.device.id, lost.address);
	return name.isEmpty() ? lost.address : lost.address.isEmpty() ? name : TelemetryLog::tr("%1 (%2)").arg(name, lost.address);
}

void LostChanges::sent(int category, const QString& path, bool asked)
{
	const QPointer<LostChanges> alive(this);
	for (qsizetype at = 0; alive && at < lost_.size(); ++at) {
		auto& lost = lost_[at];
		const auto here = same(lost);
		if (here == SameDevice::No || (here == SameDevice::NotSaid && (!asked || telling_)))
			continue;
		bool less = false;
		for (qsizetype one = 0; one < lost.changes.size(); ++one) {
			auto& each = lost.changes[one];
			if (each.category != category)
				continue;
			const bool byPath = each.wrote.isEmpty();
			const auto gone = byPath ? 0 : each.wrote.removeIf([&path](QMap<QString, QString>::iterator value) { return within(value.key(), path); });
			less = less || gone > 0;
			if (byPath ? each.path == path : each.wrote.isEmpty()) {
				lost.changes.removeAt(one--);
				less = true;
			}
		}
		if (lost.changes.isEmpty()) {
			const auto key = lost_.takeAt(at--).key;
			if (problems_)
				problems_->withdraw(key);
		} else if (less) {
			put(lost);
		}
	}
}

void LostChanges::lost(const QString& source, const QString& why, QList<Change> changes, bool asked)
{
	const QPointer<LostChanges> alive(this);
	// One of several to the same place: the last one is what stands.
	for (const auto& each : std::as_const(changes)) {
		sent(each.category, each.path, asked);
		if (!alive)
			return;
	}
	Lost now;
	now.key = QStringLiteral("lost:%1").arg(++number);
	now.source = source;
	now.why = why;
	now.address = address_;
	now.device = here_;
	now.at = QDateTime::currentDateTime();
	now.connection = connection_;
	now.changes = std::move(changes);
	while (lost_.size() >= most) {
		const auto oldest = lost_.takeFirst().key;
		if (problems_)
			problems_->withdraw(oldest);
		if (!alive)
			return;
	}
	lost_.append(now);
	put(lost_.last());
	// The connection may be there still: it was this one answer that did not come.
	if (alive)
		read();
}

void LostChanges::put(Lost& line)
{
	line.called = whose(line);
	// Whoever hears of it may put one away.
	const Lost lost = line;
	if (!problems_)
		return;
	const auto head = TelemetryLog::tr("%1, %2").arg(whose(lost), when(lost.at));
	const bool one = lost.changes.size() == 1;
	const bool field = lost.changes.front().category == 1;
	auto why = one && !lost.why.isEmpty() ? lost.why
	           : one && field             ? TelemetryLog::tr("the reply was lost, it may have been written")
	                                      : TelemetryLog::tr("the reply was lost, it may have run");
	const auto unnamed = [&lost](const QString& words) {
		return lost.device.reading ? TelemetryLog::tr("%1; the device had not said which one it was").arg(words) : words;
	};
	why = unnamed(why);
	QStringList items;
	if (!one)
		for (const auto& each : lost.changes)
			items << lineOf(each);
	else if (lost.changes.front().wrote.size() > 1)
		for (auto at = lost.changes.front().wrote.cbegin(); at != lost.changes.front().wrote.cend(); ++at)
			items << at.key() + QStringLiteral(" = ") + at.value();
	const auto key = lost.key;
	const QPointer<ProblemsModel> problems = problems_;
	problems->raiseSaid(key, Severity::Warning, lost.source,
	                    one ? TelemetryLog::tr("%1: %2, %3").arg(head, lineOf(lost.changes.front()), why)
	                        : TelemetryLog::tr("%1: %L2 items of a Batch had no reply, %3").arg(head, QLocale().toString(lost.changes.size()), unnamed(TelemetryLog::tr("they may have run"))),
	                    {}, items);
	if (problems)
		problems->offer(key, TelemetryLog::tr("Put away"));
}

QString LostChanges::repeatWords(const QList<std::pair<int, QString>>& changes) const
{
	QStringList lines;
	QString one;
	QList<std::pair<int, QString>> seen;
	for (const auto& change : changes) {
		if (seen.contains(change))
			continue;
		seen.append(change);
		// The last of several to the same place.
		for (auto at = lost_.crbegin(); at != lost_.crend(); ++at) {
			if (same(*at) == SameDevice::No)
				continue;
			// One that is read again by itself has its answer then.
			const auto each = std::find_if(at->changes.cbegin(), at->changes.cend(), [&change](const Change& it) {
				return it.category == change.first && it.path == change.second && it.wrote.isEmpty();
			});
			if (each == at->changes.cend())
				continue;
			if (lines.isEmpty())
				one = TelemetryLog::tr("%1 was sent to %2 at %3 and had no reply: it may have run already. Send it again?")
				          .arg(lineOf(*each), whose(*at), when(at->at));
			lines << TelemetryLog::tr("%1, sent to %2 at %3").arg(lineOf(*each), whose(*at), when(at->at));
			break;
		}
	}
	if (lines.size() < 2)
		return one;
	const auto more = lines.size() - named;
	if (more > 0) {
		lines.resize(named);
		lines << TelemetryLog::tr("and %L1 more").arg(more);
	}
	lines.prepend(TelemetryLog::tr("These were sent and had no reply, so they may have run already:"));
	lines << TelemetryLog::tr("Send them again?");
	return lines.join(QLatin1Char('\n'));
}

void LostChanges::look()
{
	const auto* connection = session_.connection();
	const auto storage = connection->ready() ? connection->storage() : nullptr;
	if (!storage)
		return;
	using Identity = ConnectionSession::IdentityState;
	const auto identity = connection->identityState();
	telling_ = identity == Identity::Reading;
	auto now = deviceHere(*connection);
	now.reading = telling_ || identity == Identity::Unreadable;
	const bool another = storage != storage_.lock();
	// A connection has one device: it says once which one it is, and may change its name.
	if (another || here_.reading || here_.id == now.id)
		here_ = now;
	if (another) {
		address_ = addressOf(connection->target());
		storage_ = storage;
		++connection_;
		tried_.clear();
		reading_.clear();
		again_.stop();
	}
	const QPointer<LostChanges> alive(this);
	call();
	if (alive)
		read();
}

void LostChanges::call()
{
	const QPointer<LostChanges> alive(this);
	for (qsizetype at = 0; alive && at < lost_.size(); ++at) {
		auto& lost = lost_[at];
		bool said = false;
		if (!here_.reading) {
			// What was lost on this connection before it had said which one it is, is its. And it may have another name of its own by now.
			if (lost.connection == connection_ && lost.device.reading) {
				lost.device = here_;
				said = true;
			} else if (!lost.device.reading && !lost.device.id.isEmpty()) {
				if (lost.device.id == here_.id) {
					lost.device.name = here_.name;
					lost.device.keeps = here_.keeps;
				} else if (lost.device.shown() == here_.shown()) {
					// Two boards of one kind have one name as a rule.
					lost.byId = true;
				}
			}
		}
		if (said || lost.called != whose(lost))
			put(lost);
	}
}

// The values of what was written to this very device and not answered, one after another.
void LostChanges::read()
{
	const auto* connection = session_.connection();
	if (!connection->ready() || connection->storage() != storage_.lock() || !reading_.isEmpty() || again_.isActive())
		return;
	for (const auto& lost : std::as_const(lost_)) {
		if (!readsHere(lost))
			continue;
		for (const auto& change : lost.changes)
			for (auto at = change.wrote.cbegin(); at != change.wrote.cend(); ++at) {
				const auto path = at.key();
				if (lost.found.contains(path) || tried_.value(path) >= tries)
					continue;
				const QPointer<LostChanges> to(this);
				const auto submitted = connection->endpoint(path).read(
				    [to, path, number = connection_, held = storage_](const integration::dynamic::DynamicResult& result) noexcept {
					    if (!to)
						    return;
					    Answer answer{path, {}, number, result.hasValue()};
					    if (const auto device = held.lock(); device && answer.good)
						    answer.text = schema_text::callText(device->schema, result.value, true);
					    // The session is in the middle of its work: told after it.
					    QTimer::singleShot(0, to.data(), [to, answer] { to->take(answer); });
				    });
				if (submitted) {
					reading_ = path;
					return;
				}
				if (!status_words::passes(submitted.status))
					tried_[path] = tries; // it has no such value
				else {
					again_.start();
					return;
				}
			}
	}
}

void LostChanges::take(const Answer& answer)
{
	if (answer.connection != connection_ || answer.path != reading_)
		return;
	reading_.clear();
	if (!answer.good || answer.text.isEmpty()) {
		++tried_[answer.path];
		again_.start();
		return;
	}
	for (auto& lost : lost_)
		if (readsHere(lost))
			for (const auto& change : std::as_const(lost.changes))
				if (change.wrote.contains(answer.path))
					lost.found.insert(answer.path, answer.text);
	const QPointer<LostChanges> alive(this);
	settle();
	if (alive)
		read();
}

// What was read is said as it is: it does not tell whose write it was.
void LostChanges::settle()
{
	for (qsizetype at = 0; at < lost_.size(); ++at) {
		QStringList items;
		bool all = lost_[at].settles();
		for (const auto& change : std::as_const(lost_[at].changes))
			for (auto value = change.wrote.cbegin(); value != change.wrote.cend(); ++value) {
				const auto now = lost_[at].found.value(value.key());
				all = all && !now.isEmpty();
				items << TelemetryLog::tr("%1 is %2 now; %3 was sent").arg(value.key(), now, value.value());
			}
		if (!all)
			continue;
		const auto lost = lost_.takeAt(at--);
		const auto head = whose(lost);
		const QPointer<LostChanges> alive(this);
		if (problems_)
			problems_->resolveWith(lost.key,
			                       items.size() == 1 ? TelemetryLog::tr("%1: %2 at %3 and had no reply").arg(head, items.front(), when(lost.at))
			                                         : TelemetryLog::tr("%1: %L2 values that had no reply at %3 were read again").arg(head, QLocale().toString(items.size()), when(lost.at)),
			                       Severity::Info, items.size() == 1 ? QStringList{} : items);
		if (!alive)
			return;
	}
}

} // namespace telemetry::ux
