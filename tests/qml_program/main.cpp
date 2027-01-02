// What a program of one's own has for the connection and its first window
// (doc/YourDeviceIn15Minutes.md): the ready bar, its words at every width, its
// memory, a serial port in it; the reason that stays said while the session tries
// again; what the program names and the device does not have; and the window that
// cannot be made. Each scenario by its name in a process of its own. MIT.
#include "../qml_session/PanelChecks.hpp"
#include "../support/PlainContrast.hpp"
#include "Uart.hpp"
#include <Telemetry/Program.hpp>
#include <Telemetry/TelemetryArray.hpp>
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtGui/QAccessible>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <tuple>
#include <vector>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
using checks::await;
using checks::visual;

namespace {
float temperature = 21.4F;
std::array<float, 16> samples{};
float limit = 21.5F;

telemetry::CommandResult restart() noexcept
{
	return telemetry::CommandResult::Executed;
}

struct Asked {
	float value = 0;
};
Asked twice(const Asked& asked) noexcept
{
	return {asked.value * 2};
}

constexpr telemetry::Model model{telemetry::group("room", telemetry::field("Temperature", std::cref(temperature)).unit("C"),
                                                  telemetry::field("Limit", limit).unit("C").range(5, 30),
                                                  telemetry::field("Samples", std::cref(samples))),
                                 telemetry::group("system", telemetry::command<&restart>("Restart"), telemetry::service<&twice>("Twice"))};

struct Device {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = 8192, .files = 1, .pushFields = 8, .partOfModel = true}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};

	explicit Device(const char* name = "Bench", quint16 port = 0, const char* id = "P-0001")
	{
		CHECK(!id || identity.set(id, name, "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen(port));
	}
};

// A port nobody listens on; Windows takes two seconds to say so.
quint16 nobody()
{
	QTcpServer server;
	CHECK(server.listen(QHostAddress::LocalHost));
	return server.serverPort();
}

// A window with a bar over a session of its own.
struct Shown {
	QQmlApplicationEngine engine;
	std::unique_ptr<QObject> root;
	QQuickWindow* window = nullptr;
	ux::TelemetrySession* session = nullptr;

	explicit Shown(const QString& inside, const QString& ofSession = {}, int width = 900)
	{
		QQmlComponent component(&engine);
		component.setData(QStringLiteral(R"(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import ProgramCheck
TelemetryWindow {
    width: %1; height: 300; visible: true
    TelemetrySession { id: dev; objectName: "session"; %2 }
    ColumnLayout {
        anchors { left: parent.left; right: parent.right; margins: 0 }
        %3
        Label { objectName: "below"; text: "below" }
    }
}
)").arg(width).arg(ofSession, inside).toUtf8(), QUrl(QStringLiteral("qrc:/ProgramCheckWindow.qml")));
		root.reset(component.create());
		if (!root)
			std::printf("%s\n", qPrintable(component.errorString()));
		CHECK(root);
		window = qobject_cast<QQuickWindow*>(root.get());
		session = root->findChild<ux::TelemetrySession*>(QStringLiteral("session"));
		CHECK(window && session && QTest::qWaitForWindowExposed(window));
		checks::calm(window);
	}
	QQuickItem* item(const char* name) const { return visual(window->contentItem(), name); }
	QString text(const char* name) const
	{
		auto* found = item(name);
		return found ? found->property("text").toString() : QString{};
	}
	void click(const char* name) const
	{
		// Where it stands once what was done before is laid out: a slow machine shows it later.
		checks::calm(window);
		auto* found = item(name);
		CHECK(found);
		QTest::mouseClick(window, Qt::LeftButton, {}, found->mapToScene(QPointF(found->width() / 2, found->height() / 2)).toPoint());
	}
	void type(const char* name, const QString& text) const
	{
		click(name);
		QTest::keySequence(window, QKeySequence::SelectAll);
		for (const auto letter : text)
			QTest::keyClick(window, letter.toLatin1());
	}
	void close()
	{
		if (session->connected()) {
			session->close();
			CHECK(await([&] { return !session->connected(); }));
		}
	}
};

// What stands in a field of the bar.
QString said(const QQuickItem* field)
{
	return field->property("text").toString();
}

// The rows of a ChoiceField's list.
qsizetype choices(const QQuickItem* field)
{
	return field->property("choices").value<QJSValue>().toVariant().toList().size();
}

const QString plain = QStringLiteral("TelemetryConnectionBar { objectName: \"bar\"; session: dev; category: \"\"; Layout.fillWidth: true }");
const QString both = QStringLiteral(
    "TelemetryConnectionBar { objectName: \"bar\"; session: dev; category: \"\"; Layout.fillWidth: true; links: [Uart { objectName: \"uart\" }] }");

// Everything an element of the session names and this device does not have.
void missing()
{
	Device device;
	ux::TelemetrySession session;
	session.setPort(int(device.listener.port()));
	unsigned told = 0;
	QObject::connect(&session, &ux::TelemetrySession::missingChanged, &session, [&told] { ++told; });
	ux::TelemetryField there, gone;
	ux::TelemetryArray wave;
	ux::TelemetryCommand command;
	ux::TelemetryService service;
	ux::TelemetryTraces curves;
	there.setPath(QStringLiteral("room/Temperature"));
	gone.setPath(QStringLiteral("room/Humidity"));
	wave.setPath(QStringLiteral("room/Wave"));
	command.setPath(QStringLiteral("system/Reset"));
	service.setPath(QStringLiteral("system/Restart")); // there, and no Service
	curves.setPaths({QStringLiteral("room/Limit"), QStringLiteral("room/Humidity"), QStringLiteral("room/Pressure")});
	for (ux::SessionElement* each : std::initializer_list<ux::SessionElement*>{&there, &gone, &wave, &command, &service, &curves})
		each->setSession(&session);
	QTest::qWait(50);
	// Nothing is missing on a device that is not there.
	CHECK(session.missing().isEmpty() && told == 0);
	CHECK(session.open() && await([&] { return session.connected() && there.available(); }));
	const QStringList all{QStringLiteral("room/Humidity"), QStringLiteral("room/Pressure"), QStringLiteral("room/Wave"),
	                      QStringLiteral("system/Reset"), QStringLiteral("system/Restart")};
	CHECK(await([&] { return session.missing() == all; }) && session.problem().isEmpty());
	// One that finds its path, one that goes to another session, one that is no more.
	command.setPath(QStringLiteral("system/Restart"));
	service.setPath(QStringLiteral("system/Twice"));
	wave.setSession(nullptr);
	CHECK(await([&] { return session.missing() == QStringList({QStringLiteral("room/Humidity"), QStringLiteral("room/Pressure")}); }));
	curves.setPaths({QStringLiteral("room/Limit")});
	{
		ux::TelemetryField another;
		another.setSession(&session);
		another.setPath(QStringLiteral("room/Dew"));
		CHECK(await([&] { return session.missing() == QStringList({QStringLiteral("room/Dew"), QStringLiteral("room/Humidity")}); }));
	}
	CHECK(await([&] { return session.missing() == QStringList(QStringLiteral("room/Humidity")); }));
	// The device gone: nothing is known to be missing.
	session.close();
	CHECK(await([&] { return !session.connected() && session.missing().isEmpty(); }));
	// Told once for all that a device brings.
	const auto before = told;
	CHECK(session.open() && await([&] { return session.missing().size() == 1; }));
	QTest::qWait(50);
	CHECK(told == before + 1);
	session.close();
	CHECK(await([&] { return !session.connected(); }));
}

// Tried again and again, the reason stays, and so does the way to stop trying.
void reason()
{
	ux::TelemetrySession session;
	session.setPort(nobody());
	session.setReconnectInterval(50);
	unsigned tries = 0, silent = 0, idle = 0;
	bool known = false;
	QObject::connect(&session, &ux::TelemetrySession::stateChanged, &session, [&] {
		tries += session.connecting();
		known |= !session.problem().isEmpty();
		silent += known && session.problem().isEmpty();
		idle += !session.trying();
	});
	CHECK(!session.trying() && session.open() && session.trying());
	CHECK(await([&] { return known && tries >= 4; }, 30000));
	std::printf("  tried %u times, %u of its changes without the reason, %u as if it had given up\n", tries, silent, idle);
	CHECK(silent == 0 && idle == 0 && session.status() != ux::Status::Ok);
	const auto port = quint16(session.port());
	const auto said = session.problem();
	// Closed, it is not looked for, and why there was none is still there to read.
	session.close();
	CHECK(await([&] { return !session.connecting(); }) && !session.trying() && session.problem() == said);
	QTest::qWait(200);
	CHECK(!session.trying() && !session.connecting());
	// The device comes: nothing is wrong any more.
	Device device("Bench", port);
	CHECK(session.open() && session.problem().isEmpty());
	CHECK(await([&] { return session.connected(); }) && !session.trying() && session.problem().isEmpty());
	session.close();
	CHECK(await([&] { return !session.connected(); }));
	// Without reconnectInterval one attempt is all.
	session.setReconnectInterval(0);
	session.setPort(nobody());
	CHECK(session.open() && await([&] { return !session.connecting(); }, 30000) && !session.trying() && !session.problem().isEmpty());
	// Asked anew by a person, the old reason is not said of the new address.
	CHECK(session.open() && session.problem().isEmpty());
	session.close();
}

// Over a connection of the program's own nobody here tries again: every attempt is the
// program's, perhaps at another address, and has no reason but its own.
void program()
{
	qt::ConnectionSession connection;
	ux::QtConnectionBinding binding(&connection);
	auto* provider = binding.createProvider();
	ux::TelemetrySession session(connection, binding, *provider);
	CHECK(session.problem().isEmpty() && session.status() == ux::Status::Idle);
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), nobody()));
	CHECK(await([&] { return !session.connecting(); }, 30000) && !session.problem().isEmpty() && session.status() == ux::Status::Failed);
	CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), nobody()) && session.connecting());
	std::printf("  while the next attempt runs: '%s'\n", qPrintable(session.problem()));
	CHECK(session.problem().isEmpty());
	// Ended by the program: nothing failed.
	connection.disconnect();
	CHECK(await([&] { return !session.connecting(); }) && session.problem().isEmpty() && session.status() == ux::Status::Idle);
}

// The network: an address and a port typed, Enter, the state, what is missing, the end.
void network()
{
	Device device;
	Shown shown(plain + QStringLiteral("\nTelemetryField { session: dev; path: \"room/Temperature\" }"));
	CHECK(!shown.item("connectionWay") && shown.text("connectionAddress") == QStringLiteral("127.0.0.1"));
	CHECK(shown.text("connectionPort") == QStringLiteral("5577") && shown.text("connectionButton") == QStringLiteral("Connect"));
	CHECK(shown.text("connectionState") == QStringLiteral("Not connected") && !shown.item("connectionProblem"));
	shown.type("connectionAddress", QStringLiteral("localhost"));
	CHECK(shown.session->host() == QStringLiteral("localhost"));
	shown.type("connectionAddress", QStringLiteral("127.0.0.1"));
	shown.type("connectionPort", QString::number(device.listener.port()));
	CHECK(shown.session->port() == int(device.listener.port()) && !shown.session->connecting());
	// A device says its name a moment after it is there: until then the bar does not say it has none.
	Heard state(shown.item("connectionState"));
	QTest::keyClick(shown.window, Qt::Key_Return);
	CHECK(shown.text("connectionButton") == QStringLiteral("Cancel"));
	CHECK(await([&] { return shown.session->connected(); }));
	CHECK(await([&] { return shown.text("connectionState") == QStringLiteral("Connected to Bench"); }));
	std::printf("  the bar says: %s\n", qPrintable(state.words.join(QStringLiteral(" | "))));
	CHECK(state.words == QStringList({QStringLiteral("Connecting…"), QStringLiteral("Connected"), QStringLiteral("Connected to Bench")}));
	CHECK(shown.text("connectionButton") == QStringLiteral("Disconnect") && !shown.item("connectionMissing"));
	// The keyboard is on the button now, for the fields are shut.
	CHECK(!shown.item("connectionAddress")->isEnabled() && shown.item("connectionButton")->hasActiveFocus());
	QTest::keyClick(shown.window, Qt::Key_Space);
	CHECK(await([&] { return !shown.session->connected(); }));
	CHECK(await([&] { return shown.text("connectionButton") == QStringLiteral("Connect"); }) &&
	      shown.item("connectionAddress")->isEnabled() && !shown.item("connectionProblem"));
	// Another way than the program's: its own address, set by the program, is in the field.
	shown.session->setHost(QStringLiteral("192.168.1.50"));
	shown.session->setPort(1234);
	CHECK(shown.text("connectionAddress") == QStringLiteral("192.168.1.50") && shown.text("connectionPort") == QStringLiteral("1234"));
	// From the keyboard alone: address, port, button.
	shown.item("connectionAddress")->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown.window, Qt::Key_Tab);
	CHECK(shown.item("connectionPort")->hasActiveFocus());
	QTest::keyClick(shown.window, Qt::Key_Tab);
	CHECK(shown.item("connectionButton")->hasActiveFocus());
}

