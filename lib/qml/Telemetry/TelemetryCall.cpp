/*
 * @file TelemetryCall.cpp
 * @brief A Command or a Service by its path, over the session's own call by path.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryCall.hpp"
#include <Telemetry/UX/StatusWords.hpp>
#include <integration/qt/Values.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <QtQml/QJSValue>
#include <utility>

namespace telemetry::ux {
using integration::dynamic::PathStatus;

namespace {
QString said(const char* text)
{
	return QCoreApplication::translate("TelemetryCall", text);
}

// A value as QML reads it whole: an integer a double would round is its text.
QVariant exact(const QVariant& value)
{
	constexpr qint64 limit = 9007199254740992;
	switch (value.typeId()) {
		case QMetaType::LongLong: {
			const auto number = value.toLongLong();
			return number >= -limit && number <= limit ? value : QVariant(QString::number(number));
		}
		case QMetaType::ULongLong: {
			const auto number = value.toULongLong();
			return number <= quint64(limit) ? value : QVariant(QString::number(number));
		}
		case QMetaType::QVariantMap: {
			auto map = value.toMap();
			for (auto& each : map)
				each = exact(each);
			return map;
		}
		case QMetaType::QVariantList: {
			auto list = value.toList();
			for (auto& each : list)
				each = exact(each);
			return list;
		}
		default: return value;
	}
}
} // namespace

// What the device answered, owned: the session's own views end with its callback.
struct TelemetryCall::Answer {
	QPointer<TelemetryCall> to;
	client::Status status = client::Status::Ok;
	client::Operation operation = client::Operation::Command;
	std::uint8_t dispatch = 0, endpoint = 0;
	bool accepted = false, succeeded = false;
	QVariant response;
};

TelemetryCall::TelemetryCall(Kind kind, QObject* parent) : QObject(parent), kind_(kind)
{}

TelemetryCall::~TelemetryCall() = default;

TelemetrySession* TelemetryCall::session() const
{
	return session_;
}

void TelemetryCall::setSession(TelemetrySession* session)
{
	if (session_ == session)
		return;
	if (session_)
		disconnect(session_, nullptr, this, nullptr);
	session_ = session;
	// A call on its way is dropped: its answer is not this session's.
	asked_.reset();
	telling_ = false;
	const QPointer<TelemetryCall> alive(this);
	take({});
	if (!alive)
		return;
	if (session_) {
		connect(session_, &TelemetrySession::stateChanged, this, &TelemetryCall::lookLater);
		connect(session_, &TelemetrySession::allowChangesChanged, this, &TelemetryCall::lookLater);
		connect(session_, &QObject::destroyed, this, &TelemetryCall::lookLater);
	}
	lookLater();
	Q_EMIT sessionChanged();
}

QString TelemetryCall::path() const
{
	return path_;
}

void TelemetryCall::setPath(const QString& path)
{
	if (path_ == path)
		return;
	path_ = path;
	// A call on its way is dropped: its answer is not this path's.
	asked_.reset();
	telling_ = false;
	const QPointer<TelemetryCall> alive(this);
	take({});
	if (!alive)
		return;
	lookLater();
	Q_EMIT pathChanged();
}

void TelemetryCall::lookLater()
{
	if (std::exchange(looking_, true))
		return;
	QTimer::singleShot(0, this, [this] {
		looking_ = false;
		look();
	});
}

// Whether it can be called now, and why not.
void TelemetryCall::look()
{
	auto state = state_;
	state.problem = [this]() -> QString {
		if (!session_ || path_.isEmpty())
			return {};
		if (!session_->connected())
			return said("No device is connected.");
		const auto endpoint = session_->connection()->endpoint(path_);
		if (endpoint.status() == PathStatus::MemberOfCall)
			return said("%1 names a part of a call: name the call itself.").arg(path_);
		if (!endpoint)
			return said("This device has no %1.").arg(path_);
		const auto category = kind_ == Kind::Command ? descriptor::Category::Command : descriptor::Category::Service;
		if (endpoint.category() == descriptor::Category::Field)
			return said("%1 is read, not called.").arg(path_);
		if (endpoint.category() != category)
			return (kind_ == Kind::Command ? said("%1 is a Service: a TelemetryService calls it.")
			                               : said("%1 is a Command: a TelemetryCommand executes it."))
			    .arg(path_);
		if (!session_->allowChanges())
			return said("This program does not change the device.");
		return {};
	}();
	state.available = session_ && !path_.isEmpty() && state.problem.isEmpty();
	const QPointer<TelemetryCall> alive(this);
	take(state);
	// The session went with a call on its way: nobody will answer it.
	if (alive && asked_ && !session_)
		end(Unknown, status_words::why(client::Status::OutcomeUnknown));
}

void TelemetryCall::take(const State& state)
{
	const State now = state, was = std::exchange(state_, state);
	const QPointer<TelemetryCall> alive(this);
	const auto tell = [&alive](bool differs, void (TelemetryCall::*signal)()) {
		if (differs && alive)
			Q_EMIT (alive->*signal)();
	};
	tell(was.problem != now.problem, &TelemetryCall::problemChanged);
	tell(was.available != now.available, &TelemetryCall::availableChanged);
	tell(was.outcomeText != now.outcomeText, &TelemetryCall::outcomeTextChanged);
	tell(was.outcome != now.outcome, &TelemetryCall::outcomeChanged);
	if (was.response != now.response && alive)
		tellResponse();
	tell(was.busy != now.busy, &TelemetryCall::busyChanged);
}

bool TelemetryCall::ask(const QVariant& request)
{
	if (asked_)
		return false;
	const QPointer<TelemetryCall> alive(this);
	// Called from the handler of a property of the last one's end: that end is
	// told first, while the properties still say how it was.
	tellFinished();
	if (!alive || asked_)
		return false;
	// As the session is now, not as it was when last looked at.
	look();
	if (!alive || asked_)
		return false;
	const auto answer = std::make_shared<Answer>();
	answer->to = this;
	QString why = state_.available ? QString{}
	              : !state_.problem.isEmpty() ? state_.problem
	                                          : said("It names no call: session and path say which.");
	if (why.isEmpty()) {
		const auto value = request.userType() == qMetaTypeId<QJSValue>() ? request.value<QJSValue>().toVariant() : request;
		QString problem;
		const auto submitted = session_->connection()->endpoint(path_).call(
		    value,
		    [answer](const integration::dynamic::DynamicResult& result) noexcept {
			    const auto& operation = result.operation;
			    answer->status = operation.status;
			    answer->operation = operation.operation;
			    answer->dispatch = operation.dispatch;
			    answer->endpoint = operation.endpointStatus;
			    answer->accepted = operation.accepted();
			    answer->succeeded = operation.succeeded();
			    if (result.hasValue())
				    answer->response = exact(integration::qt::toVariant(result.value));
			    // The session is in the middle of its work: told after it.
			    if (answer->to)
				    QTimer::singleShot(0, answer->to.data(), [answer] { answer->to->answered(answer); });
		    },
		    30000, &problem);
		if (!submitted)
			why = !problem.isEmpty() ? problem : status_words::why(submitted.status);
	}
	asked_ = answer;
	if (!why.isEmpty()) {
		QTimer::singleShot(0, this, [this, answer, why] {
			if (asked_ == answer)
				end(Refused, why);
		});
		return false;
	}
	auto state = state_;
	state.busy = true;
	state.outcome = None;
	state.outcomeText.clear();
	take(state);
	return true;
}

void TelemetryCall::answered(const std::shared_ptr<Answer>& answer)
{
	if (asked_ != answer)
		return;
	const auto outcome = answer->status == client::Status::OutcomeUnknown ? Unknown
	                     : !answer->succeeded                              ? Refused
	                     : answer->accepted                                ? Accepted
	                                                                       : Done;
	end(outcome,
	    outcome == Accepted ? said("the device took it, and has not said it is finished")
	                        : status_words::why(answer->status, answer->operation, answer->dispatch, answer->endpoint),
	    answer->response);
}

void TelemetryCall::end(Outcome outcome, const QString& text, const QVariant& response)
{
	asked_.reset();
	auto state = state_;
	state.busy = false;
	state.outcome = outcome;
	state.outcomeText = text;
	if (outcome == Done)
		state.response = response;
	const QPointer<TelemetryCall> alive(this);
	telling_ = true;
	take(state);
	if (alive)
		tellFinished();
}

void TelemetryCall::tellFinished()
{
	if (std::exchange(telling_, false))
		Q_EMIT finished();
}

void TelemetryCall::tellResponse()
{}

QVariant TelemetryCall::answer() const
{
	return state_.response;
}

bool TelemetryCall::available() const
{
	return state_.available;
}

QString TelemetryCall::problem() const
{
	return state_.problem;
}

bool TelemetryCall::busy() const
{
	return state_.busy;
}

TelemetryCall::Outcome TelemetryCall::outcome() const
{
	return state_.outcome;
}

QString TelemetryCall::outcomeText() const
{
	return state_.outcomeText;
}

TelemetryCommand::TelemetryCommand(QObject* parent) : TelemetryCall(Kind::Command, parent)
{}

bool TelemetryCommand::execute(const QVariant& request)
{
	return ask(request);
}

TelemetryService::TelemetryService(QObject* parent) : TelemetryCall(Kind::Service, parent)
{}

QVariant TelemetryService::response() const
{
	return answer();
}

bool TelemetryService::call(const QVariant& request)
{
	return ask(request);
}

void TelemetryService::tellResponse()
{
	Q_EMIT responseChanged();
}

} // namespace telemetry::ux
