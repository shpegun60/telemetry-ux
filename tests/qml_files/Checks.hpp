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
// firmware; two that do not say who they are, and one of these with another firmware; a thermostat with a day's work of files, and
// it as it leaves the works, with the connection's own files alone.
enum class Who { Pump, Other, Newer, Nameless, OtherNameless, NewerNameless, Kitchen, Bare };

inline const QString settings = QStringLiteral("/cfg/settings.csv"); // 40 bytes
inline const QString events = QStringLiteral("/logs/events.csv");    // 300 bytes
inline const QString capture = QStringLiteral("/data/capture.bin");  // 60,000 bytes, long enough to be interrupted

// What the thermostat has: "/logs/2026-12-25.csv", "/logs/2026-12-26.csv", "/logs/events.csv", "/logs/capture.bin" (200 KiB),
// "/config/settings.json", "/config/events.csv", "/config/service.key" (not to be read), "/notes.txt".
inline const QString day = QStringLiteral("/logs/2026-12-25.csv");
inline const QString week = QStringLiteral("/logs/events.csv");
inline const QString big = QStringLiteral("/logs/capture.bin");
inline const QString json = QStringLiteral("/config/settings.json");
inline const QString notes = QStringLiteral("/notes.txt");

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
	// Half of that file of the thermostat is all that can be read; "" mends all.
	void breaks(const QString& path);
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
// From now on what is freed is written over, so whoever reads it afterwards is seen; on Windows, for elsewhere the sanitizers
// do it (Poison.cpp).
void poison(bool on);
// What the review of them found (edges.cpp).
const std::vector<std::pair<const char*, void (*)()>>& edgeScenarios();
// Random orders of events, and a program ended by force (orders.cpp); reads() is that program, "child <port> <folder>".
const std::vector<std::pair<const char*, void (*)()>>& orderScenarios();
int reads(const QStringList& arguments);
// The two panels in windows (panels.cpp).
const std::vector<std::pair<const char*, void (*)()>>& panelScenarios();
// What a recorder keeps (recorder.cpp).
const std::vector<std::pair<const char*, void (*)()>>& recordScenarios();
} // namespace files
#endif