// Nobody answers and it is tried again: the bar's words stand still.
void steady()
{
	Shown shown(plain, QStringLiteral("reconnectInterval: 50; port: %1").arg(nobody()));
	shown.click("connectionButton");
	CHECK(shown.text("connectionState") == QStringLiteral("Connecting…"));
	CHECK(await([&] { return shown.item("connectionProblem") != nullptr; }, 30000));
	checks::calm(shown.window);
	const auto problem = shown.text("connectionProblem");
	const auto below = shown.item("below")->mapToScene(QPointF{}).y();
	QElapsedTimer taken;
	unsigned tries = 0;
	QObject::connect(shown.session, &ux::TelemetrySession::stateChanged, &shown.engine, [&] {
		tries += shown.session->connecting();
		CHECK(shown.text("connectionProblem") == problem && shown.text("connectionState") == QStringLiteral("Trying again…"));
		CHECK(shown.text("connectionButton") == QStringLiteral("Cancel"));
		CHECK(!shown.item("connectionAddress")->isEnabled());
	});
	taken.start();
	CHECK(await([&] { return tries >= 3; }, 30000));
	CHECK(!problem.isEmpty() && shown.item("below")->mapToScene(QPointF{}).y() == below);
	QObject::disconnect(shown.session, nullptr, &shown.engine, nullptr);
	shown.click("connectionButton");
	CHECK(await([&] { return shown.text("connectionButton") == QStringLiteral("Connect"); }));
	CHECK(shown.text("connectionState") == QStringLiteral("Not connected") && shown.text("connectionProblem") == problem);
}

// A device that was there and went: the bar says for which one it looks, and where, without a flicker while it is tried
// again; Stop looking ends it, and Connect finds the device by hand.
void went()
{
	auto device = std::make_unique<Device>("Pump 3");
	const auto port = device->listener.port();
	Shown shown(plain, QStringLiteral("reconnect: TelemetrySession.Always; port: %1").arg(port));
	shown.click("connectionButton");
	CHECK(await([&] { return shown.session->connected() && !shown.session->deviceName().isEmpty(); }) && shown.session->lookingFor().isEmpty());
	device.reset();
	const auto words = QStringLiteral("Looking for Pump 3 P-0001 on 127.0.0.1:%1…").arg(port);
	CHECK(await([&] { return !shown.session->connected(); }) && shown.text("connectionState") == words && shown.text("connectionButton") == QStringLiteral("Stop looking"));
	// In a narrow window the words have a line of their own from here on; from one try to the next nothing moves.
	const auto place = [&] {
		checks::calm(shown.window);
		return std::pair(shown.item("connectionState")->mapToScene(QPointF{}), shown.item("below")->mapToScene(QPointF{}));
	};
	const auto at = place();
	unsigned tries = 0;
	bool still = true;
	QObject::connect(shown.session, &ux::TelemetrySession::stateChanged, &shown.engine, [&] {
		tries += shown.session->connecting();
		still = still && shown.text("connectionState") == words && shown.text("connectionButton") == QStringLiteral("Stop looking");
	});
	CHECK(await([&] { return tries >= 2; }, 30000) && still && place() == at);
	QObject::disconnect(shown.session, nullptr, &shown.engine, nullptr);
	shown.click("connectionButton");
	CHECK(await([&] { return shown.text("connectionButton") == QStringLiteral("Connect"); }) && shown.text("connectionState") == QStringLiteral("Not connected"));
	QTest::qWait(1500);
	CHECK(!shown.session->trying() && shown.session->lookingFor().isEmpty());
	device = std::make_unique<Device>("Pump 3", port);
	shown.click("connectionButton");
	CHECK(await([&] { return shown.session->connected(); }));
	shown.close();
}

// What this device does not have, beside the word that it is connected.
void named()
{
	Device device;
	const auto fields = [](std::initializer_list<const char*> paths) {
		QString out;
		for (const auto* path : paths)
			out += QStringLiteral("TelemetryField { session: dev; path: \"%1\" }\n").arg(QLatin1String(path));
		return out;
	};
	const auto words = [&](std::initializer_list<const char*> paths) {
		Shown shown(plain + QStringLiteral("\nItem { ") + fields(paths) + QStringLiteral(" }"),
		            QStringLiteral("port: %1; autoConnect: true").arg(device.listener.port()));
		CHECK(await([&] { return shown.session->connected() && shown.item("connectionMissing"); }));
		// Its name comes a moment after it is there (network()).
		CHECK(await([&] { return shown.text("connectionState") == QStringLiteral("Connected to Bench"); }));
		const auto said = shown.text("connectionMissing");
		shown.close();
		CHECK(await([&] { return !shown.item("connectionMissing"); }));
		return said;
	};
	CHECK(words({"room/Temperature", "room/Dew"}) == QStringLiteral("This device has no room/Dew"));
	CHECK(words({"room/Dew", "room/Air"}) == QStringLiteral("This device has no room/Air and room/Dew"));
	CHECK(words({"a/A", "a/B", "a/C", "a/D"}) == QStringLiteral("This device has no a/A, a/B, a/C and a/D"));
	CHECK(words({"a/A", "a/B", "a/C", "a/D", "a/E", "a/F"}) == QStringLiteral("This device has no a/A, a/B, a/C and 3 more"));
}

// A serial port beside the network: the ports by what they are, one typed, none there.
void serial()
{
	Device device;
	Uart::there = {QStringLiteral("COM3"), QStringLiteral("COM6")};
	Uart::said = {QString{}, QStringLiteral("STMicroelectronics STLink Virtual COM Port")};
	Uart::behind = device.listener.port();
	Shown shown(both);
	auto* uart = shown.root->findChild<Uart*>(QStringLiteral("uart"));
	auto* way = shown.item("connectionWay");
	CHECK(uart && way && way->property("displayText") == QStringLiteral("Network") && !shown.session->link());
	way->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown.window, Qt::Key_Down);
	CHECK(way->property("displayText") == QStringLiteral("Serial port") && shown.session->link() == uart);
	auto* port = shown.item("connectionSerialPort");
	auto* baud = shown.item("connectionBaudRate");
	CHECK(port && baud && !shown.item("connectionAddress") && !shown.item("connectionPort"));
	CHECK(await([&] { return choices(port) == 2; }));
	// Nothing is chosen for the person, and pressing Connect says what is wanted.
	CHECK(said(port).isEmpty() && uart->portName().isEmpty() && said(baud) == QStringLiteral("115200"));
	shown.click("connectionButton");
	CHECK(shown.text("connectionProblem") == QStringLiteral("No serial port is named.") && !shown.session->trying());
	// Chosen from the list, by the keyboard.
	const auto open = [&] { return port->property("listOpen").toBool(); };
	port->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown.window, Qt::Key_Down);
	CHECK(await(open));
	QTest::keyClick(shown.window, Qt::Key_Down);
	QTest::keyClick(shown.window, Qt::Key_Return);
	CHECK(await([&] { return !open(); }) && !shown.session->trying());
	CHECK(uart->portName() == QStringLiteral("COM6") && said(port) == QStringLiteral("COM6"));
	// What was wanted is there now.
	CHECK(!shown.item("connectionProblem"));
	CHECK(port->property("words") == QStringLiteral("STMicroelectronics STLink Virtual COM Port"));
	// Its list says what each one is, whole.
	shown.click("connectionSerialPortChoices");
	auto* popup = port->findChild<QObject*>(QStringLiteral("connectionSerialPortList"));
	CHECK(popup && await(open));
	auto* list = popup->property("contentItem").value<QQuickItem*>();
	checks::calm(shown.window);
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
		CHECK(shown.window->grabWindow().save(shots + QStringLiteral("/bar-ports.png")));
	QStringList rows;
	checks::collect(list, rows);
	std::printf("  the list: %s\n", qPrintable(rows.join(QStringLiteral(" | "))));
	CHECK(rows.contains(QStringLiteral("COM3")) && rows.contains(QStringLiteral("STMicroelectronics STLink Virtual COM Port")));
	const std::function<void(QQuickItem*)> whole = [&](QQuickItem* item) {
		if (item->property("truncated").toBool())
			std::printf("  cut: %s\n", qPrintable(item->property("text").toString()));
		CHECK(!item->property("truncated").toBool());
		for (auto* child : item->childItems())
			whole(child);
	};
	whole(list);
	// Escape closes the list and leaves the choice, and a row pressed is chosen.
	QTest::keyClick(shown.window, Qt::Key_Escape);
	CHECK(await([&] { return !popup->property("visible").toBool(); }) && uart->portName() == QStringLiteral("COM6"));
	for (const auto* row : {"connectionSerialPortRow_0", "connectionSerialPortRow_1"}) {
		shown.click("connectionSerialPortChoices");
		CHECK(await(open));
		checks::calm(shown.window);
		auto* pressed = checks::visual(list, row);
		CHECK(pressed);
		QTest::mouseClick(shown.window, Qt::LeftButton, {}, pressed->mapToScene(QPointF(pressed->width() / 2, pressed->height() / 2)).toPoint());
		CHECK(await([&] { return !popup->property("visible").toBool(); }) && said(port) == uart->portName());
		CHECK(uart->portName() == (qstrcmp(row, "connectionSerialPortRow_0") == 0 ? QStringLiteral("COM3") : QStringLiteral("COM6")));
	}
	// Another baud rate, typed.
	shown.type("connectionBaudRate", QStringLiteral("57600"));
	CHECK(uart->baudRate() == 57600 && uart->portName() == QStringLiteral("COM6"));
	QTest::keyClick(shown.window, Qt::Key_Return);
	CHECK(await([&] { return shown.session->connected(); }) && !port->isEnabled() && !baud->isEnabled());
	shown.close();
	// The device unplugged: said, and the choice stays for when it is back.
	Uart::there = {QStringLiteral("COM3")};
	Uart::said = {QString{}};
	CHECK(await([&] { return shown.text("connectionHint").contains(QStringLiteral("does not list this port")); }));
	CHECK(uart->portName() == QStringLiteral("COM6") && said(port) == QStringLiteral("COM6"));
	// One typed that no list has.
	shown.type("connectionSerialPort", QStringLiteral("/dev/ttyACM0"));
	CHECK(uart->portName() == QStringLiteral("/dev/ttyACM0"));
	Uart::there = {QStringLiteral("COM3"), QStringLiteral("ttyACM0")};
	Uart::said = {QString{}, QStringLiteral("STM32 STLink")};
	CHECK(await([&] { return !shown.item("connectionHint"); }) && uart->portName() == QStringLiteral("/dev/ttyACM0") &&
	      said(port) == QStringLiteral("/dev/ttyACM0"));
	// Another name of a port that is there: nothing is known against it, so nothing is said.
	uart->setPortName(QStringLiteral("/dev/serial/by-id/usb-STMicroelectronics_STLINK-V3-if02"));
	checks::calm(shown.window);
	CHECK(!shown.item("connectionHint"));
#ifdef Q_OS_WIN
	uart->setPortName(QStringLiteral("com3"));
	checks::calm(shown.window);
	CHECK(!shown.item("connectionHint"));
#endif
	uart->setPortName(QStringLiteral("COM4"));
	CHECK(await([&] { return shown.text("connectionHint").contains(QStringLiteral("does not list this port")); }));
	// None there at all.
	Uart::there = Uart::said = {};
	uart->setPortName({});
	CHECK(await([&] { return shown.text("connectionHint").startsWith(QStringLiteral("No serial port on this computer.")); }));
	CHECK(said(port).isEmpty());
}

