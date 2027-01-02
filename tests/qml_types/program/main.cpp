// A program that has types of its device, or has none (doc/YourDeviceIn15Minutes.md): what its session does
// with another firmware, what stands in its window, and what Save does to its project. Which
// scenarios it has follows from the types it was built with, for it is one program. MIT.
#include "Devices.hpp"
#include "qml_session/PanelChecks.hpp"
#include "support/PlainContrast.hpp"
#include <Telemetry/DescriptionRows.hpp>
#include <Telemetry/Program.hpp>
#include <resource/BytesFile.hpp>
#include <Telemetry/Recording/TelemetryRecorder.hpp>
#include <Telemetry/TelemetryArray.hpp>
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <Telemetry/UX/QtConnectionBinding.hpp>
#include <integration/qt/DescriptionChanges.hpp>
#include <integration/qt/DeviceTypes.hpp>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
using checks::await;
using checks::visual;

namespace {
const QString noDevice = QStringLiteral("No device is connected."), refuses = QStringLiteral("This program refuses the device.");

QString shots(const QString& name)
{
	const auto folder = qEnvironmentVariable("TELEMETRY_SHOTS");
	return folder.isEmpty() ? QString{} : folder + QLatin1Char('/') + name + QStringLiteral(".png");
}

QByteArray read(const QString& path)
{
	QFile file(path);
	CHECK(file.open(QIODevice::ReadOnly));
	return file.readAll();
}

// A window with a session, what it shows inside a column, and the plot under it.
struct Shown {
	QQmlApplicationEngine engine;
	std::unique_ptr<QObject> root;
	QQuickWindow* window = nullptr;
	ux::TelemetrySession* session = nullptr;

	explicit Shown(const QString& inside, const QString& ofSession = {}, int width = 900, int height = 600, bool plain = false)
	{
		QQmlComponent component(&engine);
		component.setData(QStringLiteral(R"(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
%5 {
    width: %1; height: %2; visible: true
    %6
    TelemetrySession { id: dev; objectName: "session"; %3 }
    TelemetryField { id: temperature; session: dev; path: "room/Temperature" }
    TelemetryField { id: limit; session: dev; path: "room/Limit" }
    ColumnLayout {
        objectName: "all"
        anchors { fill: parent; margins: Type.padding }
        %4
        Label { objectName: "below"; text: temperature.text + " " + temperature.unit; font.pointSize: Type.heading * 2 }
        TelemetryPlot { session: dev; paths: ["room/Temperature", "room/Limit"]; Layout.fillWidth: true; Layout.fillHeight: true }
    }
}
)")
		                      .arg(width)
		                      .arg(height)
		                      .arg(ofSession, inside,
		                           plain ? QStringLiteral("ApplicationWindow") : QStringLiteral("TelemetryWindow"),
		                           plain ? QStringLiteral(R"(
    palette { window: "#f0f0f0"; windowText: "#000000"; base: "#ffffff"; text: "#000000"; button: "#f0f0f0"; buttonText: "#000000"
              highlight: "#0078d7"; highlightedText: "#ffffff"; mid: "#a0a0a0"; dark: "#a0a0a0"; light: "#ffffff"; midlight: "#e3e3e3" }
    Rectangle { anchors.fill: parent; color: Theme.surfaceWindow })")
		                                 : QString{})
		                      .toUtf8(),
		                  QUrl(QStringLiteral("qrc:/TypesCheckWindow.qml")));
		root.reset(component.create());
		if (!root)
			std::printf("%s\n", qUtf8Printable(component.errorString()));
		window = qobject_cast<QQuickWindow*>(root.get());
		session = root ? root->findChild<ux::TelemetrySession*>(QStringLiteral("session")) : nullptr;
		CHECK(window && session && QTest::qWaitForWindowExposed(window));
		checks::calm(window);
	}
	QQuickItem* item(const char* name) const { return visual(window->contentItem(), name); }
	QString text(const char* name) const
	{
		auto* found = item(name);
		return found ? found->property("text").toString() : QString{};
	}
	QStringList texts() const
	{
		QStringList all;
		checks::collect(window->contentItem(), all);
		return all;
	}
	void press(const char* name) const
	{
		checks::calm(window);
		auto* found = item(name);
		CHECK(found && found->isEnabled());
		found->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(window, Qt::Key_Space);
	}
	void picture(const QString& name) const
	{
		checks::calm(window);
		if (const auto path = shots(name); !path.isEmpty())
			CHECK(window->grabWindow().save(path));
	}
	void connect(int port) const
	{
		session->setPort(port);
		CHECK(session->open());
	}
	void refusedBy(int port) const
	{
		connect(port);
		CHECK(await([&] { return session->refused(); }));
		checks::calm(window);
	}
};

const QString bar = QStringLiteral("TelemetryConnectionBar { objectName: \"bar\"; session: dev; category: \"\"; Layout.fillWidth: true }");

// Every cell of the rows on show begins where the heading of its column does.
bool aligned(const Shown& shown)
{
	auto* list = shown.item("changesList");
	bool good = list && shown.item("changesHead0");
	for (int at = 0; good && at < 4; ++at) {
		QQuickItem* row = nullptr;
		QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, at));
		if (!row)
			break;
		int column = 0;
		for (const auto* part : {"changesPath", "changesWhat", "changesWas", "changesIs"}) {
			auto* cell = visual(row, part);
			auto* head = shown.item(qUtf8Printable(QStringLiteral("changesHead%1").arg(column++)));
			good = good && cell && head && std::abs(cell->mapToScene(QPointF{}).x() - head->mapToScene(QPointF{}).x()) < 1.5;
		}
	}
	return good;
}

bool all(const QStringList& texts, const std::function<bool(const QString&)>& holds)
{
	return std::all_of(texts.cbegin(), texts.cend(), holds);
}

void print(const QStringList& texts)
{
	for (const auto& text : texts)
		std::printf("  | %s\n", qUtf8Printable(text));
}

