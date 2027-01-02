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
// The first store with another firmware, which has no files but the connection's own.
// And three whose files can be written: a store; another one of the same make, with the same files; and one that does not say who it is. And a store that has
// two files of one name, otherPlan too.
enum class Who { Pump, Other, Newer, Nameless, OtherNameless, NewerNameless, Kitchen, Bare, EmptyStore, Store, OtherStore, NamelessStore, TwoPlans };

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

// What a store has: a table of 5,000 bytes, which is written in five pieces and kept, a text that it has forgotten after a restart, and one that is only read.
inline const QString plan = QStringLiteral("/cfg/plan.csv");
inline const QString otherPlan = QStringLiteral("/old/plan.csv");
inline const QString note = QStringLiteral("/cfg/note.txt");
inline const QString fixed = QStringLiteral("/cfg/fixed.txt");
inline const QString table = QStringLiteral("/cfg/table.bin"); // 300,000 bytes
// What goes wrong with it, once. The line is cut after it has taken the first piece, one in the middle, or the last, and before it answers; so with
// what it is told to keep, and with what is read back. It refuses the first piece, or a later one; it cannot keep it; and it starts anew in the middle.
// And it says that it has taken the whole file, and has not.
enum class Wrong { Nothing, LosesFirst, LosesLater, LosesLast, LosesSave, LosesReadBack, RefusesFirst, RefusesLater, Full, Restarts, Ignores };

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
	// Half of that file of the thermostat, or of the plan of the first store, is all that can be read; "" mends all.
	void breaks(const QString& path);
	// So many questions about what stands in a file of the stores are answered with "not now".
	void busy(int answers);
	int busy() const;
	// How long every answer of the devices is on its way, in milliseconds.
	void slow(int milliseconds);
	// Or a serial line of so many bits a second, ten to a byte, each way for itself; 0 is none.
	void baud(int bitsPerSecond);
	// Bytes that have come from the host.
	qint64 received() const;
	// What was asked for, one after the other: the first bytes of each request.
	QList<QByteArray> requests() const;
	// Of a store: what goes wrong next; how many bytes of files anybody has written to any of them; what it holds; and that it starts anew.
	void goesWrong(Wrong how);
	qint64 written() const;
	QByteArray held(Who who, const QString& path) const;
	void restart(Who who);
	// Somebody has written that there, by another way.
	void puts(Who who, const QString& path, const QByteArray& bytes);
	// It is called so from the next connection on, and has that ID.
	void named(Who who, const char* name, const char* id = nullptr);

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

// Until it is so, as a program waits: for the next event and not asleep, which costs 15 ms a turn on Windows.
bool await(const std::function<bool()>& done, int milliseconds = 10000);

// What the device has is said, for the copy `copy`. On a busy computer a piece may take too long for one that nobody waits for: then it is the button, as a person would.
inline bool sees(telemetry::ux::TelemetryFiles& files, const QString& copy, const std::function<bool()>& said, int milliseconds = 8000)
{
	bool pressed = false;
	return await([&] {
		if (said())
			return true;
		const auto trouble = files.troubleOf(copy);
		for (const auto& way : trouble.value(QStringLiteral("ways")).toList())
			if (!pressed && way.toMap().value(QStringLiteral("way")) == QStringLiteral("check"))
				pressed = files.goOn(trouble.value(QStringLiteral("id")).toString(), QStringLiteral("check"));
		return false;
	}, milliseconds);
}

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
// A copy changed in the tabs, and a window that closes over it (leaving.cpp).
const std::vector<std::pair<const char*, void (*)()>>& leavingScenarios();
// A device with two files of one name (twins.cpp).
const std::vector<std::pair<const char*, void (*)()>>& twinScenarios();
// A copy written back, and everything that can go wrong with that (writes.cpp).
const std::vector<std::pair<const char*, void (*)()>>& writeScenarios();
// What a cut has left, read again by itself (looks.cpp).
const std::vector<std::pair<const char*, void (*)()>>& lookScenarios();
// What is written to this disk, and when (disk.cpp); and a program that ends in the way argv[2] as it has given some of it to be written.
const std::vector<std::pair<const char*, void (*)()>>& diskScenarios();
int endsSo(int argc, char** argv);
// What a recorder keeps (recorder.cpp).
const std::vector<std::pair<const char*, void (*)()>>& recordScenarios();
} // namespace files
#endif