// What is typed stays what it is, whatever the lists have that begins with it.
void typed()
{
	Uart::there = {QStringLiteral("COM3"), QStringLiteral("COM10"), QStringLiteral("COM12")};
	Uart::said = {QString{}, QString{}, QString{}};
	Shown shown(both, QStringLiteral("link: null"));
	auto* uart = shown.root->findChild<Uart*>(QStringLiteral("uart"));
	auto* way = shown.item("connectionWay");
	way->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(shown.window, Qt::Key_Down);
	checks::calm(shown.window);
	unsigned wrong = 0;
	for (const auto* name : {"COM1", "com", "COM1", "COM"}) {
		shown.type("connectionSerialPort", QString::fromLatin1(name));
		std::printf("  typed %s: the field has \"%s\", the link %s\n", name, qPrintable(said(shown.item("connectionSerialPort"))), qPrintable(uart->portName()));
		wrong += said(shown.item("connectionSerialPort")) != QLatin1String(name) || uart->portName() != QLatin1String(name);
	}
	for (const int rate : {10000, 9600, 2000, 46080}) {
		shown.type("connectionBaudRate", QString::number(rate));
		std::printf("  typed %d baud: the field has \"%s\", the link %d\n", rate, qPrintable(said(shown.item("connectionBaudRate"))), uart->baudRate());
		wrong += said(shown.item("connectionBaudRate")) != QString::number(rate) || uart->baudRate() != rate;
	}
	CHECK(wrong == 0);
}

// The only port on USB is likely the device: it is put into the empty field, once, and
// never over what a person or the program said. Connecting stays the person's.
void offered()
{
	QSettings().clear();
	Device device;
	Uart::behind = device.listener.port();
	const auto none = [] {
		Uart::there = {QStringLiteral("COM3")};
		Uart::said = {QString{}};
		UsbUart::likely.clear();
	};
	const auto plugged = [](const char* likely = "COM6") {
		Uart::there = {QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM3")};
		Uart::said = {QStringLiteral("STLink"), QString{}, QString{}};
		UsbUart::likely = QString::fromLatin1(likely);
	};
	const auto bar = [](const char* more) {
		return QStringLiteral("TelemetryConnectionBar { objectName: \"bar\"; session: dev; network: false; %1 Layout.fillWidth: true; links: [UsbUart { objectName: \"uart\" }] }").arg(QLatin1String(more));
	};
	const auto port = [](const Shown& shown) {
		auto* uart = shown.root->findChild<UsbUart*>(QStringLiteral("uart"));
		CHECK(uart && said(shown.item("connectionSerialPort")) == uart->portName());
		return uart->portName();
	};
	const auto quiet = [] { QTest::qWait(2300); }; // the ports are looked for again meanwhile
	const auto six = QStringLiteral("COM6");
	{
		// Plugged in while the window stands; and two on USB are no hint.
		none();
		Shown shown(bar("category: \"\";"));
		CHECK(port(shown).isEmpty());
		plugged("");
		quiet();
		CHECK(port(shown).isEmpty());
		UsbUart::likely = six;
		CHECK(await([&] { return port(shown) == six; }));
		quiet();
		CHECK(!shown.session->trying() && !shown.session->connected());
		// Cleared, it stays so.
		shown.click("connectionSerialPort");
		QTest::keySequence(shown.window, QKeySequence::SelectAll);
		QTest::keyClick(shown.window, Qt::Key_Delete);
		quiet();
		CHECK(port(shown).isEmpty());
		shown.type("connectionSerialPort", six);
		QTest::keyClick(shown.window, Qt::Key_Return);
		CHECK(await([&] { return shown.session->connected(); }));
		shown.close();
	}
	{
		// There from the beginning. Typed over, and typed before it was plugged in.
		plugged();
		Shown shown(bar("category: \"\";"));
		CHECK(await([&] { return port(shown) == six; }));
		shown.type("connectionSerialPort", QStringLiteral("COM7"));
		quiet();
		CHECK(port(shown) == QStringLiteral("COM7"));
		none();
		Shown another(bar("category: \"\";"));
		another.type("connectionSerialPort", QStringLiteral("COM9"));
		plugged();
		quiet();
		CHECK(port(another) == QStringLiteral("COM9"));
	}
	{
		// A program that connects by itself, and one that names its port.
		plugged();
		Shown automatic(bar("category: \"\";"), QStringLiteral("autoConnect: true"));
		CHECK(await([&] { return port(automatic) == six; }));
		quiet();
		CHECK(!automatic.session->trying() && !automatic.session->connected());
		Shown named(QStringLiteral("TelemetryConnectionBar { session: dev; category: \"\"; Layout.fillWidth: true; links: [UsbUart { objectName: \"uart\"; portName: \"COM7\" }] }"));
		quiet();
		CHECK(named.root->findChild<UsbUart*>(QStringLiteral("uart"))->portName() == QStringLiteral("COM7"));
	}
	{
		// The next start: what was never chosen is offered, what was cleared is not.
		none();
		{ Shown first(bar("")); first.click("connectionButton"); }
		plugged();
		{
			Shown second(bar(""));
			CHECK(await([&] { return port(second) == six; }));
			second.click("connectionSerialPort");
			QTest::keySequence(second.window, QKeySequence::SelectAll);
			QTest::keyClick(second.window, Qt::Key_Delete);
			second.click("connectionButton");
		}
		Shown third(bar(""));
		quiet();
		CHECK(port(third).isEmpty());
	}
}

// A port that was only offered is nobody's choice, and not kept as one: with autoConnect the
// next start would open whatever stands at that port then. Typed, picked or connected with, it is.
void kept()
{
	Device device;
	Uart::behind = device.listener.port();
	Uart::there = {QStringLiteral("COM6"), QStringLiteral("COM3")};
	Uart::said = {QStringLiteral("STLink"), QString{}};
	UsbUart::likely = QStringLiteral("COM6");
	const auto six = QStringLiteral("COM6");
	const auto one = QStringLiteral("TelemetryConnectionBar { session: dev; network: false; Layout.fillWidth: true; links: [%1] }");
	const auto alone = one.arg(QStringLiteral("UsbUart { objectName: \"uart\" }"));
	// Two bars of one session, as on two pages.
	const auto twice = QStringLiteral("UsbUart { id: port; objectName: \"uart\" }\n%1\n%1").arg(one.arg(QStringLiteral("port")));
	const auto beside = QString(alone).replace(QStringLiteral("network: false;"), QString{});
	const auto tab = [](const Shown& shown, int times) {
		for (; times > 0; --times)
			QTest::keyClick(shown.window, Qt::Key_Tab);
	};
	struct Way {
		const char* what;
		QString bar;
		std::function<void(Shown&)> does;
		bool chosen = false;
	};
	const std::vector<Way> ways{
	    {"does nothing", alone, [](Shown&) {}},
	    {"tabs through", alone, [&](Shown& shown) {
		     shown.item("connectionSerialPort")->forceActiveFocus(Qt::TabFocusReason);
		     tab(shown, 3);
	     }},
	    {"tabs through two bars", twice, [&](Shown& shown) {
		     shown.item("connectionSerialPort")->forceActiveFocus(Qt::TabFocusReason);
		     tab(shown, 6);
	     }},
	    {"changes the baud rate", alone, [&](Shown& shown) {
		     shown.type("connectionBaudRate", QStringLiteral("9600"));
		     tab(shown, 1);
	     }},
	    {"picks a baud rate", alone, [](Shown& shown) {
		     shown.click("connectionBaudRate");
		     QTest::keyClick(shown.window, Qt::Key_Down);
		     checks::calm(shown.window);
		     QTest::keyClick(shown.window, Qt::Key_Return);
	     }},
	    {"clicks in and out", alone, [](Shown& shown) {
		     shown.click("connectionSerialPort");
		     shown.click("connectionBaudRate");
	     }},
	    {"looks at the list", alone, [&](Shown& shown) {
		     shown.click("connectionSerialPortChoices");
		     checks::calm(shown.window);
		     QTest::keyClick(shown.window, Qt::Key_Escape);
		     tab(shown, 3);
	     }},
	    {"takes the serial port as the way", beside, [&](Shown& shown) {
		     CHECK(await([&] { return !shown.session->trying(); }, 30000));
		     shown.item("connectionWay")->forceActiveFocus(Qt::TabFocusReason);
		     QTest::keyClick(shown.window, Qt::Key_Down);
		     checks::calm(shown.window);
	     }},
	    {"types it", alone, [&](Shown& shown) {
		     shown.type("connectionSerialPort", six);
		     tab(shown, 1);
	     }, true},
	    {"picks it", alone, [](Shown& shown) {
		     shown.click("connectionSerialPortChoices");
		     checks::calm(shown.window);
		     QTest::keyClick(shown.window, Qt::Key_Return);
	     }, true},
	    {"connects by the button", alone, [](Shown& shown) {
		     shown.click("connectionButton");
		     CHECK(await([&] { return shown.session->connected(); }));
		     shown.close();
	     }, true},
	    {"connects by Return", alone, [](Shown& shown) {
		     shown.click("connectionSerialPort");
		     QTest::keyClick(shown.window, Qt::Key_Return);
		     CHECK(await([&] { return shown.session->connected(); }));
		     shown.close();
	     }, true},
	};
	const auto automatic = QStringLiteral("autoConnect: true; port: %1").arg(nobody());
	const auto offeredIn = [&](const Shown& shown) {
		auto* uart = shown.root->findChild<UsbUart*>(QStringLiteral("uart"));
		return await([&] { return uart->portName() == six; }, 30000);
	};
	unsigned wrong = 0;
	const auto next = [&](const char* what, const QString& bar, bool chosen) {
		Shown shown(bar, automatic + QStringLiteral("; reconnectInterval: 200"));
		// One that was chosen connects by itself; another is offered once more, and that is all.
		const bool connects = await([&] { return shown.session->connected(); }, chosen ? 6000 : 600);
		if (!connects && !chosen) {
			wrong += !offeredIn(shown);
			QTest::qWait(400);
		}
		const bool still = connects || shown.session->connected() || shown.session->trying();
		std::printf("  who %s: at the next start %s\n", what, still ? "connected by itself" : "not connected");
		wrong += still != chosen;
		shown.close();
	};
	for (const auto& way : ways) {
		QSettings().clear();
		{
			Shown shown(way.bar, automatic);
			if (way.bar != beside)
				CHECK(offeredIn(shown));
			way.does(shown);
		}
		next(way.what, way.bar, way.chosen);
	}
	{
		// The port of a program that began at another address is not this one's either, once
		// something else of this one's is kept.
		QSettings().clear();
		QSettings().setValue(QStringLiteral("Connection/program"), QStringLiteral("another"));
		QSettings().setValue(QStringLiteral("Connection/serialPort1"), QStringLiteral("COM3"));
		{
			Shown shown(alone, automatic);
			CHECK(offeredIn(shown));
			shown.type("connectionBaudRate", QStringLiteral("9600"));
			tab(shown, 1);
		}
		next("changes the baud rate after another program", alone, false);
	}
	CHECK(wrong == 0);
}

// What the field with a list does beside typing: its row, its words for a screen reader, its end.
void field()
{
	Device device;
	Uart::behind = device.listener.port();
	UsbUart::likely.clear();
	const auto plug = [](const QStringList& ports) {
		Uart::there = ports;
		Uart::said = QStringList(ports.size(), QString{});
	};
	plug({QStringLiteral("COM3"), QStringLiteral("COM10"), QStringLiteral("COM12")});
	Shown shown(QStringLiteral("TelemetryConnectionBar { session: dev; category: \"\"; network: false; Layout.fillWidth: true; links: [UsbUart { objectName: \"uart\" }] }"));
	auto* uart = shown.root->findChild<UsbUart*>(QStringLiteral("uart"));
	auto* port = shown.item("connectionSerialPort");
	auto* baud = shown.item("connectionBaudRate");
	const auto key = [&](Qt::Key which) {
		QTest::keyClick(shown.window, which);
		checks::calm(shown.window);
	};
	const auto open = [&] { return port->property("listOpen").toBool(); };
	const auto marked = [&] {
		auto* rows = shown.item("connectionSerialPortRows");
		const auto at = rows ? rows->property("currentIndex").toInt() : -1;
		return at >= 0 && at < Uart::there.size() ? Uart::there[at] : QString{};
	};
	unsigned wrong = 0;
	const auto look = [&](bool right, const char* what, const QString& got) {
		std::printf("  %s %s: %s\n", right ? "ok  " : "FAIL", what, qPrintable(got));
		wrong += !right;
	};
	// Another port comes, and goes, while the list is open.
	shown.click("connectionSerialPort");
	key(Qt::Key_Down);
	key(Qt::Key_Down);
	CHECK(open() && marked() == QStringLiteral("COM10"));
	plug({QStringLiteral("COM6"), QStringLiteral("COM3"), QStringLiteral("COM10"), QStringLiteral("COM12")});
	uart->refreshPorts();
	checks::calm(shown.window);
	look(marked() == QStringLiteral("COM10"), "a port came, the row stays", marked());
	key(Qt::Key_Return);
	look(uart->portName() == QStringLiteral("COM10"), "and Return takes it", uart->portName());
	uart->setPortName(QStringLiteral("COM10"));
	key(Qt::Key_Down);
	key(Qt::Key_Down);
	CHECK(open() && marked() == QStringLiteral("COM12"));
	plug({QStringLiteral("COM6"), QStringLiteral("COM10")});
	uart->refreshPorts();
	checks::calm(shown.window);
	look(marked() == QStringLiteral("COM10"), "its row is gone, the field's is marked", marked());
	key(Qt::Key_Escape);
	// The same port, typed in another way.
#ifdef Q_OS_WIN
	const auto typed = QStringLiteral("com6");
#else
	const auto typed = QStringLiteral("/dev/COM6");
#endif
	plug({QStringLiteral("COM3"), QStringLiteral("COM6")});
	uart->refreshPorts();
	shown.type("connectionSerialPort", typed);
	key(Qt::Key_Down);
	look(marked() == QStringLiteral("COM6"), "the row of what is typed in another way", marked());
	key(Qt::Key_Return);
	look(uart->portName() == QStringLiteral("COM6"), "and Return takes it", uart->portName());
	uart->setPortName(QStringLiteral("COM6"));
	// What a screen reader asks for.
	for (auto* each : {port, baud}) {
		auto* access = QAccessible::queryAccessibleInterface(each);
		CHECK(access);
		const auto words = access->textInterface() ? access->textInterface()->text(0, access->textInterface()->characterCount()) : QStringLiteral("no text");
		look(words == said(each) && !access->text(QAccessible::Name).isEmpty(), "a screen reader is told what stands in the field", words);
	}
	// Without a baud rate: the one that is used stands there again.
	shown.click("connectionBaudRate");
	QTest::keySequence(shown.window, QKeySequence::SelectAll);
	key(Qt::Key_Delete);
	CHECK(said(baud).isEmpty());
	key(Qt::Key_Return);
	look(!shown.session->trying() && !shown.session->connected(), "Return without a baud rate connects nothing", said(baud));
	shown.click("connectionButton");
	CHECK(await([&] { return shown.session->connected(); }));
	look(said(baud) == QString::number(uart->baudRate()), "the baud rate in use stands in the field", said(baud));
	shown.close();
	// The connection comes while the list is open.
	shown.click("connectionSerialPort");
	key(Qt::Key_Down);
	CHECK(open());
	CHECK(shown.session->open() && await([&] { return shown.session->connected(); }));
	checks::calm(shown.window);
	look(!open(), "the list closes once connected", open() ? QStringLiteral("open") : QStringLiteral("closed"));
	key(Qt::Key_Up);
	key(Qt::Key_Return);
	look(uart->portName() == QStringLiteral("COM6") && said(port) == QStringLiteral("COM6"), "and the port is the one of the connection", said(port));
	shown.close();
	CHECK(wrong == 0);
}

// The window never waits for a driver: while the ports are on screen they are looked for
// by the call that returns at once, and until they are known none is said to be missing.
void looking()
{
	Uart::there = Uart::said = {};
	UsbUart::likely.clear();
	UsbUart::known = false;
	Shown shown(QStringLiteral("TelemetryConnectionBar { session: dev; category: \"\"; network: false; Layout.fillWidth: true; links: [UsbUart { objectName: \"uart\" }] }"));
	auto* uart = shown.root->findChild<UsbUart*>(QStringLiteral("uart"));
	CHECK(await([&] { return uart->looks >= 2; }) && uart->waits == 0);
	std::printf("  \"%s\"\n", qPrintable(shown.text("connectionHint")));
	CHECK(shown.text("connectionHint") == QStringLiteral("Looking for ports…"));
	UsbUart::known = true;
	Q_EMIT uart->portsChanged();
	CHECK(await([&] { return shown.text("connectionHint").startsWith(QStringLiteral("No serial port on this computer.")); }));
}

// To the network and back, both ways round, whichever way the program names the link: in the
// session, whose link is null while the network is chosen, or beside it. And a list that changes.
void back()
{
	Device device;
	Uart::there = {QStringLiteral("COM6")};
	Uart::said = {QString{}};
	Uart::behind = device.listener.port();
	const auto bar = [](const char* links) {
		return QStringLiteral("TelemetryConnectionBar { objectName: \"bar\"; session: dev; category: \"\"; Layout.fillWidth: true; links: %1 }").arg(QLatin1String(links));
	};
	const auto turn = [&](Shown& shown, bool toSerial) {
		auto* way = shown.item("connectionWay");
		CHECK(way);
		way->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(shown.window, toSerial ? Qt::Key_Down : Qt::Key_Up);
		checks::calm(shown.window);
		CHECK(way->property("count") == 2 && way->property("displayText") == (toSerial ? QStringLiteral("Serial port") : QStringLiteral("Network")));
		CHECK(bool(shown.item("connectionSerialPort")) == toSerial && bool(shown.item("connectionAddress")) != toSerial);
		CHECK(bool(shown.session->link()) == toSerial);
		if (toSerial)
			CHECK(said(shown.item("connectionSerialPort")) == QStringLiteral("COM6") &&
			      said(shown.item("connectionBaudRate")) == QStringLiteral("57600"));
	};
	for (const auto& [links, session, serialFirst] : std::initializer_list<std::tuple<const char*, const char*, bool>>{
	         {"[dev.link]", "link: Uart { portName: \"COM6\"; baudRate: 57600 }", true},
	         {"[dev.uart]", "readonly property Uart uart: Uart { portName: \"COM6\"; baudRate: 57600 }", false},
	         {"[dev.uart]", "readonly property Uart uart: Uart { portName: \"COM6\"; baudRate: 57600 }\nlink: uart", true}}) {
		Shown shown(bar(links), QString::fromLatin1(session));
		std::printf("  links: %s, %s first\n", links, serialFirst ? "the port" : "the network");
		CHECK(bool(shown.item("connectionSerialPort")) == serialFirst);
		for (const bool toSerial : {!serialFirst, serialFirst, !serialFirst, serialFirst, true})
			if (bool(shown.session->link()) != toSerial)
				turn(shown, toSerial);
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected(); }));
		shown.close();
		turn(shown, false);
		turn(shown, true);
	}
	// The program chooses, for one bar and another over the same session: the fields say what is opened.
	{
		Shown shown(bar("[dev.uart]") + QStringLiteral("\nTelemetryConnectionBar { session: dev; category: \"\"; Layout.fillWidth: true; links: [dev.uart] }"),
		            QStringLiteral("readonly property Uart uart: Uart { objectName: \"uart\"; portName: \"COM6\"; baudRate: 57600 }"));
		auto* uart = shown.root->findChild<Uart*>(QStringLiteral("uart"));
		CHECK(uart && !shown.item("connectionSerialPort"));
		shown.session->setLink(uart);
		checks::calm(shown.window);
		int bars = 0;
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
			if (!item->isVisible())
				return;
			const auto name = item->objectName();
			if (name == QStringLiteral("connectionSerialPort") || name == QStringLiteral("connectionBaudRate")) {
				++bars;
				std::printf("  %s: '%s'\n", qPrintable(name), qPrintable(said(item)));
				CHECK(said(item) == (name == QStringLiteral("connectionBaudRate") ? QStringLiteral("57600") : QStringLiteral("COM6")));
			}
			for (auto* child : item->childItems())
				look(child);
		};
		look(shown.window->contentItem());
		CHECK(bars == 4);
		shown.session->setLink(nullptr);
		checks::calm(shown.window);
		CHECK(shown.item("connectionAddress") && !shown.item("connectionSerialPort"));
	}
	// The list goes and comes, and the link in it is destroyed: the network is there all the while.
	Shown shown(bar("many.ways") + QStringLiteral("\nItem { id: many; objectName: \"many\"; property list<TelemetryLink> ways }"));
	auto* many = shown.root->findChild<QQuickItem*>(QStringLiteral("many"));
	CHECK(many && !shown.item("connectionWay") && shown.item("connectionAddress"));
	const auto put = [&](const char* ways) {
		QQmlExpression set(qmlContext(many), many, QStringLiteral("ways = ") + QLatin1String(ways));
		(void)set.evaluate();
		CHECK(!set.hasError());
		checks::calm(shown.window);
	};
	QQmlComponent maker(&shown.engine);
	maker.setData("import ProgramCheck\nUart { portName: \"COM6\"; baudRate: 57600 }", QUrl());
	std::unique_ptr<QObject> link(maker.create());
	CHECK(link);
	shown.engine.rootContext()->setContextProperty(QStringLiteral("later"), link.get());
	put("[later]");
	turn(shown, true);
	put("[]");
	CHECK(!shown.item("connectionWay") && shown.item("connectionAddress") && !shown.session->link());
	put("[later]");
	turn(shown, true);
	// Another way comes to the list: the one in use is still the one the box says.
	std::unique_ptr<QObject> other(maker.create());
	shown.engine.rootContext()->setContextProperty(QStringLiteral("another"), other.get());
	put("[later, another]");
	CHECK(shown.session->link() == link.get() && shown.item("connectionWay")->property("count") == 3);
	CHECK(shown.item("connectionWay")->property("displayText") == QStringLiteral("Serial port") && shown.item("connectionWay")->property("currentIndex") == 1);
	put("[later]");
	CHECK(shown.session->link() == link.get() && shown.item("connectionWay")->property("displayText") == QStringLiteral("Serial port"));
	link.reset();
	checks::calm(shown.window);
	CHECK(shown.item("connectionAddress") && !shown.session->link() && !shown.item("connectionSerialPort"));
}

