/*
 * @file TelemetryProblem.hpp
 * @brief Something that is wrong as long as a condition holds, said in a program's window.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   TelemetryProblem {
 *       log: dev.log
 *       severity: Telemetry.Error; source: "Room"
 *       when: room.value > 28
 *       text: "Too hot: " + room.text + " " + room.unit
 *       fixText: "Lower the limit"
 *       onFix: limit.write(20)          // when it is pressed, not before
 *   }
 *
 * It is in the log's problems from the moment `when` holds, says since when, and leaves once it has not held for
 * `hold`. The log has a line for its beginning and one for its end.
 *
 * May still change.
 */
#ifndef TELEMETRY_UX_TELEMETRY_PROBLEM_HPP
#define TELEMETRY_UX_TELEMETRY_PROBLEM_HPP
#pragma once
#include "TelemetryLog.hpp"
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtQml/qqmlparserstatus.h>

namespace telemetry::ux {

class TelemetryProblem : public QObject, public QQmlParserStatus {
	Q_OBJECT
	Q_INTERFACES(QQmlParserStatus)
	QML_ELEMENT
	// Whose problem it is. One without a log is seen by nobody, and says so in the program's output.
	Q_PROPERTY(telemetry::ux::TelemetryLog* log READ log WRITE setLog NOTIFY logChanged)
	// It is wrong now.
	Q_PROPERTY(bool when READ when WRITE setWhen NOTIFY whenChanged)
	// In words, and where: "Program" when it is not said. They may change while it lasts.
	Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
	Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
	// Telemetry.Warning, the default, or Telemetry.Error.
	Q_PROPERTY(telemetry::ux::states::Level severity READ severity WRITE setSeverity NOTIFY severityChanged)
	// The words of the link that mends it; a press is fix(). Without a handler for that there is no link.
	Q_PROPERTY(QString fixText READ fixText WRITE setFixText NOTIFY fixTextChanged)
	// How long `when` has to be false before it leaves, in milliseconds: 2000. A value at its limit would
	// otherwise begin and end many times a second.
	Q_PROPERTY(int hold READ hold WRITE setHold NOTIFY holdChanged)
	// Its name for a program that asks which problem it is (onGoTo of a panel); its own when none is given.
	Q_PROPERTY(QString key READ key WRITE setKey NOTIFY keyChanged)
public:
	explicit TelemetryProblem(QObject* parent = nullptr);
	~TelemetryProblem() override;

	TelemetryLog* log() const;
	void setLog(TelemetryLog* log);
	bool when() const;
	void setWhen(bool when);
	QString text() const;
	void setText(const QString& text);
	QString source() const;
	void setSource(const QString& source);
	Level severity() const;
	void setSeverity(Level severity);
	QString fixText() const;
	void setFixText(const QString& text);
	int hold() const;
	void setHold(int milliseconds);
	QString key() const;
	void setKey(const QString& key);

	void classBegin() override;
	void componentComplete() override;

Q_SIGNALS:
	void logChanged();
	void whenChanged();
	void textChanged();
	void sourceChanged();
	void severityChanged();
	void fixTextChanged();
	void holdChanged();
	void keyChanged();
	// Its link was pressed; "Go to" was. Without a handler there is no such link.
	void fix();
	void goTo();

private:
	bool heard(const char* signal) const;
	void soon();
	void tell();
	void leave();

	QPointer<TelemetryLog> log_;
	QString text_, source_, fixText_, key_;
	Level severity_ = Level::Warning;
	int hold_ = 2000;
	// raised_: it is this that stands in the problems under the key.
	bool when_ = false, ready_ = true, asked_ = false, raised_ = false;
	QTimer ending_;
};

} // namespace telemetry::ux
#endif
