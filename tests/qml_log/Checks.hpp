// The device behind the checks of the log, in a thread of its own so that it can take its time, and a window
// over a session with it. MIT.
#ifndef TELEMETRY_TESTS_LOG_CHECKS_HPP
#define TELEMETRY_TESTS_LOG_CHECKS_HPP
#pragma once
#include "../qml_session/PanelChecks.hpp"
#include <Telemetry/TelemetryLog.hpp>
#include <Telemetry/TelemetrySession.hpp>
#include <QtCore/QStringList>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <memory>

namespace logs {

// A thermostat: room/Temperature, room/Limit (5 to 30, and at night no more than 24), room/Fan (read-only),
// system/Restart (as long as it is told to take), system/Average (two numbers), system/Beep (never done).
class Device {
public:
	explicit Device(const char* name = "Thermostat", quint16 port = 0);
	~Device();
	quint16 port() const;
	// At night it takes no limit above 24.
	static void night(bool on);
	static void heat(float temperature);
	static void takes(int milliseconds);
	// Without a word, as when its cable is pulled.
	void gone();

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

// Every line of a log, the newest first: "Field  room/Limit = 22  written".
QStringList lines(telemetry::ux::TelemetryLog* log);
bool has(telemetry::ux::TelemetryLog* log, const QString& part);

// What the panels do in windows (panels.cpp).
const std::vector<std::pair<const char*, void (*)()>>& panelScenarios();
} // namespace logs
#endif