// The last choice is there at the next start, for each device by itself.
void memory()
{
	QSettings().clear();
	Device device("Kitchen", 0, "M-1"), hall("Hall", 0, "M-2");
	Uart::there = {QStringLiteral("COM6")};
	Uart::said = {QString{}};
	Uart::behind = hall.listener.port();
	const auto bar = [](const char* category) -> QString {
		return QStringLiteral("TelemetryConnectionBar { objectName: \"bar\"; session: dev; %1 Layout.fillWidth: true; links: [Uart { objectName: \"uart\" }] }")
		    .arg(QLatin1String(category));
	};
	const auto kitchen = bar("category: \"Kitchen\";"), byItself = bar(""), atKitchen = QStringLiteral("port: %1").arg(device.listener.port());
	{
		Shown shown(kitchen);
		shown.type("connectionPort", QString::number(device.listener.port()));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected(); }));
		shown.close();
	}
	{
		// Another name of the settings: nothing of the first one's.
		Shown shown(byItself, atKitchen);
		CHECK(shown.session->port() == int(device.listener.port()));
		auto* way = shown.item("connectionWay");
		way->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(shown.window, Qt::Key_Down);
		shown.type("connectionSerialPort", QStringLiteral("COM6"));
		shown.type("connectionBaudRate", QStringLiteral("230400"));
		QTest::keyClick(shown.window, Qt::Key_Return);
		CHECK(await([&] { return shown.session->connected(); }));
		shown.close();
	}
	{
		Shown shown(kitchen);
		CHECK(shown.session->port() == int(device.listener.port()) && !shown.session->link() && !shown.session->trying());
		CHECK(shown.text("connectionPort") == QString::number(device.listener.port()));
	}
	{
		// The way of the last time is where autoConnect goes, not the address the program begins with.
		Shown shown(byItself, QStringLiteral("autoConnect: true; ") + atKitchen);
		CHECK(await([&] { return shown.session->connected() && !shown.session->deviceName().isEmpty(); }));
		CHECK(shown.session->deviceName() == QStringLiteral("Hall"));
		auto* uart = shown.root->findChild<Uart*>(QStringLiteral("uart"));
		CHECK(shown.session->link() == uart && uart->baudRate() == 230400);
		CHECK(said(shown.item("connectionSerialPort")) == QStringLiteral("COM6"));
		CHECK(said(shown.item("connectionBaudRate")) == QStringLiteral("230400"));
		CHECK(shown.item("connectionWay")->property("displayText") == QStringLiteral("Serial port"));
		shown.close();
	}
	{
		// A program that names another address than it did, or a new one of an old name, begins there: what was
		// chosen in the one before is not for it. And a choice made in it is kept again.
		const auto moved = QStringLiteral("port: %1").arg(hall.listener.port());
		{
			Shown shown(byItself, moved);
			CHECK(shown.session->port() == int(hall.listener.port()) && !shown.session->link());
			CHECK(shown.text("connectionPort") == QString::number(hall.listener.port()));
			shown.type("connectionPort", QString::number(device.listener.port()));
			shown.click("connectionButton");
			CHECK(await([&] { return shown.session->connected(); }));
			shown.close();
		}
		Shown again(byItself, moved);
		CHECK(again.session->port() == int(device.listener.port()) && !again.session->link());
	}
	const auto linked = bar("").replace(QStringLiteral("links: [Uart { objectName: \"uart\" }]"), QStringLiteral("links: [dev.link]"));
	{
		Shown shown(linked, QStringLiteral("link: Uart { objectName: \"uart\" }"));
		shown.type("connectionSerialPort", QStringLiteral("COM6"));
		QTest::keyClick(shown.window, Qt::Key_Return);
		CHECK(await([&] { return shown.session->connected(); }));
		shown.close();
	}
	{
		// A session that could not even begin, for its link named no port, begins now.
		Shown shown(linked, QStringLiteral("autoConnect: true; link: Uart { objectName: \"uart\" }"));
		CHECK(await([&] { return shown.session->connected() && shown.session->deviceName() == QStringLiteral("Hall"); }));
		shown.close();
	}
	// A bar made while the session has its device already, as a page that is loaded later is: it says where
	// that is, and takes nothing from the settings, or the session would look for another device next time.
	for (const auto& late : {kitchen, byItself}) {
		Shown shown(QStringLiteral("Loader { objectName: \"page\"; active: false; Layout.fillWidth: true; sourceComponent: Component { %1 } }").arg(late),
		            QStringLiteral("port: %1; reconnectInterval: 200").arg(hall.listener.port()));
		CHECK(shown.session->open() && await([&] { return shown.session->connected(); }));
		shown.root->findChild<QObject*>(QStringLiteral("page"))->setProperty("active", true);
		checks::calm(shown.window);
		std::printf("  made later: port %d, %s\n", shown.session->port(), qPrintable(shown.text("connectionPort")));
		CHECK(shown.session->port() == int(hall.listener.port()) && !shown.session->link() && shown.session->connected());
		CHECK(shown.text("connectionPort") == QString::number(hall.listener.port()) &&
		      shown.item("connectionWay")->property("displayText") == QStringLiteral("Network"));
		shown.close();
	}
	{
		// "" keeps nothing and takes nothing.
		Shown shown(bar("category: \"\";"));
		CHECK(shown.session->port() == 5577 && !shown.session->link());
	}
}

