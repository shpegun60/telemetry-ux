/*
 * @file TelemetryCall.hpp
 * @brief A Command or a Service of the device by its path, for a button of one's own.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   TelemetryCommand { id: restart; session: dev; path: "system/Restart" }
 *   Button { text: "Restart"; enabled: restart.available && !restart.busy; onClicked: restart.press() }
 *
 *   TelemetryService { id: scale; session: dev; path: "control/Scale" }
 *   Button { onClicked: scale.press({ value: 2, factor: 3 }) }
 *   Label { text: scale.response?.result ?? "–" }
 *
 * The request is an object by its members' names, every one of them: what does
 * not fit the device's type is refused before anything is sent, with the reason.
 * One call at a time; nothing is ever repeated by itself. What is told here is
 * told from a turn of the event loop of its own, so a handler may call again,
 * take another path, destroy this or end the session.
 *
 * press() is for a button: it asks as the library's panels do, with their dialog,
 * when the device wants a person asked about this one (askText) or when it may have
 * run already, and else sends at once. execute() and call() are for what a program
 * sends by itself, from a timer or one after another: they ask nobody.
 *
 * Another path or another session drops a call on its way: the device may still
 * run it, but its answer belongs to nobody here, and finished() does not come.
 */
#ifndef TELEMETRY_UX_TELEMETRY_CALL_HPP
#define TELEMETRY_UX_TELEMETRY_CALL_HPP
#pragma once
#include "SessionElement.hpp"
#include <Telemetry/UX/Status.hpp>
#include <QtCore/QPointer>
#include <QtCore/QVariant>
#include <QtCore/QVariantMap>
#include <memory>

QT_BEGIN_NAMESPACE
class QQuickItem;
QT_END_NAMESPACE

namespace telemetry::ux {

class TelemetryCall : public SessionElement {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A TelemetryCommand or a TelemetryService is made.")
	Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
	// The device has it and the session allows changes (allowChanges); if not,
	// problem says why.
	Q_PROPERTY(bool available READ available NOTIFY availableChanged)
	Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
	Q_PROPERTY(telemetry::ux::states::Status status READ status NOTIFY statusChanged)
	// A call is on its way. Another one meanwhile is not made, nor kept.
	Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
	// How the last one ended, Telemetry.Done and the others, and the same in
	// words. Unknown is not a failure: the reply was lost, and it may have run.
	Q_PROPERTY(telemetry::ux::states::Outcome outcome READ outcome NOTIFY outcomeChanged)
	Q_PROPERTY(QString outcomeText READ outcomeText NOTIFY outcomeTextChanged)
	// What the device wants a person asked before this is run, in its own words, for a question of
	// the program's own; "" when it wants nobody asked, and with no device. May still change.
	Q_PROPERTY(QString askText READ askText NOTIFY askTextChanged)
public:
	~TelemetryCall() override;

	QString path() const;
	void setPath(const QString& path);
	bool available() const;
	QString problem() const;
	Status status() const;
	bool busy() const;
	Outcome outcome() const;
	QString outcomeText() const;
	QString askText() const;
	// As a button of the library's panels: asks first where there is something to ask, in the window
	// that has the keys, and sends at "Run". Cancelled, nothing was called and nothing is told. True
	// when it was sent or a person is asked; false as execute() and call() have it, and when the
	// program shows no window to ask in. What would be refused is refused without a question. After
	// "Run" exactly what was asked about goes, or nothing: with another path or session, the device
	// gone or changes locked the question goes, and it has ended so: Refused, with the reason in
	// outcomeText. May still change.
	Q_INVOKABLE bool press(const QVariant& request = {});

Q_SIGNALS:
	void pathChanged();
	void availableChanged();
	void problemChanged();
	void statusChanged();
	void busyChanged();
	void outcomeChanged();
	void outcomeTextChanged();
	void askTextChanged();
	// Once for every call, however it ended, while the properties say how: a
	// call made from the handler of one of them waits until this is told. Not
	// for one on its way that another path or session drops.
	void finished();

protected:
	enum class Kind { Command, Service };
	TelemetryCall(Kind kind, QObject* parent);

	// False when nothing was sent: refused, with finished() still to come, or
	// one is on its way already. cannot: why it is refused whatever the request is.
	bool ask(const QVariant& request, const QString& cannot = {}, bool asked = false);
	QVariant answer() const;

private:
	struct State {
		bool available = false, busy = false;
		Status status = Status::Idle;
		Outcome outcome = Outcome::None;
		QString problem, outcomeText, askText;
		QVariant response;
	};
	struct Answer;

	void moved() override;
	void lost() override;
	void drop();
	void giveUp();
	void look();
	void lookLater();
	void take(const State& state);
	void answered(const std::shared_ptr<Answer>& answer);
	void end(Outcome outcome, const QString& text, const QVariant& response = {});
	void tellFinished();
	virtual void tellResponse();
	QVariantMap question(const QVariant& request) const;
	bool show(const QVariantMap& question, const QVariant& request);
	void withdraw();
	QVariantMap questionNow();
	void answerQuestion(bool run);
	void notRun(const QString& why);

	const Kind kind_;
	QString path_;
	State state_;
	// The call on its way; an answer to another one is nobody's.
	std::shared_ptr<Answer> asked_;
	// telling_: a call has ended and finished() is still to be told.
	bool looking_ = false, telling_ = false;
	// A person is being asked: in which window's item, what goes at "Run", and over which connection.
	QPointer<QQuickItem> question_;
	QVariant pressed_;
	std::weak_ptr<integration::qt::ConnectionStorage> pressedOver_;
};

class TelemetryCommand : public TelemetryCall {
	Q_OBJECT
	QML_ELEMENT
public:
	explicit TelemetryCommand(QObject* parent = nullptr);
	Q_INVOKABLE bool execute(const QVariant& request = {});
};

class TelemetryService : public TelemetryCall {
	Q_OBJECT
	QML_ELEMENT
	// The last answer, until the next one or another path: an object by the
	// reply's members; undefined before the first and for a Service that
	// answers nothing. An enum is its name; an integer past what a number
	// holds exactly is its text.
	Q_PROPERTY(QVariant response READ response NOTIFY responseChanged)
public:
	explicit TelemetryService(QObject* parent = nullptr);
	QVariant response() const;
	Q_INVOKABLE bool call(const QVariant& request = {});

Q_SIGNALS:
	void responseChanged();

private:
	void tellResponse() override;
};

} // namespace telemetry::ux
#endif
