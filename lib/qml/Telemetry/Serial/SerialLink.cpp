/*
 * @file SerialLink.cpp
 * @brief A device behind a serial port, over the SDK's SerialTransport.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "SerialLink.hpp"
#include <integration/qt/SerialTransport.hpp>
#include <QtSerialPort/QSerialPortInfo>
#include <algorithm>
#include <utility>

namespace telemetry::ux {
using integration::qt::SerialTransport;

SerialLink::SerialLink(QObject* parent) : TelemetryLink(parent)
{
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
	return ports_;
}

QStringList SerialLink::portDescriptions() const
{
	return descriptions_;
}

void SerialLink::refreshPorts()
{
	auto all = QSerialPortInfo::availablePorts();
	std::ranges::sort(all, {}, &QSerialPortInfo::portName);
	QStringList found, described;
	for (const auto& port : std::as_const(all)) {
		found.append(port.portName());
		described.append(port.description());
	}
	if (found == ports_ && described == descriptions_)
		return;
	ports_ = found;
	descriptions_ = described;
	Q_EMIT portsChanged();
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