// Without types: any firmware, and nothing of a refusal.
void none()
{
	CHECK(qt::deviceTypes().isEmpty());
	House<house::kelvin> kelvin;
	Shown shown(bar + QStringLiteral("\nTelemetryRefusal { objectName: \"alone\"; session: dev; Layout.fillWidth: true }"));
	auto& session = *shown.session;
	CHECK(session.types().isEmpty() && !session.refused() && session.descriptionFile().isEmpty() && !session.savable() && !session.saved());
	CHECK(session.saveDescription() == QStringLiteral("There is nothing to save: this program refused no device."));
	shown.connect(kelvin.port());
	CHECK(await([&] { return session.connected() && !session.deviceName().isEmpty(); }) && !session.refused() && !shown.item("alone"));
	const auto device = session.device();
	CHECK(device.value(QStringLiteral("firmware")) == QStringLiteral("1.4.0") && device.value(QStringLiteral("name")) == QStringLiteral("Thermostat, kitchen"));
	CHECK(device.value(QStringLiteral("fingerprint")).toString().size() == 19 && !device.contains(QStringLiteral("builtFor")));
	session.close();
	CHECK(await([&] { return !session.connected(); }));
	// Types it does not have: said, and not tried again every time.
	session.setReconnectInterval(20);
	session.setTypes(QStringLiteral("thermostat"));
	CHECK(!session.open() && !session.trying() && session.types() == QStringLiteral("thermostat"));
	std::printf("  %s\n", qUtf8Printable(session.problem()));
	CHECK(session.problem().contains(QStringLiteral("no types called \"thermostat\"")) && !session.refused());
	QTest::qWait(150);
	CHECK(!session.trying() && !session.connecting() && kelvin.connections == 1);
	session.setTypes({});
	CHECK(session.open() && await([&] { return session.connected(); }));
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

// Built with types, and its linker left them out: it connects to nothing, says why, and has nothing to save.
void lost()
{
	CHECK(qt::deviceTypes().isEmpty() && qt::detail::expectDeviceTypes());
	House<house::right> right;
	Shown shown(bar, QStringLiteral("reconnectInterval: 20"));
	auto& session = *shown.session;
	session.setPort(right.port());
	shown.press("connectionButton");
	std::printf("  %s\n", qUtf8Printable(session.problem()));
	CHECK(session.problem().startsWith(QStringLiteral("This program was built with the types of its device, and they did not come into it")));
	CHECK(shown.text("connectionProblem") == session.problem() && shown.text("connectionState") == QStringLiteral("Not connected") && shown.text("connectionButton") == QStringLiteral("Connect"));
	CHECK(!session.refused() && !session.savable() && !shown.item("refusalSave") && !shown.item("refusalProblem"));
	QTest::qWait(150);
	CHECK(!session.trying() && right.connections == 0);
}

// Everything a program can want of a device at once, and the firmware changed under it: nothing of
// a value reaches the new one, counted there. Then the right one is back.
void refused()
{
	QTemporaryDir folder;
	auto right = std::make_unique<House<house::right>>();
	const auto port = right->port();
	ux::TelemetrySession session;
	session.setPort(port);
	session.setAllowChanges(true);
	session.setReconnectInterval(30);
	session.setFieldInterval(5);
	session.setWatchPaths({QStringLiteral("room"), QStringLiteral("zones")});
	auto& panels = *session.provider();
	ux::TelemetryField temperature, limit;
	ux::TelemetryArray wave;
	ux::TelemetryCommand restart;
	ux::TelemetryTraces curves;
	ux::TelemetryRecorder recorder;
	temperature.setPath(QStringLiteral("room/Temperature"));
	limit.setPath(QStringLiteral("room/Limit"));
	wave.setPath(QStringLiteral("room/Wave"));
	restart.setPath(QStringLiteral("system/Restart"));
	curves.setPaths({QStringLiteral("room/Temperature"), QStringLiteral("room/Limit")});
	recorder.setFile(folder.filePath(QStringLiteral("house.sqlite")));
	recorder.setPaths({QStringLiteral("room/Temperature")});
	recorder.setActive(true);
	for (ux::SessionElement* each : std::initializer_list<ux::SessionElement*>{&temperature, &limit, &wave, &restart, &curves, &recorder})
		each->setSession(&session);
	// It also writes, calls, polls and asks for pushes at every turn, whatever it was told.
	unsigned pushes = 0;
	bool asked = false;
	unsigned turn = 0;
	const auto want = [&] {
		// At every turn while there is no device for it. With one, now this and now that, and a pause: a program that
		// writes without any leaves the Watchlist no turn, on a slow computer for more than ten seconds.
		if (++turn; !session.connected() || turn % 8 == 0)
			(void)limit.write(25.0);
		if (!session.connected() || turn % 8 == 4)
			(void)restart.execute();
		panels.setWatchIntervalMs(20);
		panels.startWatch();
		// Refused: it could not be sent just then, and may be asked for again.
		if (const auto state = session.connection()->watchState(); state == qt::ConnectionSession::WatchState::Off || state == qt::ConnectionSession::WatchState::Refused)
			(void)session.connection()->watch({QStringLiteral("room/Temperature")}, qt::ConnectionSession::WatchOptions::every(20), [&pushes](const auto&, qint64) { ++pushes; });
		if (!std::exchange(asked, true))
			session.connection()->endpoint(QStringLiteral("room/Limit")).read<float>(&session, [&asked](const auto&) { asked = false; });
	};
	QTimer busy;
	QObject::connect(&busy, &QTimer::timeout, &session, want);
	QObject::connect(&session, &ux::TelemetrySession::stateChanged, &session, want);
	busy.start(10);
	CHECK(session.open());
	QElapsedTimer busyFor;
	busyFor.start();
	const bool all = await([&] { return temperature.available() && wave.available() && pushes > 3 && panels.watchActive() && recorder.recording() && house::writes > 1 && house::calls > 1 && right->values > 50; });
	std::printf("  after %lld ms: temperature %d, wave %d, %u pushes, watch %d, recording %d, %u writes, %u calls, %u values\n", static_cast<long long>(busyFor.elapsed()), temperature.available(), wave.available(),
	            pushes, panels.watchActive(), recorder.recording(), unsigned(house::writes), unsigned(house::calls), unsigned(right->values));
	CHECK(all);
	CHECK(!session.refused() && session.types() == QStringLiteral("typescheck") && session.device().value(QStringLiteral("firmware")) == QStringLiteral("1.4.0"));

	// Another firmware at the same address. It is found by the program itself, once.
	right.reset();
	CHECK(await([&] { return !session.connected(); }));
	house::reads = house::writes = house::calls = 0;
	unsigned told = 0;
	const auto pushed = pushes;
	House<house::kelvin> kelvin({.firmware = "1.5.0"}, quint16(port));
	QObject::connect(&session, &ux::TelemetrySession::stateChanged, &session, [&] { told += session.refused(); });
	CHECK(await([&] { return session.refused(); }, 30000));
	CHECK(!session.connected() && !session.connecting() && !session.trying() && session.status() == ux::Status::Failed && kelvin.connections == 1);
	CHECK(session.problem() == QStringLiteral("This program was built for another firmware. Connected: Thermostat, kitchen, firmware 1.5.0"));
	QTest::qWait(500);
	std::printf("  %u connections, %u requests of values, %u reads, %u writes, %u calls, told %u times\n", kelvin.connections, kelvin.values, house::reads, house::writes, house::calls, told);
	CHECK(kelvin.connections == 1 && kelvin.values == 0 && house::reads == 0 && house::writes == 0 && house::calls == 0 && pushes == pushed && told == 1);
	// Whoever waits for a value is told what is the matter, not that no device is there.
	for (const auto& words : {temperature.problem(), limit.problem(), limit.writeOutcomeText(), wave.problem(), restart.problem(), restart.outcomeText(), curves.problem(), recorder.problem()})
		std::printf("  | %s\n", qUtf8Printable(words));
	CHECK(temperature.problem() == refuses && limit.writeOutcomeText() == refuses && wave.problem() == refuses && restart.problem() == refuses && recorder.problem() == refuses);
	CHECK(temperature.status() == ux::Status::NoDevice && !temperature.available() && !limit.writable() && !restart.available() && session.missing().isEmpty());
	const auto device = session.device();
	CHECK(device.value(QStringLiteral("name")) == QStringLiteral("Thermostat, kitchen") && device.value(QStringLiteral("model")) == QStringLiteral("TH1") &&
	      device.value(QStringLiteral("firmware")) == QStringLiteral("1.5.0") && device.value(QStringLiteral("fingerprint")) != device.value(QStringLiteral("builtFor")) &&
	      device.value(QStringLiteral("builtFor")).toString().size() == 19 && session.deviceName().isEmpty());

	// What is wrong now is the refusal, with its reason, and no "Connect again" on it: that would be refused again.
	auto* problems = session.log()->problems();
	std::printf("%s\n%s\n", qUtf8Printable(problems->text({})), qUtf8Printable(session.log()->lines()->text()));
	CHECK(problems->errorCount() == 1 && problems->first().value(QStringLiteral("text")).toString().startsWith(session.problem()) && !problems->first().value(QStringLiteral("fix")).toBool());

	// The right firmware is back: Connect, and everything goes on.
	QObject::disconnect(&session, &ux::TelemetrySession::stateChanged, &session, nullptr);
	kelvin.listener.close();
	House<house::right> again({.firmware = "1.4.0"}, quint16(port));
	CHECK(again.connections == 0 && session.open() && !session.refused() && session.problem().isEmpty() && session.changes().isEmpty());
	CHECK(await([&] { return temperature.available() && limit.writable() && restart.available() && house::writes > 0; }) && session.problem().isEmpty());
	// It says who it is a moment after its values are there.
	CHECK(await([&] { return session.device().value(QStringLiteral("firmware")) == QStringLiteral("1.4.0") && problems->errorCount() == 0; }) && !session.device().contains(QStringLiteral("builtFor")));
	busy.stop();
	recorder.setActive(false);
	session.close();
	CHECK(await([&] { return !session.connected() && temperature.problem() == noDevice; }));
}

// What is told of a refusal: every kind of change by its name, and the SDK's own line for it.
void rows()
{
	House<house::mixed> mixed({.firmware = "2.0"});
	ux::TelemetrySession session;
	session.setPort(mixed.port());
	CHECK(session.changes().isEmpty() && session.open() && await([&] { return session.refused(); }));
	const auto rows = session.changes();
	QStringList whats, lines, order;
	for (const auto& row : rows) {
		const auto map = row.toMap();
		whats << map.value(QStringLiteral("what")).toString();
		order << map.value(QStringLiteral("weight")).toString() + QLatin1Char(' ') + whats.last() + QLatin1Char(' ') + map.value(QStringLiteral("path")).toString();
		lines << map.value(QStringLiteral("text")).toString();
		std::printf("  %-8s %-22s %-20s %-20s %s\n", qUtf8Printable(whats.last()), qUtf8Printable(map.value(QStringLiteral("path")).toString()), qUtf8Printable(map.value(QStringLiteral("was")).toString()),
		            qUtf8Printable(map.value(QStringLiteral("is")).toString()), qUtf8Printable(lines.last()));
	}
	auto told = lines, all = qt::descriptionChanges(describe<house::right>(), describe<house::mixed>()).lines();
	told.sort();
	all.sort();
	CHECK(told == all);
	// First what breaks the code, then what quietly means something else, then the rest; by path in each.
	const QStringList wanted{QStringLiteral("breaks type room/Level"),       QStringLiteral("breaks access room/Settings"), QStringLiteral("breaks gone room/Temperature"),
	                         QStringLiteral("misleads unit room/Limit"),     QStringLiteral("misleads range room/Limit"),   QStringLiteral("misleads order room/Settings"),
	                         QStringLiteral("misleads ask system/Restart"),
	                         QStringLiteral("minor added room/AirTemperature"), QStringLiteral("minor default room/Humidity"), QStringLiteral("minor step room/Humidity"),
	                         QStringLiteral("minor decimals room/Humidity")};
	for (const auto& each : order)
		std::printf("  %s\n", qUtf8Printable(each));
	CHECK(order == wanted);
	// Members of a struct that changed places: which, and where each was and is. What C++ writes in braces still compiles, and lands in others.
	const auto turned = rows[whats.indexOf(QStringLiteral("order"))].toMap();
	CHECK(turned.value(QStringLiteral("was")) == QStringLiteral("target 1st, mode 2nd") && turned.value(QStringLiteral("is")) == QStringLiteral("target 2nd, mode 1st") &&
	      turned.value(QStringLiteral("advice")) == QStringLiteral("Check your numbers; the build shows where"));
	for (const auto* what : {"added", "gone", "type", "access", "ask", "unit", "range", "step", "decimals", "default", "order"})
		CHECK(whats.contains(QLatin1String(what)));
	// A Command that a person is to be asked about now: a button of this program runs it with nobody asked, until it is changed.
	const auto row = [&rows, &whats](const char* what, const char* of) { return rows[whats.indexOf(QLatin1String(what))].toMap().value(QLatin1String(of)).toString(); };
	CHECK(row("ask", "was").isEmpty() && row("ask", "is") == QStringLiteral("\"The heating is off for a minute.\"") &&
	      row("ask", "text") == QStringLiteral("system/Restart asks before it runs now: \"The heating is off for a minute.\"") &&
	      row("ask", "advice") == QStringLiteral("Ask the person before you call it; the build shows where"));
	CHECK(row("decimals", "is") == QStringLiteral("1 decimal") && row("decimals", "advice") == QStringLiteral("Nothing to do"));
	const auto unit = rows[whats.indexOf(QStringLiteral("unit"))].toMap();
	CHECK(unit.value(QStringLiteral("path")) == QStringLiteral("room/Limit") && unit.value(QStringLiteral("was")) == QStringLiteral("\u00b0C") && unit.value(QStringLiteral("is")) == QStringLiteral("K") &&
	      unit.value(QStringLiteral("answer")) == false);
	CHECK(!session.otherDevice() && session.savable() && !session.saved());
	const auto file = QDir::fromNativeSeparators(session.descriptionFile());
	CHECK(file.endsWith(QStringLiteral("/device/descriptor.bin")) && QFileInfo(file).isAbsolute() && read(file) == describe<house::right>());

	// Asked for by a way that names no port, the refusal is past: what is said is of the new one.
	unsigned heard = 0;
	QObject::connect(&session, &ux::TelemetrySession::stateChanged, &session, [&heard] { ++heard; });
	session.setHost(QString{});
	CHECK(session.refused());
	CHECK(!session.open() && !session.refused() && session.changes().isEmpty() && heard > 0 && session.problem() == QStringLiteral("No device address is given."));
	// Pressed once more, it is past still, though nothing has been asked for since.
	CHECK(!session.open() && !session.refused());
	// The address is given: nothing is wrong any more, and the words of the refusal do not come back.
	session.setHost(QStringLiteral("127.0.0.1"));
	std::printf("  after it: \"%s\"\n", qUtf8Printable(session.problem()));
	CHECK(session.problem().isEmpty() && session.status() == ux::Status::Idle && !session.refused());
	session.close();
	CHECK(!session.refused() && session.problem().isEmpty());

	// By its names on purpose, beside the types: connected.
	session.setTypes(QStringLiteral(""));
	CHECK(session.types().isEmpty() && session.open() && await([&] { return session.connected(); }) && !session.refused());
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

// A device that gives no name; one that is another product; both with the bar.
void others()
{
	House<house::pump> pump({.name = "Pump 3", .model = "P3", .firmware = "1.5"});
	House<house::kelvin> nameless({.name = "", .model = "", .firmware = ""});
	Shown shown(bar);
	shown.refusedBy(nameless.port());
	CHECK(shown.text("refusalProblem") == QStringLiteral("This program was built for another firmware. Connected: a device without a name"));
	CHECK(shown.text("refusalSummary").startsWith(QStringLiteral("2 changes in this device.")) && shown.item("refusalSave"));
	CHECK(shown.text("refusalReplaces").contains(QStringLiteral("The program refuses this device now;")));
	shown.picture(QStringLiteral("refusal-nameless"));
	shown.refusedBy(pump.port());
	auto& session = *shown.session;
	CHECK(session.otherDevice() && !session.savable() && session.saveDescription() == QStringLiteral("This is another device: its description is not for this program."));
	CHECK(shown.text("refusalProblem") == QStringLiteral("This is another device: Pump 3, firmware 1.5"));
	print(shown.texts());
	CHECK(!shown.item("refusalSave") && !shown.item("refusalChanges") && !shown.item("refusalSummary") && !shown.item("refusalFingerprints"));
	CHECK(shown.text("refusalAdvice").startsWith(QStringLiteral("This program works with only the device it was built for.")));
	shown.picture(QStringLiteral("refusal-other"));
}

// A device that serves a file and no description: there is nothing to compare or to save.
void undescribed()
{
	static constexpr std::array<std::byte, 3> note{std::byte{1}, std::byte{2}, std::byte{3}};
	struct Bare {
		resource::BytesFile bytes{note};
		resource::FileSystem<1> table{std::array{resource::file("/note.bin", bytes)}};
		std::array<std::byte, 1024> rx{}, tx{};
		alignas(32) std::array<std::byte, house::right.maxScratch()> scratch{};
		telemetry::Workspace workspace{scratch};
		std::unique_ptr<telemetry::integration::tcp::Server> server;
		unsigned connections = 0;

		void accept()
		{
			++connections;
			server = std::make_unique<telemetry::integration::tcp::Server>(house::right.view(), workspace, table.view(), rx, tx);
		}
		auto receive(std::span<const std::byte> chunk) { return server->receive(chunk); }
		std::span<const std::byte> outgoing(std::uint32_t, bool writable) { return writable ? server->reply() : std::span<const std::byte>{}; }
		void sent() { server->releaseReply(); }
		void close() { server->close(); }
		bool closed() const { return server->closed(); }
	} bare;
	qt::DeviceListener listener{bare};
	CHECK(listener.listen());
	Shown shown(bar, QStringLiteral("reconnectInterval: 20"));
	shown.refusedBy(int(listener.port()));
	auto& session = *shown.session;
	std::printf("  %s\n", qUtf8Printable(session.problem()));
	CHECK(shown.text("refusalProblem").contains(QStringLiteral("this one has no description to compare them with")));
	CHECK(session.changes().isEmpty() && !session.otherDevice() && !session.savable() && !session.saved() && session.device().value(QStringLiteral("fingerprint")).toString().isEmpty());
	CHECK(session.saveDescription() == QStringLiteral("This device has no description to save."));
	CHECK(!shown.item("refusalSave") && !shown.item("refusalChanges") && !shown.item("refusalSummary") && !shown.item("refusalFingerprints") && !shown.item("refusalSaved"));
	QTest::qWait(150);
	CHECK(bare.connections == 1);
	shown.picture(QStringLiteral("refusal-undescribed"));
}

// Whoever hears of a refusal may end the session, close it or connect again, at any of its signals.
void life()
{
	House<house::kelvin> kelvin({.firmware = "1.5.0"});
	const auto file = [] {
		ux::TelemetrySession session;
		return QDir::fromNativeSeparators(session.descriptionFile());
	}();
	const auto before = read(file);
	unsigned acted = 0;
	for (const int signal : {0, 1, 2})
		for (const int what : {0, 1, 2})
			for (int coming = 1; coming <= 6; ++coming) {
				auto session = std::make_unique<ux::TelemetrySession>();
				session->setPort(kelvin.port());
				session->setReconnectInterval(5);
				ux::TelemetryField field;
				field.setPath(QStringLiteral("room/Limit"));
				field.setSession(session.get());
				// Two views of it, as two bars have.
				QObject context;
				int left = coming;
				const auto act = [&] {
					if (!session || !session->refused() || --left)
						return;
					++acted;
					if (what == 0)
						session.reset();
					else if (what == 1)
						session->close();
					else
						(void)session->open();
				};
				if (signal == 0)
					QObject::connect(session.get(), &ux::TelemetrySession::stateChanged, &context, act);
				else if (signal == 1)
					QObject::connect(session.get(), &ux::TelemetrySession::deviceChanged, &context, act);
				else
					QObject::connect(&field, &ux::TelemetryField::problemChanged, &context, act);
				(void)session->open();
				CHECK(await([&] { return !session || session->refused(); }));
				QTest::qWait(10);
				if (session && session->savable())
					(void)session->saveDescription();
				if (session)
					(void)session->open();
				CHECK(await([&] { return !session || !session->connecting(); }));
				QTest::qWait(5);
				if (session)
					session->close();
				session.reset();
				CHECK(!field.available() && !field.session());
				QFile back(file);
				CHECK(back.open(QIODevice::WriteOnly) && back.write(before) == before.size());
			}
	std::printf("  acted %u times\n", acted);
	CHECK(acted > 20 && kelvin.values == 0);
}

// The whole of it in the bar: what changed stands there before Save can be pressed.
void inBar()
{
	House<house::mixed> mixed({.firmware = "2.0"});
	Shown shown(bar, QStringLiteral("reconnectInterval: 30"), 1000, 700);
	CHECK(!shown.item("refusalProblem"));
	shown.refusedBy(mixed.port());
	print(shown.texts());
	CHECK(shown.text("connectionState") == QStringLiteral("Refused by this program") && shown.text("connectionButton") == QStringLiteral("Connect"));
	CHECK(shown.item("connectionButton")->isEnabled() && !shown.item("connectionButton")->property("highlighted").toBool() && shown.item("connectionAddress")->isEnabled());
	// The reason once, and nowhere that there is no device.
	const auto texts = shown.texts();
	CHECK(texts.count(shown.session->problem()) == 1 && all(texts, [](const QString& text) { return !text.contains(noDevice); }) && texts.contains(refuses));
	CHECK(shown.text("refusalSummary") == QStringLiteral("%1 changes in firmware 2.0. None of its values was read or changed.").arg(shown.session->changes().size()));
	auto* list = shown.item("changesList");
	CHECK(list && list->property("count").toInt() == shown.session->changes().size());
	// What breaks the program stands first; each says what kind of thing it is and what it asks. The warning
	// colour is for what breaks and what misleads alone, and a line parts the three.
	const auto rowAt = [&](int index) {
		QQuickItem* row = nullptr;
		QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, index));
		QStringList said;
		if (row)
			for (const auto* part : {"changesWhat", "changesWas", "changesIs", "changesAdvice"})
				said << (visual(row, part) ? visual(row, part)->property("text").toString() : QString{});
		return said;
	};
	const auto colourAt = [&](int index) {
		QQuickItem* row = nullptr;
		QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, index));
		auto* advice = row ? visual(row, "changesAdvice") : nullptr;
		return advice ? advice->property("color").value<QColor>().name() + (visual(row, "changesParted") ? QStringLiteral(" parted") : QString{}) : QString{};
	};
	const auto warning = shown.item("refusalProblem")->property("color").value<QColor>().name(), ordinary = shown.item("refusalSummary")->property("color").value<QColor>().name();
	QStringList colours;
	for (int at = 0; at < 8; ++at)
		colours << colourAt(at);
	std::printf("  %s\n", qUtf8Printable(colours.join(QStringLiteral(", "))));
	CHECK(warning != ordinary && colours == QStringList({warning, warning, warning, warning + QStringLiteral(" parted"), warning, warning, warning, ordinary + QStringLiteral(" parted")}));
	CHECK(rowAt(0) == QStringList({QStringLiteral("Type"), QStringLiteral("u8"), QStringLiteral("i32"), QStringLiteral("Change your code; the build shows where")}));
	CHECK(rowAt(6) == QStringList({QStringLiteral("Question"), QStringLiteral("\u2013"), QStringLiteral("\"The heating is off for a minute.\""), QStringLiteral("Ask the person before you call it; the build shows where")}));
	CHECK(rowAt(2)[0] == QStringLiteral("Gone") && rowAt(2)[3] == QStringLiteral("Remove or replace it; the build shows where"));
	CHECK(rowAt(3) == QStringList({QStringLiteral("Unit"), QStringLiteral("\u00b0C"), QStringLiteral("K"), QStringLiteral("Check your numbers; the build shows where")}));
	CHECK(rowAt(4) == QStringList({QStringLiteral("Range"), QStringLiteral("5 to 30"), QStringLiteral("278 to 303"), QStringLiteral("Check your numbers; the build shows where")}));
	auto* save = shown.item("refusalSave");
	CHECK(save && save->isEnabled() && save->property("highlighted").toBool() && save->property("text") == QStringLiteral("Save the new description"));
	CHECK(save->mapToScene(QPointF{}).y() >= shown.item("refusalChanges")->mapToScene(QPointF(0, shown.item("refusalChanges")->height())).y());
	CHECK(shown.text("refusalReplaces") == QStringLiteral("Replaces %1 and no other file. The program refuses firmware 2.0 now; saved and built again, it refuses the one it was made for.").arg(shown.session->descriptionFile()));
	CHECK(shown.text("refusalFingerprints").contains(shown.session->device().value(QStringLiteral("fingerprint")).toString()));
	CHECK(!shown.item("refusalSaved") && !shown.item("refusalFailed") && !shown.item("refusalAdvice"));
	shown.picture(QStringLiteral("refusal-bar"));
	// From the button by the keyboard: the table where it scrolls, then Save.
	shown.item("connectionButton")->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown.window, Qt::Key_Tab);
	if (list->property("contentHeight").toDouble() > list->height()) {
		CHECK(list->hasActiveFocus());
		QTest::keyClick(shown.window, Qt::Key_Down);
		CHECK(list->property("contentY").toDouble() > 0);
		QTest::keyClick(shown.window, Qt::Key_Tab);
	}
	CHECK(save->hasActiveFocus());
	shown.picture(QStringLiteral("refusal-bar-keys"));
	// Connected again it is refused again, and all of it stands there again.
	shown.press("connectionButton");
	CHECK(await([&] { return mixed.connections == 2 && shown.session->refused(); }) && mixed.values == 0);
	checks::calm(shown.window);
	CHECK(shown.item("refusalSave"));
	// Firmware 1.4.0 is back.
	mixed.listener.close();
	House<house::right> right({}, quint16(shown.session->port()));
	shown.press("connectionButton");
	CHECK(await([&] { return shown.session->connected() && shown.text("connectionState") == QStringLiteral("Connected to Thermostat, kitchen"); }) && !shown.item("refusalProblem"));
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
}

