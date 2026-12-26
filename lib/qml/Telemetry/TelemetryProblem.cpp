/*
 * @file TelemetryProblem.cpp
 * @brief Something that is wrong as long as a condition holds.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryProblem.hpp"
#include "Telling.hpp"
#include <QtCore/QUuid>
#include <QtQml/qqmlinfo.h>
#include <algorithm>
#include <utility>

namespace telemetry::ux {

TelemetryProblem::TelemetryProblem(QObject* parent)
    : QObject(parent), key_(QStringLiteral("program.") + QUuid::createUuid().toString(QUuid::Id128))
{
	ending_.setSingleShot(true);
	connect(&ending_, &QTimer::timeout, this, &TelemetryProblem::leave);
}

TelemetryProblem::~TelemetryProblem()
{
	leave();
}

void TelemetryProblem::classBegin()
{
	ready_ = false;
}

void TelemetryProblem::componentComplete()
{
	ready_ = true;
	if (!log_)
		qmlWarning(this) << "this problem has no log, so nobody sees it. Write log: Device.log";
	if (severity_ != Level::Warning && severity_ != Level::Error)
		qmlWarning(this) << "a problem is Telemetry.Warning or Telemetry.Error; this one is shown as a warning";
	if (heard("fix") && fixText_.isEmpty())
		qmlWarning(this) << "onFix has no fixText, so there is nothing to press. Write fixText: \"...\"";
	if (!heard("fix") && !fixText_.isEmpty())
		qmlWarning(this) << "fixText has no onFix, so the link is not shown. Write onFix: ...";
	soon();
}

// A handler in QML, Connections, or a connect() in C++ (Listeners.hpp).
bool TelemetryProblem::heard(const char* signal) const
{
	return receivers(('2' + QByteArray(signal) + "()").constData()) > 0;
}

// On a turn of its own: `when` and `text` follow one value, and one of them is told first.
void TelemetryProblem::soon()
{
	if (!ready_ || std::exchange(asked_, true))
		return;
	QMetaObject::invokeMethod(
	    this,
	    [this] {
		    asked_ = false;
		    tell();
	    },
	    Qt::QueuedConnection);
}

void TelemetryProblem::tell()
{
	if (!log_ || !when_)
		return;
	auto* problems = log_->problems();
	if (!raised_ && problems->has(key_))
		qmlWarning(this) << "another problem is there under the key \"" << key_ << "\", and this one takes its place. Give each a key of its own, or none";
	raised_ = true;
	const QPointer<TelemetryProblem> alive(this);
	const auto key = key_;
	problems->raise(key, severity_ == Level::Error ? Severity::Error : Severity::Warning, source_.isEmpty() ? TelemetryLog::tr("Program") : source_,
	                text_);
	if (alive && log_)
		log_->problems()->offer(key, heard("fix") ? fixText_ : QString{}, heard("goTo"));
}

void TelemetryProblem::leave()
{
	ending_.stop();
	if (std::exchange(raised_, false) && log_)
		log_->problems()->resolve(key_);
}

TelemetryLog* TelemetryProblem::log() const
{
	return log_;
}

void TelemetryProblem::setLog(TelemetryLog* log)
{
	if (log_ == log)
		return;
	const Telling tell(*this);
	if (log_) {
		log_->problems()->disconnect(this);
		leave();
		if (!tell)
			return;
	}
	log_ = log;
	if (log_) {
		connect(log_->problems(), &ProblemsModel::fixAsked, this, [this](const QString& key) {
			if (raised_ && key == key_)
				Q_EMIT fix();
		});
		connect(log_->problems(), &ProblemsModel::placeAsked, this, [this](const QString& key) {
			if (raised_ && key == key_)
				Q_EMIT goTo();
		});
	}
	soon();
	tell(&TelemetryProblem::logChanged);
}

bool TelemetryProblem::when() const
{
	return when_;
}

void TelemetryProblem::setWhen(bool when)
{
	if (when_ == when)
		return;
	when_ = when;
	if (when_)
		ending_.stop();
	else if (raised_)
		ending_.start(hold_);
	soon();
	Q_EMIT whenChanged();
}

QString TelemetryProblem::text() const
{
	return text_;
}

void TelemetryProblem::setText(const QString& text)
{
	if (text_ == text)
		return;
	text_ = text;
	soon();
	Q_EMIT textChanged();
}

QString TelemetryProblem::source() const
{
	return source_;
}

void TelemetryProblem::setSource(const QString& source)
{
	if (source_ == source)
		return;
	source_ = source;
	soon();
	Q_EMIT sourceChanged();
}

Level TelemetryProblem::severity() const
{
	return severity_;
}

void TelemetryProblem::setSeverity(Level severity)
{
	if (severity_ == severity)
		return;
	severity_ = severity;
	soon();
	Q_EMIT severityChanged();
}

QString TelemetryProblem::fixText() const
{
	return fixText_;
}

void TelemetryProblem::setFixText(const QString& text)
{
	if (fixText_ == text)
		return;
	fixText_ = text;
	soon();
	Q_EMIT fixTextChanged();
}

int TelemetryProblem::hold() const
{
	return hold_;
}

void TelemetryProblem::setHold(int milliseconds)
{
	milliseconds = std::max(0, milliseconds);
	if (hold_ == milliseconds)
		return;
	hold_ = milliseconds;
	Q_EMIT holdChanged();
}

QString TelemetryProblem::key() const
{
	return key_;
}

void TelemetryProblem::setKey(const QString& key)
{
	if (key_ == key || key.isEmpty())
		return;
	const Telling tell(*this);
	leave();
	if (!tell)
		return;
	key_ = key;
	soon();
	tell(&TelemetryProblem::keyChanged);
}

} // namespace telemetry::ux
