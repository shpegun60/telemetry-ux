/*
 * @file SerialLink.cpp
 * @brief A device behind a serial port, over the SDK's SerialTransport.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "SerialLink.hpp"
#include <integration/qt/SerialTransport.hpp>
#include <algorithm>

namespace telemetry::ux {
using integration::qt::SerialTransport;

namespace {
// What refreshPorts() waits for the drivers, at most.
constexpr int patienceMs = 100;

// As the system's own tools name it: "COM6", and "ttyACM0" for /dev/ttyACM0.
QString shortName(const QString& port)
{
	return port.startsWith(QLatin1StringView("/dev/")) ? port.sliced(5) : port;
}
} // namespace

SerialLink::SerialLink(QObject* parent) : TelemetryLink(parent)
{
	connect(&computer_, &integration::qt::SerialPorts::changed, this, [this] {
		known_ = true;
		Q_EMIT portsChanged();
	});
	refreshPorts();
}

QString SerialLink::portName() const
{
	return portName_;
}

void SerialLink::setPortName(const QString& name)
{
	if (portName_ == name.trimmed())
		return;
	portName_ = name.trimmed();
	Q_EMIT changed();
}

int SerialLink::baudRate() const
{
	return baudRate_;
}

void SerialLink::setBaudRate(int rate)
{
	if (baudRate_ == rate)
		return;
	baudRate_ = rate;
	Q_EMIT changed();
}

QStringList SerialLink::ports() const
{
	QStringList names;
	for (const auto found = computer_.ports(); const auto& port : found)
		names.append(shortName(port.name));
	return names;
}

QStringList SerialLink::portDescriptions() const
{
	QStringList words;
	for (const auto found = computer_.ports(); const auto& port : found)
		words.append(port.description);
	return words;
}

QString SerialLink::likelyPort() const
{
	// Those on USB come first.
	const auto found = computer_.ports();
	const auto usb = std::ranges::count_if(found, [](const auto& port) { return port.usb; });
	return usb == 1 ? shortName(found.first().name) : QString{};
}

bool SerialLink::portsKnown() const
{
	return known_;
}

void SerialLink::refreshPorts()
{
	computer_.look(patienceMs);
}

void SerialLink::lookForPorts()
{
	computer_.look();
}

QString SerialLink::label() const
{
	return portName_.isEmpty() ? QString{} : tr("%1 at %L2 baud").arg(portName_).arg(baudRate_);
}

QString SerialLink::problem() const
{
	if (portName_.isEmpty())
		return tr("No serial port is named.");
	if (baudRate_ < qint64(SerialTransport::minBaudRate()) || baudRate_ > qint64(SerialTransport::maxBaudRate()))
		return tr("%L1 baud is not one this link takes: %L2 to %L3.")
		    .arg(baudRate_)
		    .arg(SerialTransport::minBaudRate())
		    .arg(SerialTransport::maxBaudRate());
	return {};
}

std::unique_ptr<integration::qt::SessionTransport> SerialLink::transport() const
{
	if (!problem().isEmpty())
		return {};
	auto serial = std::make_unique<SerialTransport>();
	serial->setTarget(portName_, baudRate_);
	return serial;
}

} // namespace telemetry::ux