// A program with a bar of its own, or none: one line where its problem stands.
void alone()
{
	House<house::kelvin> kelvin({.firmware = "1.5.0"});
	Shown shown(QStringLiteral("TelemetryRefusal { objectName: \"alone\"; session: dev; Layout.fillWidth: true }\n"
	                           "Label { objectName: \"own\"; visible: dev.refused; text: [dev.problem, ...dev.changes.map(change => change.text)].join(\"\\n\") }\n"
	                           "TelemetryArrayPanel { session: dev; Layout.fillWidth: true; Layout.preferredHeight: 160 }"));
	CHECK(!shown.item("alone") && shown.texts().contains(noDevice));
	shown.refusedBy(kelvin.port());
	CHECK(!shown.texts().contains(noDevice) && shown.texts().count(refuses) >= 2);
	CHECK(shown.item("alone") && shown.text("refusalProblem") == shown.session->problem() && shown.item("refusalSave") && shown.item("refusalChanges"));
	// What a window of one's own says of it (doc/QmlElements.md).
	CHECK(shown.text("own") == shown.session->problem() + QStringLiteral("\nroom/Limit is in K now, was in \u00b0C\nroom/Limit has the range 278 to 303 now, was 5 to 30"));
	shown.picture(QStringLiteral("refusal-alone"));
	House<house::right> right;
	shown.connect(right.port());
	CHECK(await([&] { return shown.session->connected(); }) && !shown.item("alone"));
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
}

