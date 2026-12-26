/*
 * @file TelemetryLog.cpp
 * @brief The log of a session or of a program: its lines, its problems, and who tells them.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryLog.hpp"
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/SessionProblems.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtQml/QJSEngine>
#include <algorithm>

namespace telemetry::ux {

// Watched values past the range the device declares for them, as one problem with their paths in its list.
// There as soon as one is past it, and gone once none has been for holdMs: a value at its bound neither
// blinks nor begins anew. With the device it goes without a word: nothing was put right.
class RangeProblems final : public QObject {
public:
	static constexpr int holdMs = 2000;

	explicit RangeProblems(ProblemsModel& problems, QObject* parent) : QObject(parent), problems_(problems)
	{
		hold_.setSingleShot(true);
		hold_.setInterval(holdMs);
		connect(&hold_, &QTimer::timeout, this, [this] {
			if (paths().isEmpty()) {
				raised_.clear();
				problems_.resolve(key());
			}
		});
	}

	void add(DynamicConfiguratorProvider* provider)
	{
		providers_.append(provider);
		connect(provider, &DynamicConfiguratorProvider::stateChanged, this, &RangeProblems::look);
		connect(provider, &QObject::destroyed, this, &RangeProblems::look);
		look();
	}

private:
	static QString key() { return QStringLiteral("watch.range"); }

	QStringList paths() const
	{
		QStringList all;
		for (const auto& each : providers_)
			if (each)
				all += each->watchRangeBeyond();
		all.removeDuplicates();
		return all;
	}

	bool connected() const
	{
		return std::any_of(providers_.cbegin(), providers_.cend(), [](const auto& each) { return each && each->connected(); });
	}

	void look()
	{
		const auto beyond = paths();
		if (beyond.isEmpty() && !connected()) {
			hold_.stop();
			raised_.clear();
			problems_.withdraw(key());
			return;
		}
		if (beyond.isEmpty()) {
			if (problems_.has(key()) && !hold_.isActive())
				hold_.start();
			return;
		}
		hold_.stop();
		// A provider says its state often, the problem changes with the paths alone.
		if (beyond == raised_ && problems_.has(key()))
			return;
		raised_ = beyond;
		problems_.raise(key(), Severity::Warning, TelemetryLog::tr("Watch"),
		                beyond.size() == 1 ? TelemetryLog::tr("1 watched value is outside its device's range")
		                                   : TelemetryLog::tr("%L1 watched values are outside their device's range").arg(beyond.size()),
		                {}, beyond);
	}

	ProblemsModel& problems_;
	QList<QPointer<DynamicConfiguratorProvider>> providers_;
	QStringList raised_;
	QTimer hold_;
};

TelemetryLog::TelemetryLog(QObject* parent) : QObject(parent), problems_(&lines_)
{
	connect(&lines_, &LogModel::added, this, &TelemetryLog::added);
}

TelemetryLog::~TelemetryLog() = default;

void TelemetryLog::add(const QString& text, const QString& source)
{
	say(Severity::Info, text, source);
}

void TelemetryLog::warning(const QString& text, const QString& source)
{
	say(Severity::Warning, text, source);
}

void TelemetryLog::error(const QString& text, const QString& source)
{
	say(Severity::Error, text, source);
}

void TelemetryLog::say(int severity, const QString& text, const QString& source)
{
	// add("...", Telemetry.Error) would be a quiet line from "2".
	bool number = false;
	(void)source.toInt(&number);
	if (number && QThread::currentThread() == thread())
		if (auto* engine = qjsEngine(this))
			engine->throwError(QJSValue::TypeError, QStringLiteral("The second text says where the line is from. How bad it is, is the "
			                                                      "name of the call: add(), warning(), error()"));
	// A line has an end, whatever a program puts into it.
	constexpr qsizetype most = 4096;
	auto lines = (text.size() > most ? text.left(most) + QStringLiteral("…") : text).split(QLatin1Char('\n'));
	LogEvent event;
	event.severity = severity;
	event.text = lines.takeFirst().trimmed();
	lines.removeAll(QString{});
	event.items = lines;
	event.source = source.isEmpty() || number ? tr("Program") : source;
	lines_.post(std::move(event));
}

SessionProblems* TelemetryLog::follow(integration::qt::ConnectionSession* connection)
{
	return new SessionProblems(connection, &problems_, this);
}

void TelemetryLog::follow(DynamicConfiguratorProvider* provider)
{
	if (!provider)
		return;
	const auto put = [this](const QVariantMap& outcome) { lines_.post(LogModel::eventOf(outcome)); };
	connect(provider, &DynamicConfiguratorProvider::operationOutcome, &lines_, put);
	connect(provider, &DynamicConfiguratorProvider::batchOutcome, &lines_, put);
	if (!ranges_)
		ranges_ = new RangeProblems(problems_, this);
	ranges_->add(provider);
}

} // namespace telemetry::ux