// Which device was at a port last, and when it went: never that it is there. By the name that it has now, with its sign where that does not
// tell which one it is; one row a device, where it was last; and nothing of one that does not say who it is.
void guests()
{
	QSettings().clear();
	QTemporaryDir own;
	auto& names = ux::DeviceNames::instance();
	names.setFile(own.filePath(QStringLiteral("device-names.json")));
	const auto done = qScopeGuard([&] { names.setFile({}); });
	const auto first = "1D003F001251333239353333", second = "2A004B001251333239353333";
	Device pump("NUCLEO-H7S3L8", 0, first), other("NUCLEO-H7S3L8", 0, second), silent("", 0, nullptr);
	Uart::there = {QStringLiteral("COM3"), QStringLiteral("COM6")};
	Uart::said = {QString{}, QStringLiteral("STMicroelectronics STLink Virtual COM Port")};
	const auto bar = QString(both).replace(QStringLiteral("category: \"\""), QStringLiteral("category: \"Ports\""));
	// "COM6: Pump 3 was here, HH:MM", as the list has it when it opens.
	const auto rows = [](const Shown& shown) {
		auto* port = shown.item("connectionSerialPort");
		QMetaObject::invokeMethod(port, "listOpening");
		QStringList out;
		const auto all = port->property("choices").value<QJSValue>().toVariant().toList();
		for (const auto& each : all) {
			const auto row = each.toMap();
			out << row.value(QStringLiteral("value")).toString() + QStringLiteral(": ") + row.value(QStringLiteral("note")).toString().replace(QRegularExpression(QStringLiteral("\\b\\d\\d:\\d\\d$")), QStringLiteral("HH:MM"));
		}
		return out;
	};
	const auto is = [&](const Shown& shown, const QStringList& wanted) {
		const auto now = rows(shown);
		if (now != wanted)
			std::printf("  the ports: %s\n", qPrintable(now.join(QStringLiteral(" | "))));
		return now == wanted;
	};
	const auto visit = [&](Shown& shown, const Device& device, const char* at) {
		Uart::behind = device.listener.port();
		shown.type("connectionSerialPort", QLatin1String(at));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected() && shown.session->connection()->identityState() != qt::ConnectionSession::IdentityState::Reading; }));
		QTest::qWait(30);
		const auto before = QDateTime::currentMSecsSinceEpoch();
		shown.close();
		checks::calm(shown.window);
		return before;
	};
	const auto toSerial = [](Shown& shown) {
		if (shown.item("connectionSerialPort"))
			return;
		shown.item("connectionWay")->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(shown.window, Qt::Key_Down);
		CHECK(await([&] { return shown.item("connectionSerialPort") != nullptr; }));
	};
	{
		Shown shown(bar);
		toSerial(shown);
		CHECK(is(shown, {QStringLiteral("COM3: "), QStringLiteral("COM6: ")}));
		const auto went = visit(shown, pump, "COM6");
		CHECK(is(shown, {QStringLiteral("COM3: "), QStringLiteral("COM6: NUCLEO-H7S3L8 1D003F0012\u20263333 was here, HH:MM")}));
		// The time is that of its going.
		const auto kept = QJsonDocument::fromJson(QSettings().value(QStringLiteral("Ports/ports")).toString().toUtf8()).array().at(0).toObject();
		CHECK(kept.value(QStringLiteral("at")).toDouble() >= double(went) && kept.value(QStringLiteral("id")) == QLatin1String(first));
		CHECK(names.setName(QLatin1String(first), QStringLiteral("Pump %1 3")).isEmpty() && is(shown, {QStringLiteral("COM3: "), QStringLiteral("COM6: Pump %1 3 was here, HH:MM")}));
		CHECK(names.setName(QLatin1String(first), QStringLiteral("Pump 3")).isEmpty());
		// Typed in another way where that is the same port: on Windows alone.
#ifdef Q_OS_WIN
		(void)visit(shown, other, "com3");
#else
		(void)visit(shown, other, "COM3");
#endif
		CHECK(is(shown, {QStringLiteral("COM3: NUCLEO-H7S3L8 2A004B0012\u20263333 was here, HH:MM"), QStringLiteral("COM6: Pump 3 was here, HH:MM")}));
		CHECK(shown.item("connectionSerialPort")->property("words").toString().startsWith(QStringLiteral("NUCLEO-H7S3L8 2A004B0012\u20263333 was here, ")));
	}
	{
		// At the next start too, and in its list, whole.
		Shown shown(bar);
		CHECK(is(shown, {QStringLiteral("COM3: NUCLEO-H7S3L8 2A004B0012\u20263333 was here, HH:MM"), QStringLiteral("COM6: Pump 3 was here, HH:MM")}));
		shown.click("connectionSerialPortChoices");
		CHECK(await([&] { return shown.item("connectionSerialPortRow_1Note") != nullptr; }));
		checks::calm(shown.window);
		for (const auto* note : {"connectionSerialPortRow_0Note", "connectionSerialPortRow_1Note"})
			CHECK(shown.item(note) && !shown.item(note)->property("truncated").toBool());
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			CHECK(shown.window->grabWindow().save(shots + QStringLiteral("/was-here.png")));
		QTest::keyClick(shown.window, Qt::Key_Escape);
		// It is at another port now: one row, where it was last. And where one was that says nothing, nobody can be said to have been.
		(void)visit(shown, pump, "COM3");
		CHECK(is(shown, {QStringLiteral("COM3: Pump 3 was here, HH:MM"), QStringLiteral("COM6: ")}));
		(void)visit(shown, silent, "COM3");
		CHECK(is(shown, {QStringLiteral("COM3: "), QStringLiteral("COM6: ")}));
	}
	// The port, or another way altogether, is named for the next time while the board is there, and then it is called otherwise: it is
	// where it was.
	for (const bool network : {false, true}) {
		QSettings().clear();
		CHECK(names.setName(QLatin1String(first), {}).isEmpty());
		Shown shown(bar);
		auto* uart = shown.root->findChild<Uart*>(QStringLiteral("uart"));
		if (network) {
			shown.type("connectionPort", QString::number(pump.listener.port()));
			uart->setPortName(QStringLiteral("COM6"));
		} else {
			toSerial(shown);
			Uart::behind = pump.listener.port();
			shown.type("connectionSerialPort", QStringLiteral("COM6"));
		}
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected() && shown.session->connection()->identityState() != qt::ConnectionSession::IdentityState::Reading; }));
		if (network)
			shown.session->setLink(uart);
		else
			uart->setPortName(QStringLiteral("COM3"));
		CHECK(names.setName(QLatin1String(first), QStringLiteral("Pump 4")).isEmpty());
		QTest::qWait(30);
		shown.close();
		toSerial(shown);
		CHECK(is(shown, {QStringLiteral("COM3: "), network ? QStringLiteral("COM6: ") : QStringLiteral("COM6: Pump 4 was here, HH:MM")}));
		const auto at = QJsonDocument::fromJson(QSettings().value(QStringLiteral("Ports/devices")).toString().toUtf8()).array();
		CHECK(at.size() == (network ? 1 : 0) && (!network || at[0].toObject().value(QStringLiteral("port")).toInt() == pump.listener.port()));
	}
	// A name may be shortened where there is no room, and "was here" and when never: on the title's line, on one of its own, or there with
	// the name cut in its middle. The whole of it is there on hover and for a screen reader.
	for (const auto& name : {QString{}, QStringLiteral("Umw\u00E4lzpumpe Heizkreis Erdgeschoss, Nordseite, in Reserve"), QStringLiteral("\u0645\u0636\u062E\u0629 \u0627\u0644\u0645\u064A\u0627\u0647 \u0641\u064A \u0627\u0644\u0637\u0627\u0628\u0642"), QStringLiteral("P")}) {
		QSettings().clear();
		CHECK(names.setName(QLatin1String(first), name).isEmpty());
		{
			Shown shown(bar);
			toSerial(shown);
			(void)visit(shown, pump, "COM6");
		}
		for (const int width : {280, 360, 480, 900}) {
			Shown shown(bar, {}, width);
			toSerial(shown);
			shown.click("connectionSerialPortChoices");
			CHECK(await([&] { return shown.item("connectionSerialPortRow_1Note") != nullptr; }));
			checks::calm(shown.window);
			const auto* row = shown.item("connectionSerialPortRow_1");
			const auto* note = shown.item("connectionSerialPortRow_1Note");
			const auto said = note->property("text").toString(), whole = row->property("note").toString();
			const auto place = note->mapRectToItem(row, QRectF(0, 0, note->width(), note->height()));
			const bool good = !note->property("truncated").toBool() && said.contains(QRegularExpression(QStringLiteral(" was here, \\d\\d:\\d\\d$"))) && place.left() >= 0 && place.right() <= row->width() + 0.5 &&
			                  (!name.isEmpty() || said.contains(QStringLiteral(" 1D003F0012\u20263333 was here, "))) && place.bottom() <= row->height() + 0.5 && row->property("text").toString().contains(whole) && whole.startsWith(shown.session->calledAll({QVariantMap{{QStringLiteral("id"), QLatin1String(first)}, {QStringLiteral("name"), QStringLiteral("NUCLEO-H7S3L8")}, {QStringLiteral("keeps"), false}}}).value(0));
			if (!good || width == 280)
				std::printf("  %d px: \"%s\" at %.0f,%.0f of %.0f x %.0f\n", width, qUtf8Printable(said), place.x(), place.y(), row->width(), row->height());
			CHECK(good);
			if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty() && name.startsWith(QStringLiteral("Umw")))
				CHECK(shown.window->grabWindow().save(shots + QStringLiteral("/was-here-%1.png").arg(width, 4, 10, QLatin1Char('0'))));
			QTest::keyClick(shown.window, Qt::Key_Escape);
		}
	}
	// A program that is open over night: the words at the field are of the day on which they are read.
	{
		QSettings().clear();
		Shown shown(bar);
		toSerial(shown);
		(void)visit(shown, pump, "COM6");
		auto* own = shown.item("connectionSerialPort");
		const auto words = [&] { return own->property("words").toString(); };
		CHECK(words().contains(QRegularExpression(QStringLiteral(" was here, \\d\\d:\\d\\d$"))));
		// As it is tomorrow: what was written down is of the day before.
		auto all = QJsonDocument::fromJson(QSettings().value(QStringLiteral("Ports/ports")).toString().toUtf8()).array();
		auto one = all.at(0).toObject();
		one.insert(QStringLiteral("at"), double(QDateTime::currentDateTime().addDays(-1).toMSecsSinceEpoch()));
		all[0] = one;
		QSettings().setValue(QStringLiteral("Ports/ports"), QString::fromUtf8(QJsonDocument(all).toJson()));
		QMetaObject::invokeMethod(own, "listOpening");
		CHECK(words().endsWith(QStringLiteral(" was here, yesterday")));
		// The bar was made on that day, and its list was not opened since; the pointer comes today.
		QQmlExpression(qmlContext(own), own, QStringLiteral("own.today = new Date(Date.now() - 86400000)")).evaluate();
		CHECK(words().contains(QRegularExpression(QStringLiteral(" was here, \\d\\d:\\d\\d$"))));
		QTest::mouseMove(shown.window, QPoint(1, shown.window->height() - 2));
		QTest::mouseMove(shown.window, own->mapToScene(QPointF(own->width() / 2, own->height() / 2)).toPoint());
		CHECK(await([&] { return words().endsWith(QStringLiteral(" was here, yesterday")); }, 2000));
	}
	QSettings().clear();
}