// A program in C++ with a connection of its own, and a session over it: what the program's connection
// refuses is said there too, also to a session made afterwards. The program connects, and nobody else.
void over()
{
	House<house::right> right;
	House<house::mixed> mixed({.firmware = "2.0"});
	qt::ConnectionSession connection;
	ux::QtConnectionBinding binding(&connection);
	auto* provider = binding.createProvider();
	ux::TelemetrySession before(connection, binding, *provider);
	before.setReconnectInterval(10);
	ux::TelemetryField limit;
	limit.setPath(QStringLiteral("room/Limit"));
	limit.setSession(&before);
	unsigned told = 0;
	QObject::connect(&before, &ux::TelemetrySession::deviceChanged, &before, [&told] { ++told; });
	CHECK(before.types() == QStringLiteral("typescheck") && !before.refused());
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), quint16(mixed.port())) && await([&] { return before.refused(); }));
	ux::TelemetrySession after(connection, binding, *provider);
	for (auto* each : {&before, &after})
		CHECK(each->refused() && each->savable() && !each->trying() && !each->open() && each->refused() && each->changes().size() == 11 &&
		      each->device().value(QStringLiteral("firmware")) == QStringLiteral("2.0"));
	CHECK(await([&] { return limit.problem() == refuses; }) && told >= 1);
	QTest::qWait(150);
	CHECK(mixed.connections == 1 && mixed.values == 0);
	// The program connects to the right one: past for both.
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), quint16(right.port())) && !before.refused() && !after.refused());
	CHECK(await([&] { return before.connected() && limit.available(); }) && before.problem().isEmpty() && after.changes().isEmpty());
	connection.disconnect();
	// Which types is the connection's to know, whoever says it.
	after.setTypes(QString(QStringLiteral("")));
	CHECK(connection.types().isEmpty() && before.types().isEmpty());
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), quint16(mixed.port())) && await([&] { return before.connected() && after.connected(); }));
	connection.close();
}

