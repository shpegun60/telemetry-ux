// A serial link of the check's own: Qt wants a type of QML in a header. MIT.
#ifndef TELEMETRY_TESTS_QML_PROGRAM_UART_HPP
#define TELEMETRY_TESTS_QML_PROGRAM_UART_HPP
#pragma once
#include <Telemetry/TelemetryLink.hpp>
#include <integration/qt/TcpTransport.hpp>
#include <QtCore/QStringList>
#include <memory>

// A serial link as the bar sees one, with a device on TCP behind it.
class Uart : public telemetry::ux::TelemetryLink {
	Q_OBJECT
	QML_ELEMENT
	Q_PROPERTY(QString portName READ portName WRITE setPortName NOTIFY changed)
	Q_PROPERTY(int baudRate READ baudRate WRITE setBaudRate NOTIFY changed)
	Q_PROPERTY(QStringList ports READ ports NOTIFY portsChanged)
	Q_PROPERTY(QStringList portDescriptions READ portDescriptions NOTIFY portsChanged)
public:
	explicit Uart(QObject* parent = nullptr) : TelemetryLink(parent)
	{}
	QString portName() const { return port_; }
	void setPortName(const QString& name)
	{
		if (port_ == name)
			return;
		port_ = name;
		Q_EMIT changed();
	}
	int baudRate() const { return baud_; }
	void setBaudRate(int rate)
	{
		if (baud_ == rate)
			return;
		baud_ = rate;
		Q_EMIT changed();
	}
	QStringList ports() const { return known_; }
	QStringList portDescriptions() const { return words_; }
	Q_INVOKABLE void refreshPorts()
	{
		if (known_ == there)
			return;
		known_ = there;
		words_ = said;
		Q_EMIT portsChanged();
	}
	QString label() const override { return QStringLiteral("%1 at %2 baud").arg(port_).arg(baud_); }
	QString problem() const override { return port_.isEmpty() ? QStringLiteral("No serial port is named.") : QString{}; }
	std::unique_ptr<telemetry::integration::qt::SessionTransport> transport() const override
	{
		if (!problem().isEmpty())
			return {};
		auto made = std::make_unique<telemetry::integration::qt::TcpTransport>();
		made->setTarget(QStringLiteral("127.0.0.1"), behind);
		return made;
	}

	// What is plugged into this computer now, and the device behind each port.
	static inline QStringList there, said;
	static inline quint16 behind = 0;

Q_SIGNALS:
	void portsChanged();

private:
	QString port_;
	QStringList known_, words_;
	int baud_ = 115200;
};
#endif