// What is between the port and the device: it may keep everything that the device says, or only the answers to what it is asked
// for its values, each time.
class Cable {
public:
	explicit Cable(quint16 device)
	{
		CHECK(server_.listen(QHostAddress::LocalHost));
		QObject::connect(&server_, &QTcpServer::newConnection, &server_, [this, device] {
			auto* near = server_.nextPendingConnection();
			auto* far = new QTcpSocket(near);
			far->connectToHost(QHostAddress(QHostAddress::LocalHost), device);
			QObject::connect(near, &QTcpSocket::readyRead, far, [this, near, far] {
				const auto asked = near->readAll();
				if (!silent)
					far->write(asked);
			});
			QObject::connect(far, &QTcpSocket::readyRead, near, [this, near, far] {
				const auto said = far->readAll();
				const bool large = said.size() > most;
				if (silent || (large && (loses || once)))
					once = once && !large;
				else
					near->write(said);
			});
			QObject::connect(near, &QTcpSocket::disconnected, near, &QObject::deleteLater);
		});
	}
	quint16 port() const { return server_.serverPort(); }
	bool silent = false, loses = false, once = false;
	// An answer with values is longer than one that says that there is no such Field.
	qsizetype most = 50;

private:
	QTcpServer server_;
};

// The device at a port says nothing any more while its values are read: after ten seconds, and not thirty, the bar says so. And where
// the device answers and the line loses it each time, the line is to blame, in the SDK's words, whole at every width.
void silentLine()
{
	QSettings().clear();
	Device pump("Pump 3");
	Cable cable(pump.listener.port());
	Uart::there = {QStringLiteral("COM6")};
	Uart::said = {QString{}};
	Uart::behind = cable.port();
	for (const bool loses : {false, true}) {
		cable.silent = cable.loses = false;
		Shown shown(both, {}, 420);
		shown.item("connectionWay")->forceActiveFocus(Qt::TabFocusReason);
		if (!shown.item("connectionSerialPort"))
			QTest::keyClick(shown.window, Qt::Key_Down);
		CHECK(await([&] { return shown.item("connectionSerialPort") != nullptr; }));
		shown.type("connectionSerialPort", QStringLiteral("COM6"));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected() && !shown.session->deviceName().isEmpty() && !shown.session->connection()->busy(); }));
		auto& provider = *shown.session->provider();
		CHECK(provider.addWatchPaths({QStringLiteral("room/Temperature"), QStringLiteral("room/Limit")}).value(QStringLiteral("added")).toInt() == 2);
		provider.setWatchPushAllowed(false);
		provider.setWatchIntervalMs(50);
		provider.startWatch();
		CHECK(await([&] { return provider.watchPace().value(QStringLiteral("cycles")).toInt() > 3; }));
		// One that is lost is asked for again: the connection stands, and whoever points at its state is told.
		const auto lost = [&] { return shown.item("connectionState")->property("lost").toString(); };
		if (loses) {
			CHECK(lost().isEmpty());
			cable.once = true;
			const auto cycles = [&] { return provider.watchPace().value(QStringLiteral("cycles")).toInt(); };
			CHECK(await([&] { return !cable.once; }));
			const auto then = cycles();
			CHECK(await([&] { return cycles() > then + 3; }) && shown.session->connected());
			std::printf("  %s\n", qUtf8Printable(lost()));
			CHECK(lost().contains(QRegularExpression(QStringLiteral("^1 answer was lost on the line and asked for again, at \\d\\d:\\d\\d$"))));
		}
		(loses ? cable.loses : cable.silent) = true;
		QElapsedTimer clock;
		clock.start();
		CHECK(await([&] { return !shown.session->connected(); }, 40000));
		const auto took = clock.elapsed();
		checks::calm(shown.window);
		std::printf("  after %lld ms: \"%s\"\n", static_cast<long long>(took), qUtf8Printable(shown.text("connectionProblem")));
		CHECK(took < 15000);
		CHECK(shown.text("connectionProblem").startsWith(loses ? QStringLiteral("The line on COM6 loses answers: ") : QStringLiteral("The device on COM6 stopped answering. ")));
		for (const int width : {280, 420, 900}) {
			shown.window->resize(width, 300);
			checks::calm(shown.window);
			const auto* line = shown.item("connectionProblem");
			CHECK(line && !line->property("truncated").toBool() && line->mapToScene(QPointF(line->width(), 0)).x() <= width + 0.5);
		}
		// It stands in the log and among the problems too.
		CHECK(shown.session->log()->problems()->rowCount() > 0);
	}
	QSettings().clear();
}

// The last devices there were, by their names: eight, one row for each, with where and when. A row fills
// the fields and connects nothing; and "host:port" fills both.
void lastOnes()
{
	QSettings().clear();
	Device kitchen("Kitchen", 0, "L-1"), hall("Hall", 0, "L-2"), silent("", 0, nullptr);
	const auto bar = QStringLiteral("TelemetryConnectionBar { objectName: \"bar\"; session: dev; category: \"Last\"; Layout.fillWidth: true }");
	const auto place = [](const Device& device) { return QStringLiteral("127.0.0.1:%1").arg(device.listener.port()); };
	// "Kitchen, 127.0.0.1:5577, HH:MM"
	const auto rows = [](const Shown& shown) {
		QStringList out;
		const auto all = shown.item("connectionAddress")->property("choices").value<QJSValue>().toVariant().toList();
		for (const auto& each : all) {
			const auto row = each.toMap();
			auto detail = row.value(QStringLiteral("detail")).toString();
			detail.replace(QRegularExpression(QStringLiteral("\\b\\d\\d:\\d\\d$")), QStringLiteral("HH:MM"));
			out << row.value(QStringLiteral("title")).toString() + QStringLiteral(", ") + detail;
		}
		return out;
	};
	const auto visit = [&](Shown& shown, const Device& device) {
		shown.type("connectionPort", QString::number(device.listener.port()));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected() && shown.session->connection()->identityState() != qt::ConnectionSession::IdentityState::Reading; }));
		shown.close();
		checks::calm(shown.window);
	};
	const auto is = [&](const Shown& shown, const QStringList& wanted) {
		const auto now = rows(shown);
		if (now != wanted)
			std::printf("  the list: %s\n", qPrintable(now.join(QStringLiteral(" | "))));
		return now == wanted;
	};
	{
		Shown shown(bar);
		// Nothing to choose from yet, and no arrow for it.
		CHECK(!shown.item("connectionAddressChoices") && !shown.item("connectionAddress")->property("listOffered").toBool());
		visit(shown, kitchen);
		visit(shown, silent);
		visit(shown, hall);
		visit(shown, kitchen);
		CHECK(is(shown, {QStringLiteral("Kitchen L-1, %1, HH:MM").arg(place(kitchen)), QStringLiteral("Hall L-2, %1, HH:MM").arg(place(hall)),
		                 QStringLiteral("%1, HH:MM").arg(place(silent))}));
	}
	{
		// At the next start, too. A row fills the fields, from the keyboard as with the mouse, and Enter connects.
		Shown shown(bar);
		auto* address = shown.item("connectionAddress");
		CHECK(rows(shown).size() == 3 && shown.item("connectionAddressChoices"));
		address->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(shown.window, Qt::Key_Down);
		CHECK(await([&] { return address->property("listOpen").toBool(); }));
		// It opens at the one that stands in the fields.
		auto* list = shown.item("connectionAddressRows");
		CHECK(list && list->property("currentIndex").toInt() == 0);
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			CHECK(shown.window->grabWindow().save(shots + QStringLiteral("/last-devices.png")));
		QTest::keyClick(shown.window, Qt::Key_Down);
		QTest::keyClick(shown.window, Qt::Key_Return);
		checks::calm(shown.window);
		CHECK(shown.text("connectionAddress") == QStringLiteral("127.0.0.1") && shown.text("connectionPort") == QString::number(hall.listener.port()));
		CHECK(shown.session->port() == int(hall.listener.port()));
		QTest::qWait(100);
		CHECK(!shown.session->connecting() && !shown.session->connected() && !address->property("listOpen").toBool());
		QTest::keyClick(shown.window, Qt::Key_Return);
		CHECK(await([&] { return shown.session->connected() && shown.session->deviceName() == QStringLiteral("Hall"); }));
		shown.close();
	}
	{
		// The kitchen's has moved, and another one stands where the hall's was: a row for each that is.
		const auto at = quint16(hall.listener.port());
		hall.listener.close();
		Device moved("Kitchen", 0, "L-1"), other("Cellar", at, "L-3");
		Shown shown(bar);
		visit(shown, moved);
		visit(shown, other);
		CHECK(is(shown, {QStringLiteral("Cellar L-3, %1, HH:MM").arg(place(other)), QStringLiteral("Kitchen L-1, %1, HH:MM").arg(place(moved)),
		                 QStringLiteral("%1, HH:MM").arg(place(silent))}));
	}
	{
		// Eight; the oldest leaves.
		QJsonArray many;
		for (int at = 0; at < 8; ++at)
			many.append(QJsonObject{{QStringLiteral("host"), QStringLiteral("10.0.0.%1").arg(at)}, {QStringLiteral("port"), 5577}, {QStringLiteral("id"), QString{}},
			                        {QStringLiteral("name"), QStringLiteral("Pump %1").arg(at)}, {QStringLiteral("at"), double(QDateTime::currentMSecsSinceEpoch() - 86400000LL * (at + 1))}});
		QSettings().setValue(QStringLiteral("Last/devices"), QString::fromUtf8(QJsonDocument(many).toJson(QJsonDocument::Compact)));
		Shown shown(bar);
		CHECK(rows(shown).size() == 8 && rows(shown).front() == QStringLiteral("Pump 0, 10.0.0.0:5577, yesterday"));
		visit(shown, kitchen);
		CHECK(rows(shown).size() == 8 && rows(shown).back().startsWith(QStringLiteral("Pump 6, ")) && !rows(shown).back().contains(QStringLiteral("yesterday")));
	}
	{
		// What is no list is none.
		QSettings().setValue(QStringLiteral("Last/devices"), QStringLiteral("[{\"host\": 5}, null, \"x\""));
		Shown shown(bar);
		CHECK(rows(shown).isEmpty());
		visit(shown, kitchen);
		CHECK(rows(shown).size() == 1);
	}
	{
		// `category: ""` keeps none.
		Shown shown(plain);
		visit(shown, kitchen);
		CHECK(rows(shown).isEmpty() && !shown.item("connectionAddressChoices"));
	}
	Shown shown(plain);
	const auto fields = [&] { return shown.text("connectionAddress") + QStringLiteral(" ") + shown.text("connectionPort"); };
	// Typed, it is whole once the field is left; Enter connects to it.
	shown.type("connectionAddress", place(kitchen));
	CHECK(shown.text("connectionAddress") == place(kitchen));
	QTest::keyClick(shown.window, Qt::Key_Return);
	CHECK(await([&] { return shown.session->connected(); }));
	CHECK(fields() == QStringLiteral("127.0.0.1 %1").arg(kitchen.listener.port()));
	shown.close();
	struct {
		const char *text, *fields;
		int port;
	} const texts[]{{"10.1.2.3:88", "10.1.2.3 88", 88},  {"[fe80::1]:88", "fe80::1 88", 88},   {"fe80::88", "fe80::88 77", 77},
	                {"pump:99999", "pump:99999 77", 77}, {"pump:", "pump: 77", 77},            {"pump", "pump 77", 77}};
	for (const auto& [text, wanted, port] : texts)
		for (const bool pasted : {true, false}) {
			shown.session->setHost(QString{});
			shown.session->setPort(77);
			shown.click("connectionAddress");
			if (pasted) {
				QGuiApplication::clipboard()->setText(QLatin1String(text));
				QTest::keySequence(shown.window, QKeySequence::Paste);
			} else {
				shown.type("connectionAddress", QLatin1String(text));
				QTest::keyClick(shown.window, Qt::Key_Tab);
			}
			checks::calm(shown.window);
			if (fields() != QLatin1String(wanted) || shown.session->port() != port) {
				std::printf("  %s, %s: \"%s\"\n", text, pasted ? "pasted" : "typed", qPrintable(fields()));
				CHECK(!"both fields");
			}
		}
}