// Every word whole and nothing over anything else, from a phone's width to a wall's.
void widths()
{
	House<house::mixed> mixed({.firmware = "2.0"});
	House<house::many> many({.firmware = "2.1"});
	House<house::kelvin> kelvin({.firmware = "1.5.0"});
	House<house::pump> pump({.name = "Pump 3", .model = "P3", .firmware = "1.5"});
	Shown shown(bar, {}, 900, 760);
	unsigned looked = 0;
	const auto look = [&](const char* state, int port) {
		shown.refusedBy(port);
		for (const int width : {280, 340, 400, 460, 520, 600, 680, 760, 840, 920, 1000, 1200, 1600}) {
			shown.window->resize(width, 760);
			CHECK(await([&] { return shown.window->width() == width; }));
			checks::calm(shown.window);
			const auto fail = [&](const QString& what) {
				std::printf("  %s, %d px: %s\n", state, width, qUtf8Printable(what));
				shown.picture(QStringLiteral("refusal-failed"));
				CHECK(!"the refusal fits");
			};
			// Each text whole, inside the window, and over no other one.
			std::vector<std::pair<QString, QRectF>> places;
			const auto clip = shown.item("changesList") ? shown.item("changesList")->mapRectToScene(QRectF(QPointF{}, shown.item("changesList")->size())) : QRectF{};
			const std::function<void(QQuickItem*, bool)> walk = [&](QQuickItem* item, bool inList) {
				if (!item->isVisible())
					return;
				inList |= item->objectName() == QStringLiteral("changesList");
				const auto text = item->property("text").toString();
				if (!text.isEmpty() && item->property("contentWidth").isValid()) {
					auto place = item->mapRectToScene(QRectF(0, 0, item->property("contentWidth").toDouble(), item->property("contentHeight").toDouble()));
					if (item->parentItem()->property("elided").toBool() || item->property("truncated").toBool() ||
					    (!item->parentItem()->property("elided").isValid() && item->property("contentWidth").toDouble() > item->width() + 1))
						fail(QStringLiteral("cut: ") + text);
					if (place.right() > width + 0.5 || place.left() < 0)
						fail(QStringLiteral("past the window: ") + text);
					if (inList)
						place &= clip;
					// The two parts of a path, which looks after its own cutting.
					const bool path = item->parentItem()->objectName() == QStringLiteral("changesPath");
					for (const auto& [other, taken] : places)
						if (!path && place.height() > 1 && taken.adjusted(1, 1, -1, -1).intersects(place))
							fail(QStringLiteral("'%1' over '%2'").arg(text, other));
					places.emplace_back(text, place);
				}
				for (auto* child : item->childItems())
					walk(child, inList);
			};
			walk(shown.item("bar"), false);
			if (shown.item("below")->mapToScene(QPointF{}).y() < shown.item("bar")->mapToScene(QPointF(0, shown.item("bar")->height())).y())
				fail(QStringLiteral("the bar is higher than it says"));
			if (shown.item("changesHead0") && !aligned(shown))
				fail(QStringLiteral("a column is not under its heading"));
			++looked;
			shown.picture(QStringLiteral("refusal-%1-%2").arg(QLatin1String(state)).arg(width, 4, 10, QLatin1Char('0')));
		}
	};
	look("limit", kelvin.port());
	look("mixed", mixed.port());
	look("many", many.port());
	look("other", pump.port());
	CHECK(looked == 52);
	// Many scroll inside the table, and Save is in sight.
	shown.window->resize(900, 600);
	shown.refusedBy(many.port());
	auto* list = shown.item("changesList");
	CHECK(list && list->property("contentHeight").toDouble() > list->height() + 1 && shown.item("refusalSave")->mapToScene(QPointF(0, 30)).y() < 600);
	// By the keyboard too: one stop between Connect and Save.
	shown.item("connectionButton")->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown.window, Qt::Key_Tab);
	CHECK(list->hasActiveFocus() && list->property("contentY").toDouble() == 0);
	QTest::keyClick(shown.window, Qt::Key_Down);
	CHECK(list->property("contentY").toDouble() > 0);
	QTest::keyClick(shown.window, Qt::Key_Tab);
	CHECK(shown.item("refusalSave")->hasActiveFocus());
}

// In the window Qt Creator's wizard makes, on a light desktop.
void plainWindow()
{
	House<house::mixed> mixed({.firmware = "2.0"});
	Shown shown(bar, {}, 900, 640, true);
	shown.refusedBy(mixed.port());
	shown.picture(QStringLiteral("refusal-plain"));
	const auto found = plain_contrast::look(shown.window, shown.item("bar"));
	std::printf("  %d texts\n", found.looked);
	print(found.unreadable);
	CHECK(found.looked > 20 && found.unreadable.isEmpty());
}

// What Save says when it cannot, with the old file as it was; then it can.
void saveFails()
{
	House<house::kelvin> kelvin({.firmware = "1.5.0"});
	Shown shown(bar);
	shown.refusedBy(kelvin.port());
	const auto file = QDir::fromNativeSeparators(shown.session->descriptionFile());
	const auto folder = QFileInfo(file).absolutePath();
	const auto before = read(file);
	CHECK(QFile::setPermissions(file, QFile::ReadOwner | QFile::ReadUser));
	shown.press("refusalSave");
	checks::calm(shown.window);
	const auto readOnly = shown.text("refusalFailed");
	shown.picture(QStringLiteral("refusal-read-only"));
	const bool kept = read(file) == before && !shown.session->saved() && shown.text("refusalSave") == QStringLiteral("Try again");
	CHECK(QFile::setPermissions(file, QFile::ReadOwner | QFile::ReadUser | QFile::WriteOwner | QFile::WriteUser));
	std::printf("  %s\n", qUtf8Printable(readOnly));
	CHECK(kept && readOnly == QStringLiteral("%1 could not be replaced. It is read-only. Clear that in its Properties, then try again. Nothing was changed.").arg(QDir::toNativeSeparators(file)));
	// The project was moved away and not built where it is now.
	CHECK(QDir().rename(folder, folder + QStringLiteral("-moved")));
	const auto why = shown.session->saveDescription();
	const bool made = QFileInfo::exists(folder);
	CHECK(QDir().rename(folder + QStringLiteral("-moved"), folder));
	std::printf("  %s\n", qUtf8Printable(why));
	CHECK(!made && why.contains(QStringLiteral("Its folder is not there: it was moved or renamed")) && read(file) == before);
	// Tried again, it is done.
	shown.press("refusalSave");
	checks::calm(shown.window);
	CHECK(shown.session->saved() && read(file) == describe<house::kelvin>() && shown.text("refusalFailed").isEmpty());
	QFile back(file);
	CHECK(back.open(QIODevice::WriteOnly) && back.write(before) == before.size());
}

// Save: the one file of the project, and what stands in the window then; and what every row said that
// the build would print, for run.py to hold against what it prints.
void save()
{
	House<house::members> mixed({.firmware = "2.0"});
	Shown shown(bar, {}, 1000, 700);
	shown.refusedBy(mixed.port());
	const auto file = shown.session->descriptionFile();
	const auto beside = QFileInfo(file).dir().entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
	unsigned told = 0;
	QObject::connect(shown.session, &ux::TelemetrySession::stateChanged, &shown.engine, [&told] { ++told; });
	shown.item("refusalSave")->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown.window, Qt::Key_Return);
	checks::calm(shown.window);
	CHECK(read(file) == describe<house::members>() && QFileInfo(file).dir().entryList(QDir::AllEntries | QDir::NoDotAndDotDot) == beside && told == 1);
	CHECK(shown.session->saved() && !shown.session->savable() && shown.session->refused() && shown.session->saveDescription().isEmpty());
	print(shown.texts());
	CHECK(shown.text("refusalSaved") == QStringLiteral("Saved to ") + file);
	CHECK(shown.text("refusalNext").startsWith(QStringLiteral("Close this program and build it again, in the same folder as before")));
	CHECK(!shown.item("refusalSave") && shown.item("refusalChanges"));
	shown.picture(QStringLiteral("refusal-saved"));
	for (const int width : {280, 520}) {
		shown.window->resize(width, 760);
		shown.picture(QStringLiteral("refusal-saved-%1").arg(width));
	}
	// Not built again, it refuses the device as before, and says that the description is there.
	shown.press("connectionButton");
	CHECK(await([&] { return mixed.connections == 2 && shown.session->refused(); }) && shown.session->saved() && !shown.session->savable());
	checks::calm(shown.window);
	CHECK(shown.item("refusalSaved") && !shown.item("refusalSave"));
	const auto rows = shown.session->changes();
	for (const auto& each : rows) {
		const auto row = each.toMap();
		std::printf("ROW\t%s\t%s\n", row.value(QStringLiteral("advice")).toString().endsWith(QStringLiteral("the build shows where")) ? "told" : "silent",
		            qUtf8Printable(row.value(QStringLiteral("text")).toString()));
	}
}

