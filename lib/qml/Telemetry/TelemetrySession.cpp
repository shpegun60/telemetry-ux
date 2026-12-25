/*
 * @file TelemetrySession.cpp
 * @brief The QML-owned connection over the SDK's session and the panels' binding.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetrySession.hpp"
#include "ArrayReader.hpp"
#include "TelemetryLink.hpp"
#include "Telling.hpp"
#include <Telemetry/UX/ValueReader.hpp>
#include <Telemetry/UX/WatchSource.hpp>
#include <QtCore/QTimer>
#include <algorithm>
#include <utility>

namespace telemetry::ux {
using integration::qt::ConnectionSession;

TelemetrySession::TelemetrySession(QObject* parent)
    : QObject(parent), provider_(binding_.createProvider())
{
	again_.setSingleShot(true);
	connect(&again_, &QTimer::timeout, this, &TelemetrySession::begin);
	connect(&quiet_, &QuietClose::closingChanged, this, [this] { refuse({}); });
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::remember);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::keep);
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::stateChanged);
	connect(&session_, &ConnectionSession::identityChanged, this, &TelemetrySession::deviceChanged);
	connect(provider_, &DynamicConfiguratorProvider::stateChanged, this, &TelemetrySession::putWatchPaths);
	// The panels' words name the device once it has said its name.
	connect(this, &TelemetrySession::deviceChanged, this, [this] { provider_->setDeviceName(deviceName()); });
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
	connect(provider_, &DynamicConfiguratorProvider::watchCompleted, reader_, &ValueReader::arrived);
	connect(provider_, &DynamicConfiguratorProvider::stateChanged, reader_, &ValueReader::later);
	return reader_;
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
	// In open() the session still tells the reason of before, for the last time.
	if (openedAnew_)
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

ConnectionSession* TelemetrySession::connection()
{
	return &session_;
}

void TelemetrySession::refuse(const QString& why)
{
	if (refusal_ == why)
		return;
	refusal_ = why;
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
	if (quiet_.closing() || session_.ready() || session_.connecting())
		return begin();
	// Asked for anew, for another device perhaps: the reason of before is past.
	const QPointer<TelemetrySession> alive(this);
	lastProblem_.clear();
	openedAnew_ = true;
	const bool begun = begin();
	if (alive)
		openedAnew_ = false;
	return begun;
}

bool TelemetrySession::begin()
{
	if (quiet_.closing()) {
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
	wanted_ = false;
	again_.stop();
	const QPointer<TelemetrySession> alive(this);
	refuse({});
	if (!alive || quiet_.closing())
		return;
	// A request on the wire cut off by the disconnect leaves the session to be recovered
	// from the same peer: the shared quiet close answers what is out first.
	quiet_.close();
}

DynamicConfiguratorProvider* TelemetrySession::newProvider()
{
	auto* provider = binding_.createProvider();
	provider->setDeviceName(deviceName());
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
