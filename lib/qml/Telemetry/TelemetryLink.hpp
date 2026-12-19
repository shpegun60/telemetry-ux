/*
 * @file TelemetryLink.hpp
 * @brief Another way to a device than TCP at a host and a port.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 *   import Telemetry.Serial
 *   TelemetrySession { id: dev; link: SerialLink { portName: "COM6"; baudRate: 115200 } }
 *
 * A link is settings, not a connection: the session opens it at its next open(),
 * as it would an address. A module of its own makes each one, so a program
 * without it links nothing of that medium.
 */
#ifndef TELEMETRY_UX_TELEMETRY_LINK_HPP
#define TELEMETRY_UX_TELEMETRY_LINK_HPP
#pragma once
#include <integration/qt/SessionTransport.hpp>
#include <QtCore/QObject>
#include <QtQml/qqmlregistration.h>
#include <memory>

namespace telemetry::ux {

class TelemetryLink : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("A link of its own module is made: SerialLink of Telemetry.Serial.")
	// What it connects to, as a person says it: "COM6 at 115200 baud".
	Q_PROPERTY(QString label READ label NOTIFY changed)
	// Why it cannot be opened now; "" when it can.
	Q_PROPERTY(QString problem READ problem NOTIFY changed)
public:
	[[nodiscard]] virtual QString label() const = 0;
	[[nodiscard]] virtual QString problem() const = 0;
	// A transport given where it connects, for the session to open; null
	// while problem() says why not.
	[[nodiscard]] virtual std::unique_ptr<integration::qt::SessionTransport> transport() const = 0;

Q_SIGNALS:
	void changed();

protected:
	explicit TelemetryLink(QObject* parent = nullptr) : QObject(parent)
	{}
};

} // namespace telemetry::ux
#endif
