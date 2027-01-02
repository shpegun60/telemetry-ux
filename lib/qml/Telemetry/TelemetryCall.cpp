/*
 * @file TelemetryCall.cpp
 * @brief A Command or a Service by its path, over the session's own call by path.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetryCall.hpp"
#include "SessionLog.hpp"
#include "Telling.hpp"
#include <Telemetry/UX/DeviceHere.hpp>
#include <Telemetry/UX/RunQuestion.hpp>
#include <Telemetry/UX/SchemaText.hpp>
#include <Telemetry/UX/StatusWords.hpp>
#include <integration/qt/Values.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtQml/QJSValue>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <functional>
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

// QML's own object lives no longer than the call it is given to.
QVariant plain(const QVariant& request)
{
	return request.userType() == qMetaTypeId<QJSValue>() ? request.value<QJSValue>().toVariant() : request;
}

// The window a person presses in: the one that has the keys, or else the one that this element stands in. A menu is
// no place for a question, it goes at once: its window is.
QQuickWindow* windowOf(const QObject* element)
{
	for (auto* at = QGuiApplication::focusWindow(); at; at = at->transientParent())
		if (auto* window = qobject_cast<QQuickWindow*>(at); window && window->isVisible() && (at->flags() & Qt::WindowType_Mask) != Qt::Popup)
			return window;
	for (; element; element = element->parent()) {
		auto* window = qobject_cast<QQuickWindow*>(const_cast<QObject*>(element));
		if (const auto* item = qobject_cast<const QQuickItem*>(element); item && !window)
			window = item->window();
		if (window && window->isVisible())
			return window;
	}
	return nullptr;
}

// "(2, 3)": the request as the log writes it, in the order the device declares.
QString requested(const integration::qt::ConnectionStorage& device, const QString& path, const QVariant& request)
{
	const auto name = path.toUtf8();
	const auto* endpoint = device.schema.findEndpoint(std::string_view(name.constData(), std::size_t(name.size())));
	QByteArray bytes;
	if (!endpoint || !integration::qt::encodeValue(device.schema, endpoint->typeId, request, bytes) || bytes.isEmpty())
		return {};
	const auto view = device.schema.view(endpoint->typeId, {reinterpret_cast<const std::byte*>(bytes.constData()), std::size_t(bytes.size())});
	return view ? schema_text::callText(device.schema, view.value) : QString{};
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
	// Its line in the log of the session it was made over, which may be another by then.
	QPointer<SessionLog> log;
	LoggedCall logged;
	std::weak_ptr<integration::qt::ConnectionStorage> device;
	QString said;
};

// Between the element and its question: slots of the element's own would stand among what QML may call.
class CallAnswer final : public QObject {
	Q_OBJECT
public:
	CallAnswer(QObject* question, std::function<QVariantMap()> now, std::function<void(bool)> then, std::function<void(QString)> refused)
	    : QObject(question), now_(std::move(now)), then_(std::move(then)), refused_(std::move(refused))
	{}
	// What would be asked now.
	Q_INVOKABLE QVariantMap now() const { return now_(); }
public Q_SLOTS:
	void take(bool run) { then_(run); }
	void refuse(const QString& why) { refused_(why); }

private:
	const std::function<QVariantMap()> now_;
	const std::function<void(bool)> then_;
	const std::function<void(QString)> refused_;
};

TelemetryCall::TelemetryCall(Kind kind, QObject* parent) : SessionElement(parent), kind_(kind)
{}

TelemetryCall::~TelemetryCall()
{
	withdraw();
	giveUp();
}

// The device may still run it, and nobody here will hear how it ended.
void TelemetryCall::giveUp()
{
	if (asked_ && asked_->log && asked_->logged.number)
		asked_->log->ended(asked_->logged, Outcome::Unknown, said("not known · nobody waited for the answer"));
}

void TelemetryCall::moved()
{
	if (session()) {
		connect(session(), &TelemetrySession::stateChanged, this, &TelemetryCall::lookLater);
		connect(session(), &TelemetrySession::allowChangesChanged, this, &TelemetryCall::lookLater);
	}
	drop();
}

// With a call on its way nobody will answer it, which is told as any end is.
void TelemetryCall::lost()
{
	look();
}

// What was asked of another path or session: its answer is not this one's.
void TelemetryCall::drop()
{
	giveUp();
	asked_.reset();
	telling_ = false;
	lookLater();
	take({});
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
	const Telling tell(*this);
	drop();
	tell(&TelemetryCall::pathChanged);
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
	const auto as = [&state](Status status) { state.status = status; };
	as(Status::NoSuchPath);
	state.problem = [this, &as]() -> QString {
		if (!session() || path_.isEmpty())
			return as(Status::Idle), QString{};
		if (!session()->connected())
			return as(Status::NoDevice), absence();
		const auto endpoint = session()->connection()->endpoint(path_);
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
		if (!session()->allowChanges())
			return as(Status::NotAllowed), said("This program does not change the device.");
		return as(Status::Ok), QString{};
	}();
	state.available = state.status == Status::Ok;
	state.askText = state.available || state.status == Status::NotAllowed ? telemetry::ux::askText(session()->connection()->storage()->schema, path_) : QString{};
	const Telling tell(*this);
	take(state);
	if (tell && asked_ && !session())
		end(Outcome::Unknown, status_words::why(client::Status::OutcomeUnknown));
}

void TelemetryCall::take(const State& state)
{
	const State now = state, was = std::exchange(state_, state);
	lacks(now.status == Status::NoSuchPath ? QStringList{path_} : QStringList{});
	const Telling tell(*this);
	tell(&TelemetryCall::problemChanged, was.problem != now.problem);
	tell(&TelemetryCall::statusChanged, was.status != now.status);
	tell(&TelemetryCall::availableChanged, was.available != now.available);
	tell(&TelemetryCall::askTextChanged, was.askText != now.askText);
	tell(&TelemetryCall::outcomeTextChanged, was.outcomeText != now.outcomeText);
	tell(&TelemetryCall::outcomeChanged, was.outcome != now.outcome);
	if (was.response != now.response && tell)
		tellResponse();
	tell(&TelemetryCall::busyChanged, was.busy != now.busy);
}

// What is asked before this goes now; empty for nothing, and for what would be refused.
QVariantMap TelemetryCall::question(const QVariant& request) const
{
	const auto device = state_.available && session() && session()->connected() ? session()->connection()->storage() : nullptr;
	const auto name = path_.toUtf8();
	const auto* endpoint = device ? device->schema.findEndpoint(std::string_view(name.constData(), std::size_t(name.size()))) : nullptr;
	QByteArray bytes;
	if (!endpoint || !integration::qt::encodeValue(device->schema, endpoint->typeId, request, bytes))
		return {};
	return heldTo(runQuestion(device->schema, path_, deviceHere(*session()->connection()), session()->sessionLog_->mayHaveRun(kind_ == Kind::Command, path_)),
	              question_ && pressedOver_.lock() != device ? QStringLiteral("another") : QString{}, {{int(kind_), path_, bytes}});
}

bool TelemetryCall::press(const QVariant& request)
{
	const auto value = plain(request);
	if (asked_)
		return ask(value);
	// Somebody is asked already, and answers that.
	if (question_)
		return false;
	const Telling tell(*this);
	look();
	if (!tell || asked_ || question_)
		return false;
	const auto asked = question(value);
	if (asked.isEmpty())
		return ask(value);
	return show(asked, value) || ask(value, said("It is asked about first, and this program shows no window to ask in."));
}

// The last thing it does is to open the dialog: whoever hears that the keys have gone may destroy this.
bool TelemetryCall::show(const QVariantMap& question, const QVariant& request)
{
	auto* window = windowOf(this);
	auto* engine = window ? qmlEngine(window) : nullptr;
	for (const QObject* at = this; window && !engine && at; at = at->parent())
		engine = qmlEngine(at);
	if (!engine)
		return false;
	QQmlComponent component(engine, QUrl(QStringLiteral("qrc:/qt/qml/Telemetry/UX/CallQuestion.qml")));
	auto* made = component.create();
	auto* item = qobject_cast<QQuickItem*>(made);
	if (!item) {
		qWarning("TelemetryCall: %s", qPrintable(component.errorString()));
		delete made;
		return false;
	}
	item->setParent(window->contentItem());
	item->setParentItem(window->contentItem());
	const auto asks = [self = QPointer(this), item] { return self && self->question_ == item; };
	auto* answer = new CallAnswer(item, [this, asks] { return asks() ? questionNow() : QVariantMap{}; },
	                              [this, asks](bool run) { if (asks()) answerQuestion(run); },
	                              [this, asks](const QString& why) { if (asks()) notRun(why); });
	connect(item, SIGNAL(answered(bool)), answer, SLOT(take(bool)));
	connect(item, SIGNAL(refused(QString)), answer, SLOT(refuse(QString)));
	connect(item, SIGNAL(closed()), item, SLOT(deleteLater()));
	connect(window, &QWindow::visibleChanged, item, [self = QPointer(this), item](bool visible) {
		if (visible)
			return;
		if (self && self->question_ == item)
			self->withdraw();
		item->deleteLater();
	});
	question_ = item;
	pressed_ = request;
	pressedOver_ = session()->connection()->storage();
	item->setProperty("call", QVariant::fromValue<QObject*>(this));
	item->setProperty("asker", QVariant::fromValue<QObject*>(answer));
	QMetaObject::invokeMethod(item, "ask", Q_ARG(QVariant, QVariant(question)));
	return true;
}

// Nobody is asked any more. The dialog goes a turn later, for the same reason.
void TelemetryCall::withdraw()
{
	pressed_.clear();
	if (auto* item = std::exchange(question_, nullptr).data())
		QMetaObject::invokeMethod(item, "close", Qt::QueuedConnection);
}

// As the session is at this moment, not as it was when last looked at.
QVariantMap TelemetryCall::questionNow()
{
	const Telling tell(*this);
	look();
	return tell && question_ ? question(pressed_) : QVariantMap{};
}

// "Run" comes only while that is what would be asked now (SendAgainDialog.qml).
void TelemetryCall::answerQuestion(bool run)
{
	const auto value = std::exchange(pressed_, {});
	question_ = nullptr;
	if (run)
		ask(value, {}, true);
}

// Something has changed under the question, and is being told: this is told after it.
void TelemetryCall::notRun(const QString& why)
{
	pressed_.clear();
	question_ = nullptr;
	QTimer::singleShot(0, this, [this, why] {
		if (!asked_)
			end(Outcome::Refused, why);
	});
}

bool TelemetryCall::ask(const QVariant& request, const QString& cannot, bool asked)
{
	if (asked_) {
		// Not made, and said so: the call on its way goes on and ends as it ends
		// (finished() is its, and is not told for this one).
		auto state = state_;
		state.outcome = Outcome::Refused;
		state.outcomeText = said("The previous call is still on its way.");
		if (asked_->log)
			asked_->log->ended({kind_ == Kind::Command, path_, {}, 0, {}}, Outcome::Refused,
			                   status_words::because(said("not sent"), state.outcomeText, path_));
		take(state);
		return false;
	}
	const Telling tell(*this);
	// Called from the handler of a property of the last one's end: that end is
	// told first, while the properties still say how it was.
	tellFinished();
	if (!tell || asked_)
		return false;
	// As the session is now, not as it was when last looked at.
	look();
	if (!tell || asked_)
		return false;
	const auto answer = std::make_shared<Answer>();
	answer->to = this;
	answer->logged.command = kind_ == Kind::Command;
	answer->logged.path = path_;
	answer->logged.asked = asked;
	if (session() && session()->connected()) {
		answer->log = session()->sessionLog_.get();
		answer->device = session()->connection()->storage();
	}
	QString why = state_.available && session() ? cannot
	              : !state_.problem.isEmpty() ? state_.problem
	                                          : said("It names no call: session and path say which.");
	if (why.isEmpty()) {
		const auto value = plain(request);
		if (const auto device = answer->device.lock())
			answer->logged.request = requested(*device, path_, value);
		QString problem;
		const auto submitted = session()->connection()->endpoint(path_).call(
		    value,
		    [answer](const integration::dynamic::DynamicResult& result) noexcept {
			    const auto& operation = result.operation;
			    answer->status = operation.status;
			    answer->operation = operation.operation;
			    answer->dispatch = operation.dispatch;
			    answer->endpoint = operation.endpointStatus;
			    answer->accepted = operation.accepted();
			    answer->succeeded = operation.succeeded();
			    if (result.hasValue()) {
				    answer->response = exact(integration::qt::toVariant(result.value));
				    if (const auto device = answer->device.lock())
					    answer->said = schema_text::callText(device->schema, result.value, true);
			    }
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
		if (answer->log)
			answer->log->ended(answer->logged, Outcome::Refused, status_words::because(said("not sent"), why, path_));
		QTimer::singleShot(0, this, [this, answer, why] {
			if (asked_ == answer)
				end(Outcome::Refused, why);
		});
		return false;
	}
	if (answer->log)
		answer->log->began(answer->logged);
	auto state = state_;
	state.busy = true;
	state.outcome = Outcome::None;
	state.outcomeText.clear();
	take(state);
	return true;
}

void TelemetryCall::answered(const std::shared_ptr<Answer>& answer)
{
	if (asked_ != answer)
		return;
	auto ended = answer->succeeded ? status_words::NotDone{answer->accepted ? Outcome::Accepted : Outcome::Done, {}, {}}
	                               : status_words::notDone(answer->status, answer->operation, answer->dispatch, answer->endpoint, path_);
	if (ended.outcome == Outcome::Accepted)
		ended.why = said("the device took it, and has not said it is finished");
	if (answer->log)
		answer->log->ended(answer->logged, ended.outcome, ended.words, answer->said, answer->status == client::Status::OutcomeUnknown);
	end(ended.outcome, ended.why, answer->response);
}

void TelemetryCall::end(Outcome outcome, const QString& text, const QVariant& response)
{
	asked_.reset();
	auto state = state_;
	state.busy = false;
	state.outcome = outcome;
	state.outcomeText = text;
	if (outcome == Outcome::Done)
		state.response = response;
	const Telling tell(*this);
	telling_ = true;
	take(state);
	if (tell)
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

Status TelemetryCall::status() const
{
	return state_.status;
}

bool TelemetryCall::busy() const
{
	return state_.busy;
}

Outcome TelemetryCall::outcome() const
{
	return state_.outcome;
}

QString TelemetryCall::outcomeText() const
{
	return state_.outcomeText;
}

QString TelemetryCall::askText() const
{
	return state_.askText;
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

#include "TelemetryCall.moc"
