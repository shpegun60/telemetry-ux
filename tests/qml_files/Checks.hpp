// The devices behind the checks of a session's files, at one address, in a thread of their own. MIT.
#ifndef TELEMETRY_TESTS_FILES_CHECKS_HPP
#define TELEMETRY_TESTS_FILES_CHECKS_HPP
#pragma once
#include "../qml_session/PanelChecks.hpp"
#include <Telemetry/TelemetryFiles.hpp>
#include <Telemetry/TelemetryLog.hpp>
#include <Telemetry/TelemetrySession.hpp>
#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <functional>
#include <memory>

namespace files {
// Who answers at the address: a pump; another pump of the same make, with the same files; the first with another
// firmware; and two that do not say who they are.
enum class Who { Pump, Other, Newer, Nameless, OtherNameless };

inline const QString settings = QStringLiteral("/cfg/settings.csv"); // 40 bytes
inline const QString events = QStringLiteral("/logs/events.csv");    // 300 bytes
inline const QString capture = QStringLiteral("/data/capture.bin");  // 60,000 bytes, long enough to be interrupted

// What that device has under the path.
QByteArray bytesOf(Who who, const QString& path);
// The folder of its copies, "Pump [L-0001]"; "" for one that does not say.
QString folderOf(Who who);

class Address {
public:
	explicit Address(Who who = Who::Pump);
	~Address();
	quint16 port() const;
	// The first byte of its file is another now.
	void change(Who who, const QString& path, char to);
	// The next connection reaches this one. And the present one is cut without a word.
	void turn(Who who);
	void cut();
	// How long every answer of the devices is on its way, in milliseconds.
	void slow(int milliseconds);
	// Bytes that have come from the host.
	qint64 received() const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

// Until it is so, as a program waits: for the next event and not asleep, which costs 15 ms a turn on Windows.
bool await(const std::function<bool()>& done, int milliseconds = 10000);

// Open to that address, and the device has said who it is.
bool connected(telemetry::ux::TelemetrySession& session);
bool connects(telemetry::ux::TelemetrySession& session);
// Nothing is read any more, and nothing waits but for an answer.
bool idle(telemetry::ux::TelemetryFiles& files);

QByteArray read(const QString& file);
bool write(const QString& file, const QByteArray& bytes);
// Every file under a folder, with its size and time.
QStringList listed(const QString& folder);

// A changed copy through every order of two events (copies.cpp).
const std::vector<std::pair<const char*, void (*)()>>& copyScenarios();
} // namespace files
#endif