// Built again after Save: the device it refused is taken, and the one before refused.
void updated()
{
	House<house::members> mixed({.firmware = "2.0"});
	House<house::right> right;
	Shown shown(bar);
	shown.connect(mixed.port());
	CHECK(await([&] { return shown.session->connected(); }));
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
	shown.refusedBy(right.port());
	CHECK(shown.session->problem().endsWith(QStringLiteral("firmware 1.4.0")) && shown.session->savable());
}

// A program somebody was given: no project, no Save, and what they can do.
void release()
{
	House<house::mixed> mixed({.firmware = "2.0"});
	Shown shown(bar, {}, 900, 640);
	CHECK(shown.session->descriptionFile().isEmpty());
	shown.refusedBy(mixed.port());
	print(shown.texts());
	CHECK(!shown.session->savable() && !shown.session->saved() && shown.session->saveDescription() == QStringLiteral("Only a Debug build of this program knows where its project is."));
	CHECK(!shown.item("refusalSave") && !shown.item("refusalReplaces") && !shown.item("changesAdvice") && shown.item("refusalChanges") && aligned(shown));
	CHECK(shown.text("refusalAdvice").startsWith(QStringLiteral("This program works with only the firmware it was built for. Take a newer version of the program, or put that firmware back")));
	CHECK(all(shown.texts(), [](const QString& text) { return !text.contains(QStringLiteral("uild it")) && !text.contains(QStringLiteral("the build")); }));
	shown.picture(QStringLiteral("refusal-release"));
	for (const int width : {280, 520}) {
		shown.window->resize(width, 760);
		shown.picture(QStringLiteral("refusal-release-%1").arg(width));
	}
}

// Two devices, two sets: each session is held to its own, and each bar shows its own.
void two()
{
	House<house::right> kitchen;
	House<house::pump> hall({.name = "Pump 3", .model = "P3", .firmware = "1.5"});
	Shown shown(QStringLiteral("TelemetrySession { id: other; objectName: \"other\"; types: \"hall\" }\n"
	                           "TelemetryConnectionBar { objectName: \"first\"; session: dev; category: \"Kitchen\"; Layout.fillWidth: true }\n"
	                           "TelemetryConnectionBar { objectName: \"second\"; session: other; category: \"Hall\"; Layout.fillWidth: true }"),
	            QStringLiteral("types: \"kitchen\""));
	auto* other = shown.root->findChild<ux::TelemetrySession*>(QStringLiteral("other"));
	CHECK(other && other->types() == QStringLiteral("hall") && shown.session->types() == QStringLiteral("kitchen"));
	CHECK(QDir::fromNativeSeparators(other->descriptionFile()).endsWith(QStringLiteral("device/hall/descriptor.bin")));
	const auto open = [&](int first, int second) {
		shown.session->setPort(first);
		other->setPort(second);
		CHECK(shown.session->open() && other->open());
	};
	open(kitchen.port(), hall.port());
	CHECK(await([&] { return shown.session->connected() && other->connected(); }));
	shown.session->close();
	other->close();
	CHECK(await([&] { return !shown.session->connected() && !other->connected(); }));
	// Taken for each other, and a newer firmware of one: nothing more is asked of either.
	QTest::qWait(50); // what was still on its way to it
	const auto asked = kitchen.values;
	House<house::kelvin> newer({.firmware = "1.5.0"});
	open(newer.port(), kitchen.port());
	CHECK(await([&] { return shown.session->refused() && other->refused(); }));
	checks::calm(shown.window);
	shown.picture(QStringLiteral("refusal-two"));
	auto *first = shown.item("first"), *second = shown.item("second");
	CHECK(visual(first, "refusalProblem")->property("text").toString().startsWith(QStringLiteral("This program was built for another firmware.")) && visual(first, "refusalSave"));
	CHECK(visual(second, "refusalProblem")->property("text").toString().startsWith(QStringLiteral("This is another device: Thermostat, kitchen")) && !visual(second, "refusalSave"));
	CHECK(newer.values == 0 && kitchen.values == asked);
	CHECK(visual(first, "refusalReplaces")->property("text").toString().contains(QStringLiteral("kitchen")));
}

// `types` said anew at any time from open() to Save: what is compared, shown and saved is of the
// description the connection began with, and the other device's file is never touched.
void another()
{
	House<house::kelvin> newer({.firmware = "1.5.0"});
	const auto folder = QFileInfo(QDir::fromNativeSeparators([] {
		                    ux::TelemetrySession session;
		                    session.setTypes(QStringLiteral("kitchen"));
		                    return session.descriptionFile();
	                    }())).dir().absolutePath() + QStringLiteral("/..");
	const auto kitchen = QDir::cleanPath(folder + QStringLiteral("/kitchen/descriptor.bin")), hall = QDir::cleanPath(folder + QStringLiteral("/hall/descriptor.bin"));
	const auto before = read(kitchen), beside = read(hall);
	const auto restore = [&] {
		const bool saved = read(kitchen) == describe<house::kelvin>() && read(hall) == beside;
		for (const auto& [path, bytes] : {std::pair{kitchen, before}, std::pair{hall, beside}}) {
			QFile back(path);
			CHECK(back.open(QIODevice::WriteOnly) && back.write(bytes) == bytes.size());
		}
		return saved;
	};
	const auto ofKitchen = [&](const ux::TelemetrySession& session) {
		return QDir::fromNativeSeparators(session.descriptionFile()) == kitchen && session.changes().size() == 2 && !session.otherDevice();
	};
	for (const auto* then : {"hall", ""}) {
		// Said between open() and the refusal.
		Shown shown(bar, QStringLiteral("types: \"kitchen\""));
		auto& session = *shown.session;
		session.setPort(newer.port());
		CHECK(session.open() && session.connecting());
		session.setTypes(QString::fromLatin1(then));
		CHECK(await([&] { return session.refused(); }) && session.types() == QLatin1String(then));
		checks::calm(shown.window);
		std::printf("  open(), then types \"%s\": %s\n", then, qUtf8Printable(session.descriptionFile()));
		CHECK(ofKitchen(session) && session.savable() && shown.text("refusalReplaces").contains(session.descriptionFile()));
		shown.press("refusalSave");
		checks::calm(shown.window);
		CHECK(session.saved() && shown.text("refusalSaved").endsWith(session.descriptionFile()) && restore());
		// Said between the refusal and Save.
		session.setTypes(QStringLiteral("kitchen"));
		CHECK(session.open() && await([&] { return session.refused(); }) && session.savable());
		session.setTypes(QString::fromLatin1(then));
		checks::calm(shown.window);
		CHECK(ofKitchen(session) && shown.text("refusalReplaces").contains(session.descriptionFile()));
		CHECK(session.saveDescription().isEmpty() && restore());
	}
	// The program's own connection: the same, for a session that saw it begin.
	qt::ConnectionSession connection;
	ux::QtConnectionBinding binding(&connection);
	auto* provider = binding.createProvider();
	ux::TelemetrySession over(connection, binding, *provider);
	connection.setTypes(QStringLiteral("kitchen"));
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), quint16(newer.port())));
	connection.setTypes(QStringLiteral("hall"));
	CHECK(await([&] { return over.refused(); }) && ofKitchen(over) && over.savable());
	// One made after it does not know which it was, so it writes nothing.
	ux::TelemetrySession late(connection, binding, *provider);
	std::printf("  made later: %s\n", qUtf8Printable(late.saveDescription()));
	CHECK(late.refused() && !late.savable() && !late.saveDescription().isEmpty() && read(kitchen) == before && read(hall) == beside);
	CHECK(over.saveDescription().isEmpty() && restore());
	connection.setTypes(QStringLiteral("kitchen"));
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), quint16(newer.port())) && await([&] { return late.refused() && late.savable(); }) && ofKitchen(late));
	connection.close();
}

