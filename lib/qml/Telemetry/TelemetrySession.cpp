/*
 * @file TelemetrySession.cpp
 * @brief The QML-owned connection over the SDK's session and the panels' binding.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetrySession.hpp"
#include "ArrayReader.hpp"
#include "SessionLog.hpp"
#include "TelemetryLink.hpp"
#include "Telling.hpp"
#include <Telemetry/UX/NumberArrays.hpp>
#include <Telemetry/UX/ValueReader.hpp>
#include <Telemetry/UX/WatchSource.hpp>
#include <QtCore/QTimer>
#include <algorithm>
#include <utility>

namespace telemetry::ux {
using integration::qt::ConnectionSession;

TelemetrySession::TelemetrySession(QObject* parent) : TelemetrySession(std::make_unique<Own>(), parent)
{}

TelemetrySession::TelemetrySession(std::unique_ptr<Own> own, QObject* parent)
    : QObject(parent), own_(std::move(own)), session_(own_->session), binding_(own_->binding), provider_(binding_.createProvider())
{
	prepare(nullptr);
	connect(&again_, &QTimer::timeout, this, &TelemetrySession::begin);
	connect(&own_->quiet, &QuietClose::closingChanged, this, [this] { refuse({}); });
	// The panels' words name the device once it has said its name.
	connect(this, &TelemetrySession::deviceChanged, this, [this] { provider_->setDeviceName(deviceName()); });
}

TelemetrySession::TelemetrySession(ConnectionSession& connection, QtConnectionBinding& binding, DynamicConfiguratorProvider& provider,
                                   QObject* parent)
    : QObject(parent), session_(connection), binding_(binding), provider_(&provider), allowChanges_(binding.programAllows())
{
	prepareOver(nullptr);
}

TelemetrySession::TelemetrySession(ConnectionSession& connection, QtConnectionBinding& binding, DynamicConfiguratorProvider& provider,
                                   TelemetryLog& log, QObject* parent)
    : QObject(parent), session_(connection), binding_(binding), provider_(&provider), allowChanges_(binding.programAllows())
{
	prepareOver(&log);
}

void TelemetrySession::prepareOver(TelemetryLog* log)
{
	// An open() that was refused here says nothing of a connection the program has made since.
	connect(&session_, &ConnectionSession::stateChanged, this, [this] { refusal_.clear(); });
	connect(&binding_, &QtConnectionBinding::stateChanged, this, &TelemetrySession::followChanges);
	prepare(log);
	findArrays();
}

void TelemetrySession::prepare(TelemetryLog* log)
{
	again_.setSingleShot(true);
	// Before whoever hears of the state: with a device its arrays are there.
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::findArrays);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::remember);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::keep);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::stateChanged);
	connect(&session_, &ConnectionSession::admissionChanged, this, &TelemetrySession::findArrays);
	connect(&session_, &ConnectionSession::identityChanged, this, &TelemetrySession::deviceChanged);
	connect(provider_, &DynamicConfiguratorProvider::stateChanged, this, &TelemetrySession::putWatchPaths);
	// Last: it writes down what all of the above has made of a change.
	sessionLog_ = std::make_unique<SessionLog>(*this, bool(own_), log);
}

TelemetrySession::~TelemetrySession()
{
	// Its provider is the binding's, which goes with the members.
	delete reader_;
	delete arrays_;
	// Nothing is told to an object that is going.
	disconnect(&session_, nullptr, this, nullptr);
}

QString TelemetrySession::host() const
{
	return host_;
}

void TelemetrySession::setHost(const QString& host)
{
	if (host_ == host)
		return;
	host_ = host;
	readdressed();
}

int TelemetrySession::port() const
{
	return port_;
}

void TelemetrySession::setPort(int port)
{
	if (port_ == port)
		return;
	port_ = port;
	readdressed();
}

bool TelemetrySession::autoConnect() const
{
	return autoConnect_;
}

void TelemetrySession::setAutoConnect(bool automatic)
{
	if (autoConnect_ == automatic)
		return;
	autoConnect_ = automatic;
	Q_EMIT autoConnectChanged();
}

bool TelemetrySession::allowChanges() const
{
	return allowChanges_;
}

void TelemetrySession::setAllowChanges(bool allowed)
{
	if (allowChanges_ == allowed)
		return;
	allowChanges_ = allowed;
	if (reader_)
		reader_->allow(allowed);
	const Telling tell(*this);
	binding_.setMutationsAllowed(allowed);
	tell(&TelemetrySession::allowChangesChanged);
}

// The program gave its word to the binding: it is this session's too.
void TelemetrySession::followChanges()
{
	const bool allowed = binding_.programAllows();
	if (allowChanges_ == allowed)
		return;
	allowChanges_ = allowed;
	if (reader_)
		reader_->allow(allowed);
	Q_EMIT allowChangesChanged();
}

QStringList TelemetrySession::watchPaths() const
{
	return watchPaths_;
}

void TelemetrySession::setWatchPaths(const QStringList& paths)
{
	if (watchPaths_ == paths)
		return;
	watchPaths_ = paths;
	watchPathsPut_ = paths.isEmpty();
	putWatchPaths();
	Q_EMIT watchPathsChanged();
}

// Once the first device is there: what a group's path holds is the device's to
// say. From a turn of the event loop of its own: the provider says it is
// connected before its Watchlist is.
void TelemetrySession::putWatchPaths()
{
	if (watchPathsPut_ || !provider_->connected())
		return;
	QTimer::singleShot(0, this, [this] {
		if (!provider_->connected() || std::exchange(watchPathsPut_, true))
			return;
		// Refused in the middle of a change: its stateChanged comes back here.
		const QPointer<TelemetrySession> alive(this);
		const auto put = provider_->addWatchPaths(watchPaths_).value(QStringLiteral("status")).toString();
		if (alive)
			watchPathsPut_ = put != QStringLiteral("refused");
	});
}

int TelemetrySession::fieldInterval() const
{
	return fieldInterval_;
}

void TelemetrySession::setFieldInterval(int milliseconds)
{
	milliseconds = std::max(1, milliseconds);
	if (fieldInterval_ == milliseconds)
		return;
	fieldInterval_ = milliseconds;
	if (reader_)
		reader_->setInterval(milliseconds);
	Q_EMIT fieldIntervalChanged();
}

ValueReader* TelemetrySession::reader()
{
	if (reader_)
		return reader_;
	reader_ = new ValueReader(binding_);
	reader_->allow(allowChanges_);
	reader_->setInterval(fieldInterval_);
	// What the panels' Watchlist reads often enough is not asked for again.
	reader_->share([panels = provider_](WatchKey key) { return panels->polls(key) ? panels->watchIntervalMs() : -1; });
	reader_->tellWrites([this](const WriteNews& news) { sessionLog_->wrote(news); });
	connect(provider_, &DynamicConfiguratorProvider::watchCompleted, reader_, &ValueReader::arrived);
	connect(provider_, &DynamicConfiguratorProvider::stateChanged, reader_, &ValueReader::later);
	return reader_;
}

QStringList TelemetrySession::arrayPaths() const
{
	return arrayPaths_;
}

void TelemetrySession::findArrays()
{
	const auto storage = session_.ready() ? session_.storage() : nullptr;
	if (storage && storage == arraysOf_.lock())
		return;
	arraysOf_ = storage;
	auto found = storage ? number_arrays::paths(storage->schema, 1024) : QStringList{};
	if (arrayPaths_ == found)
		return;
	arrayPaths_ = std::move(found);
	Q_EMIT arrayPathsChanged();
}

ArrayReader* TelemetrySession::arrays()
{
	if (!arrays_)
		arrays_ = new ArrayReader(*this);
	return arrays_;
}

bool TelemetrySession::connected() const
{
	return session_.ready();
}

bool TelemetrySession::connecting() const
{
	return session_.connecting();
}

QString TelemetrySession::problem() const
{
	if (!refusal_.isEmpty())
		return refusal_;
	if (const auto now = session_.lastError(); !now.isEmpty() || session_.ready())
		return now;
	// A device that gives its files and no values is no error of the session's.
	return session_.filesOnly() ? session_.limitationText() : lastProblem_;
}

// The session clears its error at each attempt: tried again every few seconds,
// the reason would come and go.
void TelemetrySession::remember()
{
	// In open() the session still tells the reason of before, for the last time. And a
	// connection the program opens is not tried again from here: each attempt is a new one.
	if (openedAnew_ || !own_)
		return;
	if (session_.ready() || session_.filesOnly())
		lastProblem_.clear();
	else if (const auto now = session_.lastError(); !now.isEmpty())
		lastProblem_ = now;
}

QStringList TelemetrySession::missing() const
{
	return missing_;
}

void TelemetrySession::lacks(const QObject* element, const QStringList& paths)
{
	if (paths.isEmpty())
		lacking_.remove(element);
	else
		lacking_.insert(element, paths);
	if (std::exchange(missingQueued_, true))
		return;
	// From a turn of its own and once for all: a device that comes or goes is
	// told by every element.
	QTimer::singleShot(0, this, [this] {
		missingQueued_ = false;
		QStringList all;
		for (const auto& each : std::as_const(lacking_))
			all += each;
		all.sort();
		all.removeDuplicates();
		if (missing_ == all)
			return;
		missing_ = all;
		Q_EMIT missingChanged();
	});
}

bool TelemetrySession::trying() const
{
	return session_.connecting() || (!session_.ready() && again_.isActive());
}

Status TelemetrySession::status() const
{
	return connected() ? Status::Ok : connecting() ? Status::Waiting : problem().isEmpty() ? Status::Idle : Status::Failed;
}

QString TelemetrySession::deviceName() const
{
	return session_.deviceName();
}

DynamicConfiguratorProvider* TelemetrySession::provider() const
{
	return provider_;
}

TelemetryLog* TelemetrySession::log() const
{
	return &sessionLog_->log();
}

ConnectionSession* TelemetrySession::connection()
{
	return &session_;
}

void TelemetrySession::refuse(const QString& why)
{
	if (refusal_ == why)
		return;
	refusal_ = why;
	if (!why.isEmpty())
		sessionLog_->refused(why);
	Q_EMIT stateChanged();
}

void TelemetrySession::readdressed()
{
	const Telling tell(*this);
	tell(&TelemetrySession::addressChanged);
	if (tell)
		refuse({});
}

TelemetryLink* TelemetrySession::link() const
{
	return link_;
}

void TelemetrySession::setLink(TelemetryLink* link)
{
	if (link_ == link)
		return;
	if (link_)
		disconnect(link_, nullptr, this, nullptr);
	link_ = link;
	if (link_)
		connect(link_, &TelemetryLink::changed, this, [this] { refuse({}); });
	const Telling tell(*this);
	tell(&TelemetrySession::linkChanged);
	if (tell)
		refuse({});
}

bool TelemetrySession::open()
{
	if (!own_) {
		refuse(tr("The program opens this connection itself."));
		return false;
	}
	if (own_->quiet.closing() || session_.ready() || session_.connecting())
		return begin();
	// Asked for anew, for another device perhaps: the reason of before is past.
	const QPointer<TelemetrySession> alive(this);
	lastProblem_.clear();
	openedAnew_ = true;
	const bool begun = begin();
	if (alive)
		openedAnew_ = false;
	if (alive && refusal_.isEmpty())
		sessionLog_->opened();
	return begun;
}

bool TelemetrySession::begin()
{
	if (own_->quiet.closing()) {
		refuse(tr("The connection is closing: the requests on the wire are being answered first."));
		return false;
	}
	if (session_.ready() || session_.connecting())
		return false;
	if (link_) {
		auto transport = link_->transport();
		if (!transport) {
			refuse(link_->problem());
			return false;
		}
		const QPointer<TelemetrySession> alive(this);
		refuse({});
		if (!alive)
			return false;
		wanted_ = true;
		if (openedAnew_)
			sessionLog_->opening(link_->label());
		const bool begun = session_.connectTransport(std::move(transport));
		if (alive)
			keep();
		return begun;
	}
	const auto host = host_.trimmed();
	if (host.isEmpty()) {
		refuse(tr("No device address is given."));
		return false;
	}
	if (port_ < 1 || port_ > 65535) {
		refuse(tr("%1 is no port: a port is 1 to 65535.").arg(port_));
		return false;
	}
	const QPointer<TelemetrySession> alive(this);
	refuse({});
	if (!alive)
		return false;
	wanted_ = true;
	if (openedAnew_)
		sessionLog_->opening(QStringLiteral("%1:%2").arg(host).arg(port_));
	const bool begun = session_.connectTcpReference(host, static_cast<quint16>(port_));
	if (alive)
		keep();
	return begun;
}

// Wanted and not there: made again after a while, where the program asked for it.
// A device that serves its files only is there.
void TelemetrySession::keep()
{
	const bool missing = wanted_ && !session_.ready() && !session_.connecting() && !session_.filesOnly();
	if (!missing || reconnectInterval_ <= 0)
		again_.stop();
	else if (!again_.isActive())
		again_.start(reconnectInterval_);
}

int TelemetrySession::reconnectInterval() const
{
	return reconnectInterval_;
}

void TelemetrySession::setReconnectInterval(int milliseconds)
{
	milliseconds = std::max(0, milliseconds);
	if (reconnectInterval_ == milliseconds)
		return;
	reconnectInterval_ = milliseconds;
	const bool was = trying();
	again_.stop();
	keep();
	const Telling tell(*this);
	tell(&TelemetrySession::stateChanged, was != trying());
	tell(&TelemetrySession::reconnectIntervalChanged);
}

void TelemetrySession::close()
{
	if (!own_)
		return;
	sessionLog_->cancelled();
	wanted_ = false;
	again_.stop();
	const QPointer<TelemetrySession> alive(this);
	refuse({});
	if (!alive || own_->quiet.closing())
		return;
	// A request on the wire cut off by the disconnect leaves the session to be recovered
	// from the same peer: the shared quiet close answers what is out first.
	own_->quiet.close();
}

DynamicConfiguratorProvider* TelemetrySession::newProvider()
{
	auto* provider = binding_.createProvider();
	provider->setDeviceName(deviceName());
	log()->follow(provider);
	connect(this, &TelemetrySession::deviceChanged, provider,
	        [this, provider] { provider->setDeviceName(deviceName()); });
	return provider;
}

void TelemetrySession::classBegin()
{}

void TelemetrySession::componentComplete()
{
	if (autoConnect_)
		open();
}

} // namespace telemetry::ux