// A slow connection says how much of the description has come, once it has taken a second.
void slow()
{
	// It gives its description in small pieces.
	tcp::DeviceServer<model, {.rxBytes = 512, .txBytes = 512, .partOfModel = true}> server;
	qt::DeviceListener listener{server};
	CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen(0));
	QTcpServer between;
	QTcpSocket behind;
	QPointer<QTcpSocket> before;
	QByteArray waiting;
	QTimer drops;
	CHECK(between.listen(QHostAddress::LocalHost));
	QObject::connect(&between, &QTcpServer::newConnection, &between, [&] {
		before = between.nextPendingConnection();
		behind.connectToHost(QHostAddress(QHostAddress::LocalHost), quint16(listener.port()));
		QObject::connect(before, &QTcpSocket::readyRead, &behind, [&] { behind.write(before->readAll()); });
	});
	QObject::connect(&behind, &QTcpSocket::readyRead, &between, [&] { waiting += behind.readAll(); });
	QObject::connect(&drops, &QTimer::timeout, &between, [&] {
		if (before && !waiting.isEmpty()) {
			before->write(waiting.first(std::min<qsizetype>(20, waiting.size())));
			waiting.remove(0, 20);
		}
	});
	drops.start(50);
	Shown shown(plain);
	shown.type("connectionPort", QString::number(between.serverPort()));
	Heard state(shown.item("connectionState"));
	shown.click("connectionButton");
	CHECK(await([&] { return shown.session->connected(); }, 60000));
	std::printf("  the bar says: %s\n", qPrintable(state.words.join(QStringLiteral(" | "))));
	CHECK(state.words.size() > 3 && state.words.front() == QStringLiteral("Connecting…"));
	int last = -1, onTheWay = 0;
	for (const auto& each : std::as_const(state.words))
		if (const auto part = QRegularExpression(QStringLiteral("^Connecting… (\\d+) %$")).match(each); part.hasMatch()) {
			CHECK(part.captured(1).toInt() > last && part.captured(1).toInt() <= 100);
			last = part.captured(1).toInt();
			onTheWay += last > 0 && last < 100;
		}
	CHECK(onTheWay > 0 && state.words.back() == QStringLiteral("Connected, no name"));
	drops.setInterval(0);
	shown.close();
}

// The bar comes with a page, once the session has its device over the network: the port that a person chose at an earlier
// start is in the field all the same when the serial port is taken as the way, and is not written over.
void latePage()
{
	Device device;
	Uart::behind = device.listener.port();
	Uart::there = {QStringLiteral("COM6"), QStringLiteral("COM7")};
	Uart::said = {QStringLiteral("STLink"), QString{}};
	UsbUart::likely = QStringLiteral("COM6");
	QSettings().clear();
	const auto bar = QStringLiteral("TelemetryConnectionBar { objectName: \"bar\"; session: dev; links: [dev.uart]; Layout.fillWidth: true }");
	const auto ofSession = QStringLiteral("readonly property UsbUart uart: UsbUart { objectName: \"uart\" }\nport: %1").arg(device.listener.port());
	const auto kept = [](const char* key) { return QSettings().value(QStringLiteral("Connection/") + QLatin1String(key), QStringLiteral("(nothing)")).toString(); };
	const auto way = [](const Shown& shown, Qt::Key key) {
		shown.item("connectionWay")->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(shown.window, key);
		checks::calm(shown.window);
	};
	{
		Shown shown(bar, ofSession);
		way(shown, Qt::Key_Down);
		shown.type("connectionSerialPort", QStringLiteral("COM7"));
		shown.type("connectionBaudRate", QStringLiteral("9600"));
		QTest::keyClick(shown.window, Qt::Key_Tab);
		way(shown, Qt::Key_Up);
		CHECK(kept("serialPort1") == QStringLiteral("COM7") && kept("way") == QStringLiteral("0"));
	}
	{
		Shown shown(QStringLiteral("Loader { objectName: \"page\"; active: false; Layout.fillWidth: true; sourceComponent: %1 }").arg(bar), ofSession);
		CHECK(shown.session->open() && await([&] { return shown.session->connected(); }));
		shown.root->findChild<QObject*>(QStringLiteral("page"))->setProperty("active", true);
		checks::calm(shown.window);
		// Nothing of the connection is another for it.
		CHECK(shown.session->connected() && !shown.session->link());
		shown.close();
		checks::calm(shown.window);
		way(shown, Qt::Key_Down);
		QTest::qWait(200);
		CHECK(said(shown.item("connectionSerialPort")) == QStringLiteral("COM7") && said(shown.item("connectionBaudRate")) == QStringLiteral("9600"));
		CHECK(kept("serialPort1") == QStringLiteral("COM7") && kept("baudRate1") == QStringLiteral("9600"));
	}
	{
		// Over that very link: its port is the one of the connection, and stays in the field.
		Shown shown(QStringLiteral("Loader { objectName: \"page\"; active: false; Layout.fillWidth: true; sourceComponent: %1 }").arg(bar), ofSession + QStringLiteral("; link: uart"));
		shown.root->findChild<UsbUart*>(QStringLiteral("uart"))->setPortName(QStringLiteral("COM6"));
		CHECK(shown.session->open() && await([&] { return shown.session->connected(); }));
		shown.root->findChild<QObject*>(QStringLiteral("page"))->setProperty("active", true);
		checks::calm(shown.window);
		CHECK(said(shown.item("connectionSerialPort")) == QStringLiteral("COM6"));
		shown.close();
	}
	UsbUart::likely.clear();
}

// Two devices under one name of the settings: the log says it, and why.
void shared()
{
	QStringList said;
	static QStringList* heard;
	heard = &said;
	const auto before = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		if (type == QtWarningMsg)
			*heard << text;
	});
	const auto two = [](const char* first, const char* second) {
		return QStringLiteral("TelemetrySession { id: hall }\nTelemetryConnectionBar { session: dev; %1 }\nTelemetryConnectionBar { session: hall; %2 }\n")
		    .arg(QLatin1String(first), QLatin1String(second));
	};
	{
		Shown shown(two("", ""));
	}
	const auto together = said;
	said.clear();
	{
		Shown shown(two("category: \"Kitchen\"", "category: \"Hall\""));
	}
	const auto apart = said;
	said.clear();
	{
		// Two bars of one session, as on two pages, are one choice.
		Shown shown(QStringLiteral("TelemetryConnectionBar { session: dev }\nTelemetryConnectionBar { session: dev }"));
	}
	const auto one = said;
	said.clear();
	// A program that never said its name has no settings to keep it in.
	const auto name = QCoreApplication::organizationName();
	QCoreApplication::setOrganizationName({});
	{
		Shown shown(QStringLiteral("TelemetryConnectionBar { session: dev }"));
	}
	QCoreApplication::setOrganizationName(name);
	const auto nameless = said;
	qInstallMessageHandler(before);
	for (const auto& line : together + apart + one + nameless)
		std::printf("  %s\n", qPrintable(line));
	CHECK(together.size() == 1 && together[0].contains(QStringLiteral("\"Connection\"")) && together[0].contains(QStringLiteral("category")));
	CHECK(apart.isEmpty() && one.isEmpty());
	CHECK(nameless.size() == 1 && nameless[0].contains(QStringLiteral("setOrganizationName")));
}

// Every word whole and nothing over anything else, from a phone's width to a wall's.
void widths()
{
	Device device("Thermostat"), nameless("");
	// A board whose name is its firmware's: with its sign the words are as long as they get as a rule.
	auto pump = std::make_unique<Device>("NUCLEO-H7S3L8", 0, "1D003F001251333239353333");
	Uart::there = {QStringLiteral("COM16")};
	Uart::said = {QStringLiteral("STMicroelectronics STLink Virtual COM Port")};
	const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS");
	const auto extras = QStringLiteral(
	    "TelemetryConnectionBar { objectName: \"bar\"; session: dev; category: \"\"; Layout.fillWidth: true; links: [Uart { portName: \"COM16\"; baudRate: 2000000 }]\n"
	    "  Button { objectName: \"own\"; text: \"Settings\" }\n  Button { text: \"About\" } }\n"
	    "TelemetryField { session: dev; path: \"room/Humidity\" }\n");
	static constexpr std::array<const char*, 11> parts{"connectionWay", "connectionAddress", "connectionPort", "connectionSerialPort",
	                                                   "connectionBaudRate", "connectionLink", "connectionButton", "connectionState",
	                                                   "connectionExtras", "connectionMissing", "connectionProblem"};
	unsigned looked = 0;
	const auto look = [&](Shown& shown, const char* state) {
		for (const int width : {280, 300, 340, 400, 460, 520, 580, 640, 720, 800, 960, 1200, 1600}) {
			shown.window->resize(width, 300);
			CHECK(await([&] { return shown.window->width() == width; }));
			checks::calm(shown.window);
			const auto fail = [&](const char* what, const char* part) {
				std::printf("  %s, %d px: %s: %s\n", state, width, part, what);
				if (!shots.isEmpty())
					(void)shown.window->grabWindow().save(shots + QStringLiteral("/bar-failed.png"));
				CHECK(!"the bar fits");
			};
			std::vector<std::pair<const char*, QRectF>> places;
			for (const auto* part : parts) {
				auto* item = shown.item(part);
				if (!item || item->width() <= 0)
					continue;
				const QRectF place(item->mapToScene(QPointF{}), QSizeF(item->width(), item->height()));
				if (place.left() < 0 || place.right() > width + 0.5)
					fail("past the window", part);
				for (const auto& [other, taken] : places)
					if (taken.adjusted(0.5, 0.5, -0.5, -0.5).intersects(place))
						fail("over another part", part);
				places.emplace_back(part, place);
				if (item->property("truncated").toBool())
					fail("cut", part);
				// A combo's or a field's text: as wide as what holds it.
				auto* field = item->property("contentItem").value<QQuickItem*>();
				auto* text = field && field->property("contentWidth").isValid() ? field : item;
				if (const auto wide = text->property("contentWidth"); wide.isValid() && item->property("wrapMode").toInt() == 0 &&
				    wide.toDouble() > text->width() - text->property("leftPadding").toDouble() - text->property("rightPadding").toDouble() + 0.5)
					fail(qPrintable(QStringLiteral("cut: %1 of %2 px").arg(text->width()).arg(wide.toDouble())), part);
			}
			// The rest of the window stands under the bar, whatever it became.
			if (shown.item("below")->mapToScene(QPointF{}).y() < shown.item("bar")->mapToScene(QPointF(0, shown.item("bar")->height())).y())
				fail("the bar is higher than it says", "below");
			++looked;
			if (!shots.isEmpty())
				CHECK(shown.window->grabWindow().save(shots + QStringLiteral("/bar-%1-%2.png").arg(QLatin1String(state)).arg(width, 4, 10, QLatin1Char('0'))));
		}
	};
	{
		Shown shown(plain);
		look(shown, "network");
	}
	{
		// The longest address, beside the arrow of the last devices.
		QSettings().setValue(QStringLiteral("Widths/devices"), QStringLiteral(R"([{"host":"192.168.100.100","port":55770,"id":"","name":"Thermostat","at":0}])"));
		Shown shown(QStringLiteral("TelemetryConnectionBar { objectName: \"bar\"; session: dev; category: \"Widths\"; Layout.fillWidth: true }"),
		            QStringLiteral("host: \"192.168.100.100\"; port: 55770"));
		CHECK(shown.item("connectionAddressChoices"));
		look(shown, "last");
	}
	{
		Shown shown(extras);
		look(shown, "ways");
		auto* way = shown.item("connectionWay");
		way->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(shown.window, Qt::Key_Down);
		CHECK(shown.item("connectionSerialPort"));
		look(shown, "serial");
		QTest::keyClick(shown.window, Qt::Key_Up);
		shown.session->setPort(int(device.listener.port()));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected() && shown.item("connectionMissing"); }));
		look(shown, "connected");
		shown.close();
		shown.session->setPort(int(nameless.listener.port()));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected() && shown.item("connectionMissing") && shown.text("connectionState").contains(QStringLiteral("no name")); }));
		look(shown, "nameless");
		shown.close();
		shown.session->setPort(nobody());
		shown.click("connectionButton");
		CHECK(await([&] { return shown.item("connectionProblem") != nullptr; }, 30000));
		look(shown, "problem");
	}
	{
		// One that went: which one and where, whole beside Stop looking or on a line of its own.
		Shown shown(extras, QStringLiteral("reconnect: TelemetrySession.Always; port: %1").arg(pump->listener.port()));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected() && !shown.session->deviceName().isEmpty(); }));
		pump.reset();
		CHECK(await([&] { return shown.text("connectionState").startsWith(QStringLiteral("Looking for NUCLEO-H7S3L8 1D003F0012\u20263333 on 127.0.0.1:")); }) && shown.text("connectionButton") == QStringLiteral("Stop looking"));
		look(shown, "went");
		shown.click("connectionButton");
	}
	std::printf("  %u pictures of the bar\n", looked);
	CHECK(looked == 104);
}
// The same where a person has set larger letters for the whole system.
void widthsLarge()
{
	auto font = QGuiApplication::font();
	font.setPointSizeF(13);
	QGuiApplication::setFont(font);
	widths();
}

