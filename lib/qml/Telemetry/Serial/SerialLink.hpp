/*
 * @file SerialLink.hpp
 * @brief A device behind a serial port, for a TelemetrySession.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   import Telemetry.Serial
 *   TelemetrySession { id: dev; autoConnect: true; link: SerialLink { portName: "COM6" } }
 *   ComboBox { model: link.ports; onActivated: link.portName = currentText }
 *
 * 8 data bits, no parity, one stop bit, no flow control: the other end has the
 * same. The device speaks the SDK's serial profile, COBS frames with a CRC.
 */
#ifndef TELEMETRY_UX_SERIAL_LINK_HPP
#define TELEMETRY_UX_SERIAL_LINK_HPP
#pragma once
#include <Telemetry/TelemetryLink.hpp>
#include <QtCore/QStringList>

namespace telemetry::ux {

class SerialLink : public TelemetryLink {
	Q_OBJECT
	QML_ELEMENT
	// "COM6", "/dev/ttyACM0".
	Q_PROPERTY(QString portName READ portName WRITE setPortName NOTIFY changed)
	Q_PROPERTY(int baudRate READ baudRate WRITE setBaudRate NOTIFY changed)
	// This computer's serial ports, as refreshPorts() last found them.
	Q_PROPERTY(QStringList ports READ ports NOTIFY portsChanged)
	// What each of them is, in the same order: "STMicroelectronics STLink Virtual
	// COM Port"; "" where the system says nothing. May still change.
	Q_PROPERTY(QStringList portDescriptions READ portDescriptions NOTIFY portsChanged)
public:
	explicit SerialLink(QObject* parent = nullptr);
	QString portName() const;
	void setPortName(const QString& name);
	int baudRate() const;
	void setBaudRate(int rate);
	QStringList ports() const;
	QStringList portDescriptions() const;
	Q_INVOKABLE void refreshPorts();

	QString label() const override;
	QString problem() const override;
	std::unique_ptr<integration::qt::SessionTransport> transport() const override;

Q_SIGNALS:
	void portsChanged();

private:
	QString portName_;
	QStringList ports_, descriptions_;
	int baudRate_ = 115200;
};

} // namespace telemetry::ux
#endif
