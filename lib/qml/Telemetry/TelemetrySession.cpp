/*
 * @file TelemetrySession.cpp
 * @brief The QML-owned connection over the SDK's session and the panels' binding.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "TelemetrySession.hpp"

namespace telemetry::ux {
using integration::qt::ConnectionSession;

TelemetrySession::TelemetrySession(QObject* parent)
    : QObject(parent), provider_(binding_.createProvider())
{
	connect(&session_, &ConnectionSession::stateChanged, this, &TelemetrySession::stateChanged);
	connect(&session_, &ConnectionSession::identityChanged, this, &TelemetrySession::deviceChanged);
	// The panels' words name the device once it has said its name.
	connect(this, &TelemetrySession::deviceChanged, this, [this] { provider_->setDeviceName(deviceName()); });
}

TelemetrySession::~TelemetrySession()
{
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
	Q_EMIT addressChanged();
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
	Q_EMIT addressChanged();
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
	return binding_.mutationsAllowed();
}

void TelemetrySession::setAllowChanges(bool allowed)
{
	if (allowChanges() == allowed)
		return;
	binding_.setMutationsAllowed(allowed);
	Q_EMIT allowChangesChanged();
}

bool TelemetrySession::connected() const
{
	return session_.ready();
}

bool TelemetrySession::connecting() const
{
	return session_.connecting();
}

QString TelemetrySession::error() const
{
	return refusal_.isEmpty() ? session_.lastError() : refusal_;
}

QString TelemetrySession::deviceName() const
{
	return session_.deviceName();
}

DynamicConfiguratorProvider* TelemetrySession::provider() const
{
	return provider_;
}

TrendHistory* TelemetrySession::history()
{
	return &history_;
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

bool TelemetrySession::open()
{
	if (session_.ready() || session_.connecting())
		return false;
	const auto host = host_.trimmed();
	if (host.isEmpty()) {
		refuse(tr("No device address is given."));
		return false;
	}
	if (port_ < 1 || port_ > 65535) {
		refuse(tr("%1 is no port: a port is 1 to 65535.").arg(port_));
		return false;
	}
	refuse({});
	return session_.connectTcpReference(host, static_cast<quint16>(port_));
}

void TelemetrySession::close()
{
	refuse({});
	session_.disconnect();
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
