// A serial link of the check's own: Qt wants a type of QML in a header. MIT.
#ifndef TELEMETRY_TESTS_QML_PROGRAM_UART_HPP
#define TELEMETRY_TESTS_QML_PROGRAM_UART_HPP
#pragma once
#include <Telemetry/TelemetryLink.hpp>
#include <integration/qt/LinkTransport.hpp>
#include <integration/qt/TcpLink.hpp>
#include <integration/tcp/ProfileFramer.hpp>
#include <QtCore/QStringList>
#include <QtQml/QQmlProperty>
#include <memory>

// Everything a label has said, in its order, however short a time.
class Heard : public QObject {
	Q_OBJECT
public:
	explicit Heard(QObject* label) : label_(label)
	{
		QQmlProperty(label, QStringLiteral("text")).connectNotifySignal(this, SLOT(hear()));
	}
	QStringList words;
public Q_SLOTS:
	void hear() { words << label_->property("text").toString(); }

private:
	QObject* label_;
};

// Over TCP, and it says that it is a port, as a serial one says it.
class Behind final : public telemetry::integration::qt::LinkTransport {
	Q_OBJECT
public:
	explicit Behind(const QString& port, quint16 device)
	    : LinkTransport(std::make_unique<telemetry::integration::qt::TcpLink>(2 * qint64(telemetry::integration::tcp::ProfileFramer::frameBytes)),
	                    std::make_unique<telemetry::integration::tcp::ProfileFramer>(), Options{60000, QStringLiteral("Serial")}),
	      name_(port), device_(device)
	{}
	QString target() const override { return QStringLiteral("serial:") + name_; }
	void open(telemetry::integration::qt::Opening opening) override
	{
		static_cast<telemetry::integration::qt::TcpLink&>(link()).setTarget(QStringLiteral("127.0.0.1"), device_);
		discover(opening);
	}
	// A line that loses what it carries, as a serial one may: what is late is asked after (SDK 1.7.0).
	int doubtMs(std::size_t, std::size_t, std::size_t) const noexcept override { return 200; }
	// In the words of SerialTransport.
	QString unanswered() const override
	{
		return lost() != Lost::Nothing ? QStringLiteral("The line on %1 loses answers: a set of values was asked for three times and did not arrive. A shorter or a shielded cable helps, or a lower baud rate.").arg(name_)
		       : gaveUp() || silent()  ? QStringLiteral("The device on %1 stopped answering. Connect again when it runs.").arg(name_)
		                               : QString{};
	}

private:
	QString name_;
	quint16 device_;
};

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
		return std::make_unique<Behind>(port_, behind);
	}

	// What is plugged into this computer now, and the device behind each port.
	static inline QStringList there, said;
	static inline quint16 behind = 0;

Q_SIGNALS:
	void portsChanged();

protected:
	QString port_;
	QStringList known_, words_;
	int baud_ = 115200;
};

// One that also says which port is likely the device, and looks for them without waiting.
class UsbUart : public Uart {
	Q_OBJECT
	QML_ELEMENT
	Q_PROPERTY(QString likelyPort READ likelyPort NOTIFY portsChanged)
	Q_PROPERTY(bool portsKnown READ portsKnown NOTIFY portsChanged)
public:
	explicit UsbUart(QObject* parent = nullptr) : Uart(parent)
	{}
	QString likelyPort() const { return likely_; }
	bool portsKnown() const { return known; }
	Q_INVOKABLE void refreshPorts()
	{
		++waits;
		find();
	}
	Q_INVOKABLE void lookForPorts()
	{
		++looks;
		find();
	}

	static inline QString likely;
	static inline bool known = true;
	int waits = 0, looks = 0;

private:
	void find()
	{
		if (known_ == there && likely_ == likely)
			return;
		known_ = there;
		words_ = said;
		likely_ = likely;
		Q_EMIT portsChanged();
	}

	QString likely_;
};
#endif