// The colours of a window that is not TelemetryWindow, and a link the program has by itself.
void elsewhere()
{
	Device device;
	Uart::behind = device.listener.port();
	Shown shown(plain, QStringLiteral("link: Uart { portName: \"COM6\" }"));
	CHECK(shown.text("connectionLink") == QStringLiteral("COM6 at 115200 baud") && !shown.item("connectionAddress") && !shown.item("connectionWay"));
	shown.click("connectionButton");
	CHECK(await([&] { return shown.session->connected(); }) && shown.session->link());
	shown.close();
}

// A device that has only a serial port: the network is not offered, whatever was chosen before or the program does.
void serialOnly()
{
	QSettings().clear();
	Device device;
	Uart::there = {QStringLiteral("COM6"), QStringLiteral("COM7")};
	Uart::said = {QString{}, QString{}};
	Uart::behind = device.listener.port();
	const auto bar = [](const char* more, const char* links = "[dev.uart]") {
		return QStringLiteral("TelemetryConnectionBar { objectName: \"bar\"; session: dev; %1 Layout.fillWidth: true; links: %2 }").arg(QLatin1String(more), QLatin1String(links));
	};
	const auto uart = QStringLiteral("readonly property Uart uart: Uart { portName: \"COM7\"; baudRate: 57600 }");
	{
		// The network was chosen once, while it was offered.
		Shown shown(bar(""), uart);
		auto* way = shown.item("connectionWay");
		CHECK(way && way->property("displayText") == QStringLiteral("Network"));
		shown.type("connectionPort", QString::number(device.listener.port()));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected(); }) && !shown.session->link());
		shown.close();
	}
	for (const auto& session : {uart, uart + QStringLiteral("\nlink: uart")}) {
		Shown shown(bar("network: false;"), session);
		CHECK(!shown.item("connectionWay") && !shown.item("connectionAddress") && !shown.item("connectionPort"));
		CHECK(said(shown.item("connectionSerialPort")) == QStringLiteral("COM7") &&
		      said(shown.item("connectionBaudRate")) == QStringLiteral("57600"));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected(); }) && shown.session->link());
		shown.close();
		// The program takes the link away: the bar still has no network, and Connect goes to the port again.
		shown.session->setLink(nullptr);
		checks::calm(shown.window);
		CHECK(!shown.item("connectionAddress") && shown.item("connectionSerialPort"));
		shown.click("connectionButton");
		CHECK(await([&] { return shown.session->connected(); }) && shown.session->link());
		shown.close();
	}
	{
		// Two ports are two ways; and the network offered again while the window stands.
		Shown shown(bar("network: false; category: \"\";", "[dev.uart, dev.other]"), uart + QStringLiteral("\nreadonly property Uart other: Uart { portName: \"COM6\" }"));
		auto* way = shown.item("connectionWay");
		CHECK(way && way->property("count") == 2 && way->property("currentIndex") == 0);
		way->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(shown.window, Qt::Key_Down);
		checks::calm(shown.window);
		CHECK(said(shown.item("connectionSerialPort")) == QStringLiteral("COM6") && way->property("currentIndex") == 1);
		shown.item("bar")->setProperty("network", true);
		checks::calm(shown.window);
		CHECK(way->property("count") == 3 && way->property("currentIndex") == 2 && way->property("displayText") == QStringLiteral("Serial port"));
	}
	{
		// Without a link there is the network, whatever it says.
		Shown shown(bar("network: false; category: \"\";", "[]"));
		CHECK(shown.item("connectionAddress") && !shown.item("connectionWay"));
	}
	QSettings().clear();
}

// The window Qt Creator's wizard makes is a plain one, in the desktop's colours: every
// panel is as readable there as in TelemetryWindow.
void plainWindow()
{
	Device device;
	int unread = 0;
	const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS");
	for (const auto& [name, panel] : std::initializer_list<std::pair<const char*, const char*>>{
	         {"plot", "TelemetryPlot { session: dev; paths: [\"room/Temperature\", \"room/Limit\"] }"},
	         {"empty-plot", "TelemetryPlot { session: dev }"},
	         {"array", "TelemetryArrayPlot { array: TelemetryArray { session: dev; path: \"room/Samples\" } }"},
	         {"tree", "EndpointTreePanel { provider: dev.provider }"},
	         {"details", "EndpointPanel { provider: dev.provider }"},
	         {"watchlist", "WatchlistPanel { provider: dev.provider; collapsible: false }"},
	         {"batch", "BatchPanel { provider: dev.provider }"},
	         {"bar", "TelemetryConnectionBar { session: dev; category: \"\" }"}}) {
		QQmlApplicationEngine engine;
		QQmlComponent component(&engine);
		component.setData(QStringLiteral(R"(
import QtQuick
import QtQuick.Controls
import Telemetry
ApplicationWindow {
    width: 760; height: 420; visible: true
    // A light desktop's.
    palette { window: "#f0f0f0"; windowText: "#000000"; base: "#ffffff"; text: "#000000"; button: "#f0f0f0"; buttonText: "#000000"
              highlight: "#0078d7"; highlightedText: "#ffffff"; mid: "#a0a0a0"; dark: "#a0a0a0"; light: "#ffffff"; midlight: "#e3e3e3" }
    TelemetrySession { id: dev; objectName: "session"; port: %1; autoConnect: true; allowChanges: true; watchPaths: ["room"] }
    Rectangle { anchors.fill: parent; color: Theme.surfaceWindow }
    Item { objectName: "place"; anchors.fill: parent; Component.onCompleted: children[0].anchors.fill = this; %2 }
}
)").arg(device.listener.port()).arg(QLatin1String(panel)).toUtf8(), QUrl(QStringLiteral("qrc:/PlainWindow.qml")));
		std::unique_ptr<QObject> root(component.create());
		if (!root)
			std::printf("%s\n", qPrintable(component.errorString()));
		auto* window = qobject_cast<QQuickWindow*>(root.get());
		auto* session = root->findChild<ux::TelemetrySession*>(QStringLiteral("session"));
		CHECK(window && session && await([&] { return session->connected(); }));
		// Something to show in each: a value in Details, a line in the Batch.
		auto& provider = *session->provider();
		CHECK(await([&] { return checks::endpoint(provider.endpoints(), QStringLiteral("room/Limit")).isValid(); }));
		CHECK(provider.selectEndpoint(checks::endpoint(provider.endpoints(), QStringLiteral("room/Limit"))));
		CHECK(await([&] { return provider.addBatchPaths({QStringLiteral("room/Limit")}).value(QStringLiteral("added")).toInt() == 1; }));
		QTest::qWait(500);
		checks::calm(window);
		const auto found = plain_contrast::settled(window, visual(window->contentItem(), "place"));
		if (!shots.isEmpty())
			(void)window->grabWindow().save(shots + QStringLiteral("/plain-%1.png").arg(QLatin1String(name)));
		std::printf("  %s: %d texts\n", name, found.looked);
		for (const auto& each : found.unreadable)
			std::printf("    %s\n", qPrintable(each));
		CHECK(found.looked > 0);
		unread += int(found.unreadable.size());
		session->close();
		CHECK(await([&] { return !session->connected(); }));
	}
	CHECK(unread == 0);
}

// The first window: made, made although it forgot to be visible, and one that says why not.
void first()
{
	const auto show = [](QQmlApplicationEngine& engine, const char* type) {
		return ux::showWindow(engine, QStringLiteral("ProgramCheck"), QString::fromLatin1(type));
	};
	{
		QQmlApplicationEngine engine;
		CHECK(show(engine, "Good") && engine.rootObjects().size() == 1);
		CHECK(qobject_cast<QQuickWindow*>(engine.rootObjects()[0])->isVisible());
	}
	{
		QQmlApplicationEngine engine;
		CHECK(show(engine, "Unseen") && qobject_cast<QQuickWindow*>(engine.rootObjects()[0])->isVisible());
	}
	// What the log says of each is wanted here, and no warning of the check's.
	QStringList said;
	static QStringList* heard;
	heard = &said;
	const auto before = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& text) { *heard << text; });
	struct Case {
		const char *type, *words;
	};
	std::vector<std::pair<QString, bool>> results;
	for (const auto& [type, words] : std::array<Case, 6>{{{"Wrong", "Wrong.qml, line 6: "},
	                                                      {"Deeper", "Part.qml, line 4: "},
	                                                      {"NoWindow", "Put it into a TelemetryWindow { }"},
	                                                      {"NoModule", "NoModule.qml, line 2: "},
	                                                      {"Later", "Later.qml, line 5: "},
	                                                      {"Nowhere", "Nowhere"}}}) {
		said.clear();
		QQmlApplicationEngine engine;
		const bool there = show(engine, type);
		QQuickWindow* window = nullptr;
		for (auto* each : QGuiApplication::topLevelWindows())
			if (each->isVisible() && each->property("reason").isValid())
				window = qobject_cast<QQuickWindow*>(each);
		const auto reason = window ? window->property("reason").toString() : QString{};
		const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS");
		if (window)
			checks::calm(window);
		if (window && !shots.isEmpty())
			(void)window->grabWindow().save(shots + QStringLiteral("/window-%1.png").arg(QLatin1String(type)));
		const auto log = said.join(QLatin1Char('\n'));
		const auto file = QString::fromLatin1(type) + QStringLiteral(".qml");
		auto* shownReason = window ? visual(window->contentItem(), "reason") : nullptr;
		const bool seen = shownReason && shownReason->width() > 600 && shownReason->property("contentWidth").toDouble() > 100;
		const bool good = there && seen && window->property("heading").toString().contains(file) &&
		                  reason.contains(QLatin1String(words)) && log.contains(QLatin1String(type));
		results.emplace_back(QStringLiteral("%1: %2\n    log: %3").arg(QLatin1String(type), reason, log), good);
	}
	qInstallMessageHandler(before);
	for (const auto& [text, good] : results)
		std::printf("  %s%s\n", good ? "" : "NOT AS WANTED: ", qPrintable(text));
	for (const auto& [text, good] : results)
		CHECK(good);
	// Closed, the program ends as one that failed.
	QTimer::singleShot(0, qApp, [] {
		for (auto* each : QGuiApplication::topLevelWindows())
			each->close();
	});
	QQmlApplicationEngine engine;
	const auto quiet = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString&) {});
	CHECK(show(engine, "Wrong"));
	const auto code = QCoreApplication::exec();
	qInstallMessageHandler(quiet);
	CHECK(code == 1);
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(checks::messages);
	QGuiApplication application(argc, argv);
	// Many windows come and go here; the last one closed would end every event loop after it.
	QGuiApplication::setQuitOnLastWindowClosed(false);
	// Its settings are a file of its own, never this computer's.
	QTemporaryDir folder;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
	QCoreApplication::setOrganizationName(QStringLiteral("Own"));
	QCoreApplication::setApplicationName(QStringLiteral("ProgramCheck"));
	ux::useTelemetryStyle();
	return checks::run("Qml program", application.arguments().value(1),
	                   {{"missing", missing}, {"reason", reason}, {"program", program}, {"network", network}, {"steady", steady}, {"went", went}, {"named", named},
	                    {"serial", serial}, {"typed", typed}, {"offered", offered}, {"kept", kept}, {"field", field}, {"looking", looking}, {"back", back}, {"memory", memory}, {"last-ones", lastOnes}, {"guests", guests}, {"silent-line", silentLine}, {"slow", slow}, {"late-page", latePage}, {"shared", shared}, {"widths", widths}, {"widths-large", widthsLarge}, {"elsewhere", elsewhere}, {"serial-only", serialOnly},
	                    {"plain", plainWindow}, {"first", first}});
}