// The table by itself, as a window of one's own takes it: a long list of names is cut after two lines and whole where it is pointed at, and the
// two orders of a struct's members are read at every width.
void table()
{
	QQmlApplicationEngine engine;
	QQmlComponent component(&engine);
	component.setData(R"(
import QtQuick
import Telemetry
TelemetryWindow {
    width: 1000; height: 500; visible: true
    id: window
    property var changes: []
    TelemetryChangesTable { anchors { left: parent.left; right: parent.right; top: parent.top; margins: 6 }
                            changes: window.changes }
}
)", QUrl(QStringLiteral("qrc:/TypesCheckTable.qml")));
	std::unique_ptr<QObject> root(component.create());
	if (!root)
		std::printf("%s\n", qUtf8Printable(component.errorString()));
	auto* window = qobject_cast<QQuickWindow*>(root.get());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	QStringList names;
	for (int at = 0; at < 60; ++at)
		names << QStringLiteral("member%1").arg(at);
	const auto was = names.join(QStringLiteral(", "));
	// The last is the first now, and all others one further.
	names.move(59, 0);
	const auto is = names.join(QStringLiteral(", "));
	qt::DescriptionChanges found;
	using What = qt::DescriptionChange::What;
	found.rows = {{What::Order, QStringLiteral("room/Settings"), QStringLiteral("target, mode"), QStringLiteral("mode, target")},
	              {What::Order, QStringLiteral("room/Zones"), was, is},
	              {What::Added, QStringLiteral("room/Zones.member7.deep"), {}, QStringLiteral("f32")},
	              // Of so many that the SDK names only some nobody can tell the places; and the device's own values, one after another, are nothing.
	              {What::Order, QStringLiteral("room/Many"), QStringLiteral("..., a, b, ... (90 members)"), QStringLiteral("..., b, a, ... (90 members)")},
	              {What::Order, {}, QStringLiteral("room/Limit, room/Wave"), QStringLiteral("room/Wave, room/Limit")},
	              {What::Unit, QStringLiteral("room/Limit"), QStringLiteral("\u00b0C"), QStringLiteral("K")}};
	const auto rows = ux::descriptionRows(found);
	QStringList told;
	for (const auto& row : rows)
		told << row.toMap().value(QStringLiteral("weight")).toString() + QLatin1Char(' ') + row.toMap().value(QStringLiteral("path")).toString() + QStringLiteral(": ") + row.toMap().value(QStringLiteral("was")).toString().left(40);
	std::printf("  %s\n", qUtf8Printable(told.join(QStringLiteral("\n  "))));
	CHECK(told == QStringList({QStringLiteral("misleads room/Limit: \u00b0C"), QStringLiteral("misleads room/Many: ..., a, b, ... (90 members)"), QStringLiteral("misleads room/Settings: target 1st, mode 2nd"),
	                           QStringLiteral("misleads room/Zones: member0 1st, member1 2nd, member2 3rd, m"), QStringLiteral("minor : room/Limit, room/Wave"), QStringLiteral("minor room/Zones.member7.deep: ")}));
	CHECK(rows[3].toMap().value(QStringLiteral("is")).toString().startsWith(QStringLiteral("member0 2nd, member1 3rd, member2 4th, ")) && rows[3].toMap().value(QStringLiteral("is")).toString().contains(QStringLiteral("member10 12th, member11 13th")) &&
	      rows[3].toMap().value(QStringLiteral("was")).toString().contains(QStringLiteral("member20 21st, ")));
	// A kind of change that this library does not know, of an SDK that came after it: its words, and no advice, for nobody knows what the build says.
	{
		const qt::DescriptionChange later{static_cast<What>(200), QStringLiteral("room/Reset"), QStringLiteral("a"), QStringLiteral("b")};
		qt::DescriptionChanges all;
		all.rows = {later, {What::Step, QStringLiteral("room/Limit"), QStringLiteral("1"), QStringLiteral("0.5")}};
		const auto told = ux::descriptionRows(all);
		const auto row = told.value(1).toMap();
		std::printf("  \"%s\" \"%s\"\n", qUtf8Printable(row.value(QStringLiteral("text")).toString()), qUtf8Printable(row.value(QStringLiteral("advice")).toString()));
		CHECK(told.size() == 2 && row.value(QStringLiteral("what")) == QStringLiteral("other") && row.value(QStringLiteral("weight")) == QStringLiteral("minor") && row.value(QStringLiteral("path")) == QStringLiteral("room/Reset"));
		CHECK(!later.text().isEmpty() && row.value(QStringLiteral("text")) == later.text() && row.value(QStringLiteral("advice")).toString().isEmpty());
		CHECK(told.value(0).toMap().value(QStringLiteral("advice")) == QStringLiteral("Check your numbers; the build does not show where"));
	}
	// With a member that is new or gone the others are told as they stand: {Kp, Ki, Kd} is {Limit, Kp, Kd, Ki}, and Ki is the fourth.
	for (const auto& [what, member] : {std::pair{What::Added, "room/Gains.Limit"}, std::pair{What::Gone, "room/Gains.Limit"}, std::pair{What::Added, "room/Gains[][].Limit"}, std::pair{What::Added, "room/Gains2.Limit"}}) {
		qt::DescriptionChanges both;
		both.rows = {{What::Order, QStringLiteral("room/Gains"), QStringLiteral("Kp, Ki, Kd"), QStringLiteral("Kp, Kd, Ki")}, {what, QString::fromLatin1(member), {}, QStringLiteral("f32")}};
		QStringList words;
		for (const auto& row : ux::descriptionRows(both))
			if (row.toMap().value(QStringLiteral("what")) == QStringLiteral("order"))
				words << row.toMap().value(QStringLiteral("was")).toString() << row.toMap().value(QStringLiteral("is")).toString();
		const bool elsewhere = QByteArray(member).startsWith("room/Gains2");
		CHECK(words == (elsewhere ? QStringList({QStringLiteral("Ki 2nd, Kd 3rd"), QStringLiteral("Ki 3rd, Kd 2nd")}) : QStringList({QStringLiteral("Kp, Ki, Kd"), QStringLiteral("Kp, Kd, Ki")})));
	}
	// Another sentence, and no question any more: less than a new one, and the build tells of them too.
	{
		qt::DescriptionChanges all;
		all.rows = {{.what = What::Ask, .path = QStringLiteral("motor/Reset"), .was = QStringLiteral("yes"), .is = {}},
		            {.what = What::Ask, .path = QStringLiteral("motor/Trip"), .was = QStringLiteral("yes"), .is = QStringLiteral("\"Sure?\"")}};
		const auto gone = ux::descriptionRows(all)[0].toMap(), other = ux::descriptionRows(all)[1].toMap();
		CHECK(gone.value(QStringLiteral("weight")) == QStringLiteral("minor") && other.value(QStringLiteral("weight")) == QStringLiteral("minor"));
		CHECK(gone.value(QStringLiteral("advice")) == QStringLiteral("A question of your own before it can go; the build shows where") &&
		      other.value(QStringLiteral("advice")) == QStringLiteral("Look at the question you ask before it; the build shows where"));
	}
	// A member that is new or gone, with the one that it stands before. Where the others move with it that weighs more, and it says what to do in C++.
	{
		const auto member = [](What what, const char* path, const char* before, bool answer = false) {
			return qt::DescriptionChange{.what = what, .path = QString::fromLatin1(path), .was = what == What::Gone ? QStringLiteral("f32") : QString{}, .is = what == What::Added ? QStringLiteral("f32") : QString{},
			                             .answer = answer, .standsBefore = QString::fromLatin1(before)};
		};
		const auto told = [](const QList<qt::DescriptionChange>& changes) {
			qt::DescriptionChanges all;
			all.rows = changes;
			QStringList out;
			for (const auto& each : ux::descriptionRows(all)) {
				const auto row = each.toMap();
				auto advice = row.value(QStringLiteral("advice")).toString();
				CHECK(advice.endsWith(QStringLiteral("the build shows where")) && row.value(QStringLiteral("standsBefore")).typeId() == QMetaType::QString);
				out << QStringList{row.value(QStringLiteral("weight")).toString(), row.value(QStringLiteral("path")).toString(), advice.chopped(23)}.join(QLatin1Char('|'));
			}
			return out;
		};
		const QString whole = QStringLiteral("Nothing to do; if C++ writes it whole"), gone = QStringLiteral("Remove or replace it"),
		              number = QStringLiteral("Where C++ writes the struct in braces, add a number for it before that of \"d\""), out = QStringLiteral(". Where C++ writes the struct in braces, take its number out");
		// Before d one more, and two; at the end, where nothing moves.
		CHECK(told({member(What::Added, "r/S.x", "d")}) == QStringList{QStringLiteral("misleads|r/S.x|") + number});
		CHECK(told({member(What::Added, "r/S.x", "d"), member(What::Added, "r/S.y", "d")}).last() == QStringLiteral("misleads|r/S.y|") + number);
		CHECK(told({member(What::Added, "r/S.x", "")}) == QStringList{QStringLiteral("minor|r/S.x|") + whole});
		// One that only has another name: as many as before, and nobody moved.
		CHECK(told({member(What::Gone, "r/S[].b", "d"), member(What::Added, "r/S[].x", "d")}) == QStringList({QStringLiteral("breaks|r/S[].b|") + gone, QStringLiteral("minor|r/S[].x|") + whole}));
		CHECK(told({member(What::Gone, "r/S.b", "d")}) == QStringList{QStringLiteral("breaks|r/S.b|") + gone + out});
		// One more before d and one less before g: each says what is to be done for itself.
		CHECK(told({member(What::Gone, "r/S.f", "g"), member(What::Added, "r/S.x", "d")}) == QStringList({QStringLiteral("breaks|r/S.f|") + gone + out,
		                                                                                       QStringLiteral("misleads|r/S.x|") + number}));
		// Another struct, and what a Service answers, beside what it is called with, are others.
		CHECK(told({member(What::Gone, "r/S.b", "d"), member(What::Added, "r/S.x", "d", true), member(What::Added, "r/T.x", "d")}).mid(1) ==
		      QStringList({QStringLiteral("misleads|r/S.x|") + number, QStringLiteral("misleads|r/T.x|") + number}));
		// Its members stand in another order too: that row says it.
		CHECK(told({{What::Order, QStringLiteral("r/S"), QStringLiteral("a, d"), QStringLiteral("d, a")}, member(What::Added, "r/S[].x", "d")}).last() == QStringLiteral("minor|r/S[].x|") + whole);
	}
	root->setProperty("changes", rows);
	for (const int width : {1000, 520, 300}) {
		window->resize(width, 500);
		CHECK(await([&] { return window->width() == width; }));
		checks::calm(window);
		QStringList texts;
		checks::collect(window->contentItem(), texts);
		const bool columns = visual(window->contentItem(), "changesHead0");
		CHECK(columns == (width > 300));
		CHECK(texts.contains(columns ? QStringLiteral("target 1st, mode 2nd") : QStringLiteral("was: target 1st, mode 2nd")) && texts.contains(columns ? QStringLiteral("target 2nd, mode 1st") : QStringLiteral("is now: target 2nd, mode 1st")));
		// The long ones: two lines, cut; pointed at, the whole.
		std::vector<QQuickItem*> cut;
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
			if (item->isVisible() && item->property("truncated").toBool() && item->property("maximumLineCount").toInt() == 2)
				cut.push_back(item);
			for (auto* child : item->childItems())
				look(child);
		};
		look(window->contentItem());
		const auto longWas = rows[3].toMap().value(QStringLiteral("was")).toString(), longIs = rows[3].toMap().value(QStringLiteral("is")).toString();
		CHECK(cut.size() == 2 && cut[0]->property("text").toString().endsWith(longWas) && cut[1]->property("text").toString().endsWith(longIs));
		QTest::mouseMove(window, cut[0]->mapToScene(QPointF(20, 8)).toPoint());
		const auto tip = [&] {
			QQmlExpression shown(qmlContext(cut[0]), cut[0], QStringLiteral("ToolTip.toolTip.visible ? ToolTip.toolTip.text : ''"));
			return shown.evaluate().toString();
		};
		CHECK(await([&] { return tip().endsWith(longWas); }));
		checks::calm(window);
		if (const auto path = shots(QStringLiteral("changes-long-%1").arg(width)); !path.isEmpty())
			CHECK(window->grabWindow().save(path));
		QTest::mouseMove(window, QPoint(width - 2, 490));
		CHECK(await([&] { return tip().isEmpty(); }));
	}
	// Where the members of a struct have moved, in the window: the one that it stands before, and the warning whole, in two lines at the most where there are columns.
	qt::DescriptionChanges moved;
	moved.rows = {{.what = What::Gone, .path = QStringLiteral("room/Settings.hold"), .was = QStringLiteral("f32"), .is = {}, .standsBefore = QStringLiteral("target")},
	              {.what = What::Added, .path = QStringLiteral("room/Ramp.start"), .was = {}, .is = QStringLiteral("f32"), .standsBefore = QStringLiteral("hold")},
	              {.what = What::Added, .path = QStringLiteral("room/Ramp.last"), .was = {}, .is = QStringLiteral("f32")}};
	root->setProperty("changes", ux::descriptionRows(moved));
	for (const int width : {1000, 520, 300}) {
		window->resize(width, 500);
		CHECK(await([&] { return window->width() == width; }));
		checks::calm(window);
		QStringList texts;
		checks::collect(window->contentItem(), texts);
		const bool columns = visual(window->contentItem(), "changesHead0");
		print(texts);
		CHECK(texts.contains(columns ? QStringLiteral("f32, before hold") : QStringLiteral("is f32, before hold")) && texts.contains(columns ? QStringLiteral("f32, before target") : QStringLiteral("was f32, before target")) &&
		      texts.contains(columns ? QStringLiteral("f32") : QStringLiteral("is f32")));
		const std::function<bool(QQuickItem*)> whole = [&](QQuickItem* item) {
			const auto children = item->childItems();
			return !(item->isVisible() && item->property("truncated").toBool()) && std::all_of(children.cbegin(), children.cend(), whole);
		};
		CHECK(whole(window->contentItem()) && (width < 1000 || visual(window->contentItem(), "changesAdvice")->property("lineCount").toInt() <= 2));
		if (const auto path = shots(QStringLiteral("changes-moved-%1").arg(width)); !path.isEmpty())
			CHECK(window->grabWindow().save(path));
	}
}

// Several sets and none said, or one that is not there: said once, and not tried again and again.
void unsaid()
{
	House<house::right> kitchen;
	Shown shown(bar, QStringLiteral("reconnectInterval: 20"));
	auto& session = *shown.session;
	session.setPort(kitchen.port());
	CHECK(session.types().isEmpty());
	shown.press("connectionButton");
	CHECK(!session.trying() && !session.refused() && shown.text("connectionButton") == QStringLiteral("Connect"));
	std::printf("  %s\n", qUtf8Printable(session.problem()));
	CHECK(session.problem().contains(QStringLiteral("hall, kitchen")) && shown.text("connectionProblem") == session.problem());
	QTest::qWait(150);
	CHECK(!session.trying() && kitchen.connections == 0);
	session.setTypes(QStringLiteral("garden"));
	CHECK(!session.open() && session.problem().contains(QStringLiteral("no types called \"garden\"")));
	std::printf("  %s\n", qUtf8Printable(session.problem()));
	QTest::qWait(150);
	CHECK(!session.trying() && kitchen.connections == 0);
	session.setTypes(QStringLiteral("kitchen"));
	CHECK(session.open() && session.trying() && await([&] { return session.connected(); }));
	session.close();
	CHECK(await([&] { return !session.connected(); }));
	// Used by its names, beside the two that are not.
	session.setTypes(QStringLiteral(""));
	House<house::many> many;
	session.setPort(many.port());
	CHECK(session.open() && await([&] { return session.connected(); }));
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

template<const auto& model>
void write(const QString& folder, const char* name)
{
	QFile file(QDir(folder).filePath(QLatin1String(name)));
	CHECK(file.open(QIODevice::WriteOnly) && file.write(describe<model>()) > 0);
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(checks::messages);
	QGuiApplication application(argc, argv);
	QGuiApplication::setQuitOnLastWindowClosed(false);
	if (application.arguments().value(1) == QStringLiteral("--descriptions")) {
		const auto folder = application.arguments().value(2);
		write<house::right>(folder, "right.bin");
		write<house::pump>(folder, "pump.bin");
		return 0;
	}
	// Its settings are a file of its own, never this computer's.
	QTemporaryDir folder;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
	QCoreApplication::setOrganizationName(QStringLiteral("Own"));
	QCoreApplication::setApplicationName(QStringLiteral("TypesCheck"));
	ux::useTelemetryStyle();
	return checks::run("Qml types", application.arguments().value(1),
	                   {{"none", none}, {"lost", lost}, {"refused", refused}, {"rows", rows}, {"others", others}, {"undescribed", undescribed}, {"life", life}, {"in-bar", inBar}, {"alone", alone}, {"over", over},
	                    {"widths", widths}, {"plain", plainWindow}, {"save-fails", saveFails}, {"save", save}, {"updated", updated},
	                    {"release", release}, {"two", two}, {"unsaid", unsaid}, {"another", another}, {"table", table}});
}
