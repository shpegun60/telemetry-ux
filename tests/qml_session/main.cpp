// A connection made and owned in QML (S1-B): the example's own window, loaded
// as a program loads it - nothing registered, created or connected from C++ -
// over a device served in this process by the SDK's DeviceListener. The
// connection at start, the panels' work over it, its end and its return, an
// address that names no device, a second set of panels, and the window closed
// while the device is connected. Any QML warning fails the run. MIT.
#include <Telemetry/TelemetryArrayView.hpp>
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <Telemetry/UX/WatchlistModel.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <QtCore/QJsonDocument>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QElapsedTimer>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQml/QJSValue>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <utility>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;

namespace {
unsigned checks = 0, warnings = 0;

void check(bool ok, int line, const char* what)
{
	++checks;
	if (!ok) {
		std::fprintf(stderr, "Qml session check %u failed at line %d: %s\n", checks, line, what);
		std::exit(1);
	}
}
#define CHECK(...) check(bool(__VA_ARGS__), __LINE__, #__VA_ARGS__)

void messages(QtMsgType type, const QMessageLogContext&, const QString& text)
{
	if (type != QtDebugMsg && type != QtInfoMsg)
		++warnings;
	std::fprintf(stderr, "Qt: %s\n", qPrintable(text));
}

bool await(const std::function<bool()>& done, int milliseconds = 10000)
{
	QElapsedTimer deadline;
	deadline.start();
	while (!done() && deadline.elapsed() < milliseconds)
		QTest::qWait(5);
	return done();
}

enum class Mode : std::uint8_t { Idle, Run, Fault };
// Codes past what a double holds exactly, as a device with 64-bit ids has them.
enum class Part : std::uint64_t { None = 0, Odd = 9007199254740993ULL };
// The same, each code with its name.
enum class Ticket : std::uint64_t { None = 0, Odd = 9007199254740993ULL, Last = 18446744073709551615ULL };

struct Config {
	float gain = 1.5F;
	bool enabled = true;
	Mode mode = Mode::Idle;
};
} // namespace

template<>
struct telemetry::reflection::EnumReflection<Ticket> {
	static constexpr auto entries =
	    enumEntries(enumEntry(Ticket::None, "None"), enumEntry(Ticket::Odd, "Odd"), enumEntry(Ticket::Last, "Last"));
};
template<>
struct telemetry::reflection::TypeReflection<Config> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::unit("gain", "V/V"), telemetry::range("gain", 0, 10));
};

namespace {
float voltage = 230.5F;
std::uint64_t serial = 18446744073709551615ULL;
std::array<std::uint16_t, 40> samples{};
Part part = Part::Odd;
Ticket choice = Ticket::None;
Config config{};
// What the device is asked for.
unsigned voltageReads = 0, configWrites = 0;

// Another number at each reading, when asked to: no two readings are one.
bool climbing = false;

float readVoltage() noexcept
{
	++voltageReads;
	if (climbing)
		voltage += 0.25F;
	return voltage;
}

// Told when the device has taken one, before it answers.
std::function<void()> configWritten;

telemetry::WriteResult setConfig(const Config& value) noexcept
{
	++configWrites;
	// It takes no gain of 7, for a reason it does not declare.
	if (value.gain == 7.0F)
		return telemetry::WriteResult::InvalidValue;
	config = value;
	if (configWritten)
		configWritten();
	return telemetry::WriteResult::Applied;
}

// Told at each reading of it, in the middle of the device's work.
std::function<void()> configRead;

Config getConfig() noexcept
{
	if (configRead)
		configRead();
	return config;
}

// An enum that is a Field by itself, to write.
Ticket getChoice() noexcept { return choice; }
telemetry::WriteResult setChoice(Ticket value) noexcept
{
	choice = value;
	return telemetry::WriteResult::Applied;
}

telemetry::CommandResult reset() noexcept
{
	return telemetry::CommandResult::Executed;
}

// What can be called. The device that goes in the middle of a Command: its
// answer is never sent, though the Command ran.
struct Start {
	float rate = 0;
	Mode mode = Mode::Idle;
	std::uint8_t times = 0;
};
struct Sum {
	float value = 0, factor = 0;
};
struct Answer {
	float result = 0;
	Mode mode = Mode::Idle;
	std::uint64_t serial = 0;
};
} // namespace

// The Scale Service's units (DE-2), as the emulator's declares them.
template<>
struct telemetry::reflection::TypeReflection<Sum> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::unit("value", "V"), telemetry::unit("factor", "V/V"));
};
template<>
struct telemetry::reflection::TypeReflection<Answer> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::unit("result", "V"), telemetry::range("result", 0, 1000000));
};

namespace {
Start started{};
unsigned starts = 0, vanished = 0;
std::function<void()> vanish;

telemetry::CommandResult start(const Start& request) noexcept
{
	if (request.times == 0)
		return telemetry::CommandResult::InvalidValue;
	started = request;
	++starts;
	return request.mode == Mode::Idle ? telemetry::CommandResult::Accepted : telemetry::CommandResult::Executed;
}

telemetry::CommandResult go() noexcept
{
	++vanished;
	if (vanish)
		vanish();
	return telemetry::CommandResult::Executed;
}

Answer scale(const Sum& request) noexcept
{
	return {request.value * request.factor, Mode::Run, 9007199254740993ULL};
}

struct One {
	std::uint32_t value = 0;
};

One twice(const One& request) noexcept
{
	return {request.value * 2};
}

// A scope: four thousand samples and one of them far out, and a spectrum. Each
// reading is a frame of its own, the getter's whole work.
using Samples = std::array<float, 4000>;
using Spectrum = std::array<std::uint16_t, 64>;
unsigned frames = 0, scopeReads = 0;
float spike = 9;

Samples readScope() noexcept
{
	Samples out;
	++scopeReads;
	for (std::size_t at = 0; at < out.size(); ++at)
		out[at] = 3 * std::sin(float(at) * 6.2831853F / 1000);
	out[1234] = spike;
	out[0] = float(++frames);
	return out;
}

// One larger than the Watchlist reads at once (64 KiB): its values are not watched.
using Huge = std::array<float, 20000>;
Huge readHuge() noexcept { return {}; }

// Two more of the same length that nothing else reads: the readings of each are
// counted by itself, and two begun together stay in step.
Samples readFirst() noexcept { Samples out{}; out.fill(1); return out; }
Samples readSecond() noexcept { Samples out{}; out.fill(2); return out; }

Spectrum readSpectrum() noexcept
{
	Spectrum out;
	for (std::size_t at = 0; at < out.size(); ++at)
		out[at] = std::uint16_t(1000 / (at + 1));
	out[10] = 800;
	return out;
}

constexpr telemetry::Model model{
    telemetry::group("scope", telemetry::field<&readScope>("Samples").unit("V"), telemetry::field<&readSpectrum>("Spectrum").unit("mV"),
                     telemetry::field<&readFirst>("First"), telemetry::field<&readSecond>("Second"),
                     telemetry::field<&readHuge>("Huge")),
    telemetry::group("control", telemetry::command<&start>("Start"), telemetry::command<&go>("Go"),
                     telemetry::service<&scale>("Scale"), telemetry::service<&twice>("Twice")),
    telemetry::group("measure", telemetry::field<&readVoltage>("Voltage").unit("V").range(0, 300),
                     telemetry::field("Serial", serial), telemetry::field("Samples", samples), telemetry::field("Part", part),
                     telemetry::field<&getChoice, &setChoice>("Choice")),
    telemetry::group("device", telemetry::field<&getConfig, &setConfig>("Config"), telemetry::command<&reset>("Reset"))};

// The device: what a firmware serves, on a port of this computer's.
template<std::size_t TxBytes = 32768>
struct DeviceOf {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = TxBytes, .files = 1, .pushFields = 32, .partOfModel = true}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};

	explicit DeviceOf(quint16 port = 0)
	{
		CHECK(identity.set("QML-0001", "Bench", "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen(port));
	}
};

using Device = DeviceOf<>;

// The window's item of that name, through the visual tree.
QQuickItem* named(QQuickItem* root, const QString& name)
{
	if (!root || root->objectName() == name)
		return root;
	for (auto* child : root->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}

QModelIndex endpoint(QAbstractItemModel* model, const QString& path, const QModelIndex& parent = {})
{
	for (int row = 0; row < model->rowCount(parent); ++row) {
		const auto index = model->index(row, 0, parent);
		if (index.data(ux::EndpointModel::IsEndpointRole).toBool() &&
		    index.data(ux::EndpointModel::PathRole).toString() == path)
			return index;
		if (const auto below = endpoint(model, path, index); below.isValid())
			return below;
	}
	return {};
}

// A row's status as the Watchlist shows it.
QString watchStatus(ux::DynamicConfiguratorProvider& provider, const QString& path)
{
	auto* model = provider.watchlist();
	for (int row = 0; model && row < model->rowCount(); ++row) {
		const auto index = model->index(row, 0);
		if (index.data(ux::WatchlistModel::NameRole).toString() == path)
			return index.data(ux::WatchlistModel::StatusRole).toString();
	}
	return QStringLiteral("no row");
}

QString watched(ux::DynamicConfiguratorProvider& provider, const QString& path)
{
	auto* model = provider.watchlist();
	for (int row = 0; model && row < model->rowCount(); ++row) {
		const auto index = model->index(row, 0);
		if (index.data(ux::WatchlistModel::NameRole).toString() == path)
			return index.data(model->roleNames().key("text", -1)).toString();
	}
	return {};
}

void window()
{
	Device device;
	auto engine = std::make_unique<QQmlApplicationEngine>();
	engine->setInitialProperties({{QStringLiteral("port"), int(device.listener.port())}});
	engine->loadFromModule("QmlSession", "Main");
	CHECK(engine->rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine->rootObjects().first());
	CHECK(window);
	auto* session = window->findChild<ux::TelemetrySession*>(QStringLiteral("session"));
	CHECK(session && session->autoConnect() && session->port() == int(device.listener.port()));
	// Connected at start, by the port given before the component was complete.
	CHECK(await([&] { return session->connected(); }));
	CHECK(!session->connecting() && session->problem().isEmpty() && device.listener.connected());
	CHECK(!session->open());
	CHECK(await([&] { return session->deviceName() == QStringLiteral("Bench"); }));
	CHECK(window->title() == QStringLiteral("Bench") && session->provider()->deviceName() == QStringLiteral("Bench"));

	// The panels work over it: the tree, a Field read, a value watched, a
	// write once a person allows changes.
	auto& provider = *session->provider();
	CHECK(await([&] { return endpoint(provider.endpoints(), QStringLiteral("device/Config")).isValid(); }));
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("device/Config"))));
	CHECK(provider.refresh() && await([&] { return !provider.busy() && provider.values()->rowCount() > 0; }));
	CHECK(provider.selection() == QStringLiteral("device/Config"));
	for (const auto* panel : {"tree", "details", "watchlist", "plot"}) {
		auto* item = named(window->contentItem(), QLatin1String(panel));
		if (!item || !item->isVisible() || item->width() < 100 || item->height() < 100)
			std::fprintf(stderr, "panel %s: %g x %g\n", panel, item ? item->width() : -1, item ? item->height() : -1);
		CHECK(item && item->isVisible() && item->width() > 100 && item->height() > 100);
	}
	provider.addWatchPaths({QStringLiteral("measure/Voltage")});
	provider.startWatch();
	CHECK(await([&] { return watched(provider, QStringLiteral("measure/Voltage")) == QStringLiteral("230.5"); }));
	voltage = 231.25F;
	CHECK(await([&] { return watched(provider, QStringLiteral("measure/Voltage")) == QStringLiteral("231.25"); }));
	// The live Plot draws the provider's traces: the watched value gets a curve.
	CHECK(provider.watchTraces() && QMetaObject::invokeMethod(provider.watchTraces(), "plot", Q_ARG(QString, QStringLiteral("measure/Voltage"))) &&
	      provider.watchTraces()->property("plotted").toStringList() == QStringList{QStringLiteral("measure/Voltage")});
	CHECK(session->allowChanges() && !provider.allowMutations());
	provider.setAllowMutations(true);
	CHECK(provider.allowMutations());
	// The application takes the permission back, whatever a panel allowed.
	session->setAllowChanges(false);
	CHECK(!session->allowChanges() && !provider.allowMutations());
	session->setAllowChanges(true);

	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
		window->grabWindow().save(shots + QStringLiteral("/qml-session.png"));

	// A second set of panels: its own selection over the same connection.
	auto* second = session->newProvider();
	CHECK(second && second != &provider && second->deviceName() == QStringLiteral("Bench"));
	CHECK(await([&] { return endpoint(second->endpoints(), QStringLiteral("measure/Voltage")).isValid(); }));
	CHECK(second->selectEndpoint(endpoint(second->endpoints(), QStringLiteral("measure/Voltage"))));
	CHECK(second->selection() == QStringLiteral("measure/Voltage") &&
	      provider.selection() == QStringLiteral("device/Config"));

	// Its end and its return, from the window's own button. Another address
	// typed meanwhile moves nothing by itself.
	auto* button = named(window->contentItem(), QStringLiteral("connectButton"));
	const auto press = [&] {
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
		                  button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
	};
	CHECK(button && button->property("text").toString() == QStringLiteral("Disconnect"));
	session->setHost(QStringLiteral("localhost"));
	CHECK(session->connected());
	session->setHost(QStringLiteral("127.0.0.1"));
	press();
	CHECK(await([&] { return !session->connected() && !device.listener.connected(); }));
	CHECK(button->property("text").toString() == QStringLiteral("Connect"));
	press();
	CHECK(await([&] { return session->connected(); }));
	CHECK(await([&] { return endpoint(provider.endpoints(), QStringLiteral("device/Config")).isValid(); }));

	// A close with the watch running, and another address after it: the close
	// leaves the line quiet before it disconnects, so nothing is left to recover
	// (SDK #135 refuses another address until the same peer finishes a recovery).
	const auto closeQuietly = [&] {
		session->close();
		return await([&] { return !session->connected(); }) && !session->connection()->recoveryRequired();
	};
	// An address that names no device: why, in words, and it is forgotten
	// with the next attempt.
	CHECK(closeQuietly());
	session->setPort(0);
	CHECK(!session->open() && session->problem() == QStringLiteral("0 is no port: a port is 1 to 65535."));
	session->setPort(70000);
	CHECK(!session->open() && session->problem().startsWith(QStringLiteral("70000 is no port")));
	session->setHost(QStringLiteral("  "));
	session->setPort(int(device.listener.port()));
	CHECK(!session->open() && session->problem() == QStringLiteral("No device address is given."));
	auto* label = named(window->contentItem(), QStringLiteral("errorLabel"));
	CHECK(label && label->property("text").toString() == session->problem());
	session->setHost(QStringLiteral(" 127.0.0.1 "));
	CHECK(session->open() && await([&] { return session->connected(); }) && session->problem().isEmpty());
	// Nobody answers there.
	CHECK(closeQuietly());
	{
		// A port that was free a moment ago.
		tcp::DeviceServer<model, {.partOfModel = true}> unused;
		qt::DeviceListener none{unused};
		CHECK(none.listen());
		session->setPort(int(none.port()));
	}
	CHECK(session->open() && await([&] { return !session->connecting(); }));
	CHECK(!session->connected() && !session->problem().isEmpty());

	// The window closed with the device connected: the connection goes with it.
	session->setPort(int(device.listener.port()));
	CHECK(session->open() && await([&] { return session->connected(); }));
	provider.startWatch();
	engine.reset();
	CHECK(await([&] { return !device.listener.connected(); }));
}

// A device behind a relay that can stop passing its answers back: a request that
// never comes home.
struct Relay {
	QTcpServer server;
	QTcpSocket* toClient = nullptr;
	QTcpSocket toDevice;
	bool mute = false;
	// Bytes of answers that were not passed back.
	qsizetype swallowed = 0;
	// So many of the next answers come this late.
	int slow = 0, slowMs = 0;

	explicit Relay(quint16 device)
	{
		CHECK(server.listen(QHostAddress::LocalHost));
		QObject::connect(&server, &QTcpServer::newConnection, &server, [this, device] {
			toClient = server.nextPendingConnection();
			toDevice.connectToHost(QHostAddress::LocalHost, device);
			QObject::connect(toClient, &QTcpSocket::readyRead, toClient, [this] { toDevice.write(toClient->readAll()); });
			QObject::connect(&toDevice, &QTcpSocket::readyRead, toClient, [this] {
				const auto bytes = toDevice.readAll();
				if (mute)
					swallowed += bytes.size();
				else if (slow > 0 && slow--)
					QTimer::singleShot(slowMs, toClient, [this, bytes] { toClient->write(bytes); });
				else
					toClient->write(bytes);
			});
		});
	}
	quint16 port() const { return server.serverPort(); }
};

// A close with a watch running does not leave the session to be recovered, and
// lets another address in; repeated, since the request on the wire is a matter of timing.
void quietClose()
{
	voltage = 230.5F;
	Device first, second;
	ux::TelemetrySession session;
	session.setAllowChanges(true);
	auto& provider = *session.provider();
	provider.setWatchIntervalMs(1);
	bool started = false;
	for (int round = 0; round < 12; ++round) {
		auto& device = round % 2 ? second : first;
		session.setPort(int(device.listener.port()));
		CHECK(session.open() && await([&] { return session.connected(); }));
		CHECK(await([&] { return provider.connected(); }));
		if (!std::exchange(started, true))
			CHECK(provider.addWatchPaths({QStringLiteral("measure/Voltage")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
		provider.startWatch();
		CHECK(await([&] { return watched(provider, QStringLiteral("measure/Voltage")) == QStringLiteral("230.5"); }));
		// A poll is on the wire: the close is the one that used to cut it off.
		CHECK(await([&] { return session.connection()->busy(); }));
		session.close();
		// While it waits, another address is refused in words, and is not made.
		if (session.connected()) {
			CHECK(!session.open() && session.problem().contains(QStringLiteral("is closing")));
			CHECK(!session.connecting());
		}
		CHECK(await([&] { return !session.connected(); }));
		CHECK(!session.connection()->recoveryRequired() && session.problem().isEmpty());
		// The other device, at once.
		auto& other = round % 2 ? first : second;
		session.setPort(int(other.listener.port()));
		CHECK(session.open() && await([&] { return session.connected(); }));
		session.close();
		CHECK(await([&] { return !session.connected(); }) && !session.connection()->recoveryRequired());
	}
}

// A close whose request never answers still ends, at its bound, and says what the
// SDK says: the same peer has to finish the recovery.
void closeOnSilence()
{
	voltage = 230.5F;
	Device device;
	Relay relay(device.listener.port());
	ux::TelemetrySession session;
	auto& provider = *session.provider();
	provider.setWatchIntervalMs(1);
	session.setPort(int(relay.port()));
	CHECK(session.open() && await([&] { return session.connected(); }));
	CHECK(provider.addWatchPaths({QStringLiteral("measure/Voltage")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	provider.startWatch();
	CHECK(await([&] { return watched(provider, QStringLiteral("measure/Voltage")) == QStringLiteral("230.5"); }));
	relay.mute = true;
	// Busy alone may be a request whose answer had passed before: it comes home, and the close has nothing to wait for.
	CHECK(await([&] { return relay.swallowed > 0; }) && session.connection()->busy());
	QElapsedTimer waited;
	waited.start();
	session.close();
	// It waits for the answer, which does not come.
	QTest::qWait(1000);
	CHECK(session.connected() && !session.connection()->recoveryRequired());
	CHECK(await([&] { return !session.connected(); }, 15000));
	CHECK(waited.elapsed() > 5000 && waited.elapsed() < 13000);
	CHECK(session.connection()->recoveryRequired());
}

// Without autoConnect nothing is done until it is asked; the defaults.
void asked()
{
	Device device;
	QQmlApplicationEngine engine;
	QQmlComponent component(&engine);
	component.setData("import Telemetry\nTelemetrySession { port: " + QByteArray::number(device.listener.port()) + " }", {});
	const std::unique_ptr<QObject> made(component.create());
	if (!made)
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	auto* session = qobject_cast<ux::TelemetrySession*>(made.get());
	CHECK(session && session->host() == QStringLiteral("127.0.0.1") && !session->autoConnect() && !session->allowChanges());
	QTest::qWait(100);
	CHECK(!session->connecting() && !session->connected() && session->problem().isEmpty() && !device.listener.connected());
	CHECK(session->open() && await([&] { return session->connected(); }));
	// Not allowed by the application: a panel cannot allow it.
	session->provider()->setAllowMutations(true);
	CHECK(!session->provider()->allowMutations());
}

// Widgets of one's own: TelemetryFields by path over one reader.
void fields()
{
	voltage = 230.5F;
	config = {};
	voltageReads = configWrites = 0;
	Device device;
	QQmlApplicationEngine engine;
	QQmlComponent component(&engine);
	component.setData(R"(
import QtQuick
import Telemetry
Item {
    id: page
    property alias session: dev
    property int count: 60
    property string named: "measure/Voltage"
    TelemetrySession { id: dev; fieldInterval: 50; watchPaths: ["measure/Voltage", "device/Config"] }
    TelemetryField { objectName: "voltage"; session: dev; path: page.named }
    TelemetryField { objectName: "serial"; session: dev; path: "measure/Serial" }
    TelemetryField { objectName: "sample"; session: dev; path: "measure/Samples[3]" }
    TelemetryField { objectName: "part"; session: dev; path: "measure/Part" }
    TelemetryField { objectName: "gain"; session: dev; path: "device/Config.gain" }
    TelemetryField { objectName: "enabled"; session: dev; path: "device/Config.enabled" }
    TelemetryField { objectName: "mode"; session: dev; path: "device/Config.mode" }
    TelemetryField { objectName: "whole"; session: dev; path: "device/Config" }
    TelemetryField { objectName: "missing"; session: dev; path: "measure/Volts" }
    TelemetryField { objectName: "command"; session: dev; path: "device/Reset" }
    Repeater {
        model: page.count
        Item { TelemetryField { session: dev; path: "measure/Voltage" } }
    }
}
)", QUrl(QStringLiteral("qrc:/fields.qml")));
	std::unique_ptr<QObject> page(component.create());
	if (!page)
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	CHECK(page);
	auto& session = *page->property("session").value<ux::TelemetrySession*>();
	const auto field = [&](const char* name) -> ux::TelemetryField& {
		auto* found = page->findChild<ux::TelemetryField*>(QLatin1String(name));
		CHECK(found);
		return *found;
	};
	auto& volts = field("voltage");
	auto& gain = field("gain");
	auto& mode = field("mode");
	// Nothing to read from yet: said, and nothing invented.
	QTest::qWait(50);
	CHECK(!volts.available() && volts.text().isEmpty() && !volts.value().isValid() &&
	      volts.problem() == QStringLiteral("No device is connected."));
	CHECK(!volts.write(1) && volts.writeOutcomeText() == QStringLiteral("No device is connected."));

	session.setPort(int(device.listener.port()));
	CHECK(session.open());
	CHECK(await([&] { return volts.available() && gain.available() && mode.available() && field("serial").available() && field("sample").available(); }));
	CHECK(volts.text() == QStringLiteral("230.5") && volts.value().toDouble() == 230.5 && volts.problem().isEmpty());
	CHECK(volts.unit() == QStringLiteral("V") && volts.low().toDouble() == 0 && volts.high().toDouble() == 300 && !volts.outOfRange());
	// Every digit in words; no number where a double would round it.
	CHECK(field("serial").text() == QStringLiteral("18446744073709551615") && !field("serial").value().isValid());
	CHECK(field("sample").text() == QStringLiteral("0") && !field("sample").low().isValid());
	CHECK(field("enabled").value() == QVariant(true) && field("enabled").text() == QStringLiteral("true"));
	CHECK(mode.text() == QStringLiteral("Idle") && mode.value().toInt() == 0);
	// So for an enum's code, which its name does not need.
	CHECK(await([&] { return field("part").available(); }) && !field("part").value().isValid());
	part = Part::None;
	CHECK(await([&] { return field("part").value() == QVariant(0.0); }));
	// Paths that name no one value, each for its own reason.
	CHECK(field("whole").problem() == QStringLiteral("device/Config holds several values: name one of them.") && !field("whole").available());
	CHECK(field("missing").problem() == QStringLiteral("This device has no measure/Volts."));
	CHECK(field("command").problem() == QStringLiteral("device/Reset is called, not read."));
	voltage = 312;
	CHECK(await([&] { return volts.text() == QStringLiteral("312"); }) && volts.outOfRange());

	// The Watchlist holds what watchPaths named, not what the fields read, and
	// does not start by itself.
	CHECK(session.provider()->watchPaths() == QStringList({QStringLiteral("measure/Voltage"), QStringLiteral("device/Config.gain"),
	                                                       QStringLiteral("device/Config.enabled"), QStringLiteral("device/Config.mode")}));
	CHECK(!session.provider()->watchActive());

	// Sixty-one widgets on one path: the device is asked once a cycle.
	const auto before = voltageReads;
	QTest::qWait(500);
	const auto asked = voltageReads - before;
	CHECK(asked >= 3 && asked <= 14);
	// Off the screen: read no more. Back: read again.
	page->setProperty("count", 0);
	page->setProperty("named", QString());
	CHECK(volts.text().isEmpty() && !volts.available());
	QTest::qWait(150);
	const auto left = voltageReads;
	QTest::qWait(250);
	CHECK(voltageReads == left);
	page->setProperty("named", QStringLiteral("measure/Voltage"));
	CHECK(await([&] { return volts.available(); }) && voltageReads > left);

	// The program does not change the device until it says so.
	CHECK(!gain.writable() && !gain.write(2) && gain.writeOutcomeText() == QStringLiteral("This program does not change the device."));
	session.setAllowChanges(true);
	CHECK(await([&] { return gain.writable(); }) && !volts.writable());
	// Not the panels': a person allows those for each connection.
	CHECK(!session.provider()->allowMutations());
	CHECK(gain.write(2.5) && gain.writing() && gain.writeOutcomeText().isEmpty());
	CHECK(await([&] { return !gain.writing() && gain.text() == QStringLiteral("2.5"); }) && config.gain == 2.5F);
	CHECK(gain.writeOutcomeText().isEmpty() && config.enabled);
	// A write before the Watchlist is started leaves its rows as they were:
	// a row never read has no value to go stale.
	for (const auto* path : {"measure/Voltage", "device/Config.gain", "device/Config.enabled", "device/Config.mode"})
		CHECK(watchStatus(*session.provider(), QString::fromLatin1(path)) != QStringLiteral("Stale"));
	// Read once, a write marks the Field it wrote and no other.
	session.provider()->refreshWatch();
	CHECK(await([&] { return !session.provider()->watchPending() && watchStatus(*session.provider(), QStringLiteral("measure/Voltage")) == QStringLiteral("Ok"); }));
	CHECK(gain.write(3.5F) && await([&] { return !gain.writing() && config.gain == 3.5F; }));
	CHECK(watchStatus(*session.provider(), QStringLiteral("measure/Voltage")) == QStringLiteral("Ok"));
	// The scenario goes on from 2.5.
	CHECK(gain.write(2.5F) && await([&] { return !gain.writing() && config.gain == 2.5F && gain.text() == QStringLiteral("2.5"); }));
	CHECK(field("enabled").write(false) && mode.write(QStringLiteral("Run")));
	CHECK(await([&] { return mode.text() == QStringLiteral("Run") && field("enabled").value() == QVariant(false); }));
	CHECK(config.mode == Mode::Run && !config.enabled && config.gain == 2.5F);
	CHECK(mode.write(2) && await([&] { return config.mode == Mode::Fault; }));
	CHECK(await([&] { return !mode.writing(); }));
	// Refused before anything is sent: past the range, no value, read-only.
	const auto sent = configWrites;
	CHECK(!gain.write(20) && gain.writeOutcomeText().contains(QStringLiteral("0 to 10 V/V")));
	CHECK(!gain.write(QStringLiteral("much")) && !gain.writeOutcomeText().isEmpty());
	// A name an enum has not: said of its names, not as a number that failed to parse.
	CHECK(!mode.write(QStringLiteral("Bogus")) && mode.writeOutcome() == ux::Outcome::Refused &&
	      mode.writeOutcomeText() == QStringLiteral("\u201cBogus\u201d is not one of the names of Mode."));
	CHECK(!volts.write(1) && !volts.writeOutcomeText().isEmpty() && !field("missing").write(1));
	CHECK(configWrites == sent && !gain.writing());
	// Refused by the device: why is said, and the value is the device's.
	CHECK(gain.write(7) && await([&] { return !gain.writing(); }));
	CHECK(!gain.writeOutcomeText().isEmpty() && config.gain == 2.5F && await([&] { return gain.text() == QStringLiteral("2.5"); }));
	// A slider moved fast: the last place stands, the ones passed are not all sent.
	const auto dragged = configWrites;
	for (int step = 0; step <= 100; ++step) {
		CHECK(gain.write(step / 20.0));
		if (step % 10 == 0)
			QTest::qWait(1);
	}
	CHECK(await([&] { return !gain.writing() && gain.text() == QStringLiteral("5"); }) && config.gain == 5.0F && gain.writeOutcomeText().isEmpty());
	CHECK(configWrites - dragged < 50);

	// The device gone and back: the last reading stays, marked; then goes on
	// by itself, writes too.
	device.listener.disconnectClient();
	CHECK(await([&] { return !volts.available(); }));
	CHECK(volts.text() == QStringLiteral("312") && volts.problem() == QStringLiteral("No device is connected.") && !gain.writable());
	voltage = 100;
	CHECK(await([&] { return !session.connected() && !session.connecting(); }) && session.open());
	CHECK(await([&] { return volts.available() && volts.text() == QStringLiteral("100"); }) && await([&] { return gain.writable(); }));
	CHECK(session.provider()->watchPaths().size() == 4);
	CHECK(gain.write(1) && await([&] { return gain.text() == QStringLiteral("1"); }));
	// The connection ends with a write on its way.
	CHECK(gain.write(3) && gain.writing());
	device.listener.disconnectClient();
	CHECK(await([&] { return !gain.writing(); }) && !gain.writeOutcomeText().isEmpty());

	// What a handler of one field's change does to the others on its path: one
	// destroyed, one moved to another path. Then the session itself goes.
	{
		auto own = std::make_unique<ux::TelemetrySession>();
		own->setPort(int(device.listener.port()));
		own->setFieldInterval(20);
		const auto made = [&own] {
			auto each = std::make_unique<ux::TelemetryField>();
			each->setSession(own.get());
			each->setPath(QStringLiteral("measure/Voltage"));
			return each;
		};
		auto first = made(), second = made(), third = made(), last = made();
		voltage = 100;
		CHECK(await([&] { return !session.connected() && !device.listener.connected(); }) && own->open());
		CHECK(await([&] { return first->available() && last->available(); }));
		// Never, however briefly, the reading of the path it was on.
		bool mistaken = false;
		QObject::connect(third.get(), &ux::TelemetryField::textChanged, third.get(), [&] {
			mistaken = mistaken || (third->path() == QStringLiteral("measure/Serial") && third->text() == QStringLiteral("101"));
		});
		const auto acting = QObject::connect(first.get(), &ux::TelemetryField::textChanged, first.get(), [&] {
			second.reset();
			third->setPath(QStringLiteral("measure/Serial"));
		});
		voltage = 101;
		CHECK(await([&] { return last->text() == QStringLiteral("101"); }) && !second);
		CHECK(!mistaken);
		CHECK(await([&] { return third->text() == QStringLiteral("18446744073709551615"); }));
		QObject::disconnect(acting);
		QObject::connect(first.get(), &ux::TelemetryField::textChanged, first.get(), [&] {
			if (first->text() == QStringLiteral("102"))
				own.reset();
		});
		voltage = 102;
		CHECK(await([&] { return !own; }) && first->text() == QStringLiteral("102") && !last->session());
	}
	// Its session gone before it, a field stays an empty one.
	auto* orphan = new ux::TelemetryField;
	{
		ux::TelemetrySession brief;
		orphan->setSession(&brief);
		orphan->setPath(QStringLiteral("measure/Voltage"));
	}
	CHECK(!orphan->session() && !orphan->write(1) && !orphan->available());
	delete orphan;
}

// The program's word on changes is its own, whatever the connection does: said
// before there is a device, taken back while there is none.
void permission()
{
	config = {};
	Device device;
	QQmlApplicationEngine engine;
	QQmlComponent component(&engine);
	component.setData(R"(
import Telemetry
TelemetrySession {
    id: dev
    allowChanges: true
    watchPaths: ["device", "measure/Volts"]
    property TelemetryField gain: TelemetryField { session: dev; path: "device/Config.gain" }
}
)", QUrl(QStringLiteral("qrc:/permission.qml")));
	const std::unique_ptr<QObject> made(component.create());
	auto* session = qobject_cast<ux::TelemetrySession*>(made.get());
	CHECK(session && session->allowChanges() && !session->connected());
	auto& gain = *session->property("gain").value<ux::TelemetryField*>();
	unsigned told = 0;
	QObject::connect(session, &ux::TelemetrySession::allowChangesChanged, session, [&told] { ++told; });
	session->setPort(int(device.listener.port()));
	CHECK(session->open() && await([&] { return gain.available() && gain.writable(); }));
	CHECK(session->allowChanges() && told == 0 && !session->provider()->allowMutations());
	CHECK(gain.write(2) && await([&] { return !gain.writing() && gain.text() == QStringLiteral("2"); }) && config.gain == 2.0F);
	// A group's path, given before there was a device to know the group by: its
	// values, and a row for the path this device has not.
	CHECK(session->provider()->watchPaths() == QStringList({QStringLiteral("device/Config.gain"), QStringLiteral("device/Config.enabled"),
	                                                        QStringLiteral("device/Config.mode"), QStringLiteral("measure/Volts")}));

	// Taken back with nobody there: the next connection begins without it, for
	// the fields and for the panels.
	device.listener.disconnectClient();
	CHECK(await([&] { return !session->connected() && !session->connecting(); }) && session->allowChanges());
	session->setAllowChanges(false);
	CHECK(!session->allowChanges() && told == 1);
	CHECK(session->open() && await([&] { return gain.available(); }));
	QTest::qWait(200);
	CHECK(!gain.writable() && !gain.write(3) && config.gain == 2.0F);
	session->provider()->setAllowMutations(true);
	CHECK(!session->provider()->allowMutations());
	// Given again while connected, and taken back so.
	session->setAllowChanges(true);
	CHECK(await([&] { return gain.writable(); }) && told == 2);
	session->setAllowChanges(false);
	CHECK(await([&] { return !gain.writable(); }) && !gain.write(4) && config.gain == 2.0F);
}

// A control with a place of its own - a slider, a text being typed - bound to a
// field: moved by hand it stays where it was put while the write is on its way,
// and goes back only when the device does not take it.
void controls()
{
	config = {};
	Device device;
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("port"), int(device.listener.port())}});
	engine.loadData(R"(
import QtQuick
import QtQuick.Controls
import Telemetry
TelemetryWindow {
    id: window
    width: 300; height: 200; visible: true
    property alias port: dev.port
    // Every place the slider was at, however briefly.
    property var places: []
    property TelemetryField gain: TelemetryField { session: dev; path: "device/Config.gain" }
    property TelemetrySession dev: TelemetrySession { id: dev; autoConnect: true; allowChanges: true; fieldInterval: 20 }
    Slider {
        objectName: "slider"
        from: window.gain.low ?? 0
        to: 12
        stepSize: 0.5
        value: window.gain.wanted ?? 0
        onMoved: window.gain.write(value)
        onValueChanged: window.places.push(value)
    }
}
)", QUrl(QStringLiteral("qrc:/controls.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(window);
	auto& gain = *window->property("gain").value<ux::TelemetryField*>();
	auto* slider = named(window->contentItem(), QStringLiteral("slider"));
	CHECK(await([&] { return gain.writable() && gain.available(); }) && slider);
	const auto place = [&] { return slider->property("value").toDouble(); };
	CHECK(place() == 1.5 && gain.wanted() == QVariant(1.5));

	// Every place it is at, and every reading, from here on.
	const auto places = [&] {
		QList<double> all;
		for (const auto& each : window->property("places").value<QJSValue>().toVariant().toList())
			all.append(each.toDouble());
		return all;
	};
	window->setProperty("places", QVariant::fromValue(engine.newArray()));
	QList<double> readings;
	unsigned lost = 0;
	QObject::connect(&gain, &ux::TelemetryField::valueChanged, &gain, [&] { readings.append(gain.value().toDouble()); });
	QObject::connect(&gain, &ux::TelemetryField::availableChanged, &gain, [&] { lost += !gain.available(); });
	slider->forceActiveFocus(Qt::TabFocusReason);
	const auto written = configWrites;
	for (int press = 0; press < 5; ++press) {
		QTest::keyClick(window, Qt::Key_Right);
		CHECK(place() == 2.0 + press * 0.5 && gain.wanted() == QVariant(place()) && gain.writing());
		if (press % 2)
			QTest::qWait(press * 3);
	}
	CHECK(await([&] { return !gain.writing(); }) && gain.value() == QVariant(4.0));
	QTest::qWait(100);
	CHECK(places() == QList<double>({2, 2.5, 3, 3.5, 4}));
	CHECK(std::is_sorted(readings.cbegin(), readings.cend()) && readings.last() == 4.0 && !lost);
	CHECK(config.gain == 4.0F && configWrites - written <= 5 && gain.writeOutcomeText().isEmpty());

	// What the device holds already is written: nothing is sent, nothing refused.
	const auto same = configWrites;
	CHECK(gain.write(4) && await([&] { return !gain.writing(); }) && gain.writeOutcomeText().isEmpty());
	CHECK(gain.value() == QVariant(4.0) && gain.wanted() == QVariant(4.0));
	// There by another program's hand while this one asks for it.
	config.gain = 6;
	CHECK(gain.write(6) && await([&] { return !gain.writing(); }) && gain.writeOutcomeText().isEmpty() && configWrites == same);
	CHECK(gain.value() == QVariant(6.0) && place() == 6);

	// Not taken: the device's answer (it takes no 7), and one never sent
	// (past 10). The slider goes back, the second time too.
	for (int time = 0; time < 2; ++time) {
		QTest::keyClick(window, Qt::Key_Right);
		QTest::keyClick(window, Qt::Key_Right);
		CHECK(place() == 7 && await([&] { return !gain.writing(); }));
		CHECK(!gain.writeOutcomeText().isEmpty() && await([&] { return place() == config.gain; }) && config.gain < 7);
		config.gain = 6;
		CHECK(await([&] { return place() == 6; }));
	}
	CHECK(gain.write(10) && await([&] { return !gain.writing() && place() == 10; }));
	for (int time = 0; time < 2; ++time) {
		QTest::keyClick(window, Qt::Key_Right);
		CHECK(place() == 10 && gain.wanted() == QVariant(10.0) && gain.writeOutcomeText().contains(QStringLiteral("0 to 10 V/V")));
	}
	// It stays said while the readings go on, until a write that is taken.
	QTest::qWait(150);
	CHECK(gain.writeOutcomeText().contains(QStringLiteral("0 to 10 V/V")) && gain.available());
	CHECK(gain.write(9) && gain.writeOutcomeText().isEmpty() && await([&] { return !gain.writing() && place() == 9; }));
	// Moved by someone else: it follows.
	config.gain = 3;
	CHECK(await([&] { return place() == 3; }));
}

// Commands and Services by path, as a page of QML calls them.
void calls()
{
	using Call = ux::TelemetryCall;
	config = {};
	Device device;
	QQmlApplicationEngine engine;
	QQmlComponent component(&engine);
	component.setData(R"(
import QtQuick
import Telemetry
TelemetrySession {
    id: dev
    property TelemetryCommand start: TelemetryCommand { session: dev; path: "control/Start" }
    property TelemetryCommand go: TelemetryCommand { session: dev; path: "control/Go" }
    property TelemetryCommand reset: TelemetryCommand { session: dev; path: "device/Reset" }
    property TelemetryService scale: TelemetryService { session: dev; path: "control/Scale" }
    property TelemetryService twice: TelemetryService { session: dev; path: "control/Twice" }
    property TelemetryCommand wrong: TelemetryCommand { session: dev }
    function begin(times) { return start.execute({ rate: 1.5, mode: "Run", times: times }) }
    function short() { return start.execute({ rate: 1.5 }) }
    function multiply(value) { return scale.call({ value: value, factor: 3 }) }
    readonly property string shown: scale.response ? scale.response.result + " " + scale.response.mode + " " + scale.response.serial : "-"
    readonly property bool done: scale.outcome === Telemetry.Done
}
)", QUrl(QStringLiteral("qrc:/calls.qml")));
	std::unique_ptr<QObject> made(component.create());
	if (!made)
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	auto* session = qobject_cast<ux::TelemetrySession*>(made.get());
	CHECK(session);
	const auto call = [&](const char* name) -> Call& { return *session->property(name).value<Call*>(); };
	auto &start = call("start"), &go = call("go"), &reset = call("reset"), &scale = call("scale"), &wrong = call("wrong");
	unsigned finished = 0;
	for (auto* each : {&start, &go, &reset, &scale})
		QObject::connect(each, &Call::finished, each, [&finished] { ++finished; });
	const auto invoke = [&](const char* name, const QVariant& argument = {}) {
		QVariant result;
		CHECK(argument.isValid() ? QMetaObject::invokeMethod(session, name, Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, argument))
		                         : QMetaObject::invokeMethod(session, name, Q_RETURN_ARG(QVariant, result)));
		return result.toBool();
	};

	// No device, then one the program may not change: said, and never sent.
	CHECK(await([&] { return !start.problem().isEmpty(); }) && start.problem() == QStringLiteral("No device is connected."));
	CHECK(!start.available() && !reset.property("busy").toBool() && start.outcome() == ux::Outcome::None);
	session->setPort(int(device.listener.port()));
	CHECK(session->open() && await([&] { return session->connected(); }));
	CHECK(await([&] { return start.problem() == QStringLiteral("This program does not change the device."); }));
	CHECK(!invoke("begin", 2) && !start.busy());
	CHECK(await([&] { return finished == 1; }) && start.outcome() == ux::Outcome::Refused && start.outcomeText() == start.problem() && !starts);
	session->setAllowChanges(true);
	CHECK(await([&] { return start.available() && go.available() && reset.available() && scale.available(); }));

	// A Command with its request, one without, one only accepted.
	CHECK(invoke("begin", 2) && start.busy() && start.outcome() == ux::Outcome::None && start.outcomeText().isEmpty());
	// One at a time: neither made nor kept.
	CHECK(!invoke("begin", 3));
	// ... and said so, without ending the one on its way or telling a finish for it.
	CHECK(start.busy() && start.outcome() == ux::Outcome::Refused && start.outcomeText() == QStringLiteral("The previous call is still on its way."));
	CHECK(await([&] { return !start.busy(); }) && finished == 2 && start.outcome() == ux::Outcome::Done && start.outcomeText().isEmpty());
	CHECK(starts == 1 && started.rate == 1.5F && started.mode == Mode::Run && started.times == 2);
	CHECK(static_cast<ux::TelemetryCommand&>(reset).execute() && await([&] { return reset.outcome() == ux::Outcome::Done; }));
	CHECK(static_cast<ux::TelemetryCommand&>(start).execute(QVariantMap{{QStringLiteral("rate"), 2}, {QStringLiteral("mode"), QStringLiteral("Idle")},
	                                                                    {QStringLiteral("times"), 1}}));
	CHECK(await([&] { return start.outcome() == ux::Outcome::Accepted; }) && !start.outcomeText().isEmpty());

	// Refused here, with what does not fit; refused by the device, with why.
	const auto ran = starts;
	CHECK(!invoke("short") && await([&] { return start.outcome() == ux::Outcome::Refused; }) && start.outcomeText().contains(QStringLiteral("mode")));
	CHECK(!invoke("begin", 300) && await([&] { return start.outcomeText().contains(QStringLiteral("times")); }));
	CHECK(invoke("begin", 0) && await([&] { return !start.busy(); }) && start.outcome() == ux::Outcome::Refused);
	CHECK(start.outcomeText() == QStringLiteral("the device does not take these arguments") && starts == ran);

	// A Service's answer, whole: a number, an enum by its name, an integer no
	// number holds as its text.
	CHECK(session->property("shown") == QStringLiteral("-"));
	CHECK(invoke("multiply", 2) && await([&] { return session->property("done").toBool(); }));
	CHECK(session->property("shown") == QStringLiteral("6 Run 9007199254740993"));
	auto& twice = static_cast<ux::TelemetryService&>(call("twice"));
	const auto given = [](const QVariant& value) { return QVariantMap{{QStringLiteral("value"), value}}; };
	CHECK(twice.call(given(21)) && await([&] { return twice.outcome() == ux::Outcome::Done; }) && twice.response() == given(42ULL));
	// Kept while the next call fails, gone with another path.
	CHECK(!twice.call(given(QStringLiteral("much"))) && await([&] { return twice.outcome() == ux::Outcome::Refused; }) && twice.response() == given(42ULL));
	twice.setPath(QStringLiteral("control/Start"));
	CHECK(!twice.response().isValid() && twice.outcome() == ux::Outcome::None);
	CHECK(await([&] { return twice.problem() == QStringLiteral("control/Start is a Command: a TelemetryCommand executes it."); }));

	// Paths that name no Command, each for its own reason.
	const auto why = [&](const char* path) {
		wrong.setPath(QLatin1String(path));
		CHECK(!wrong.available() && await([&] { return !wrong.problem().isEmpty(); }));
		return wrong.problem();
	};
	CHECK(why("device/Nothing") == QStringLiteral("This device has no device/Nothing."));
	CHECK(why("device/Config") == QStringLiteral("device/Config is read, not called."));
	CHECK(why("control/Scale") == QStringLiteral("control/Scale is a Service: a TelemetryService calls it."));
	wrong.setPath({});
	CHECK(await([&] { return wrong.problem().isEmpty(); }) && !static_cast<ux::TelemetryCommand&>(wrong).execute());
	CHECK(await([&] { return wrong.outcome() == ux::Outcome::Refused; }));

	// A handler may call again, move the element or end the connection.
	unsigned again = 0;
	const auto repeating = QObject::connect(&reset, &Call::finished, &reset, [&] {
		if (++again < 3)
			CHECK(static_cast<ux::TelemetryCommand&>(reset).execute());
	});
	CHECK(static_cast<ux::TelemetryCommand&>(reset).execute() && await([&] { return again == 3; }));
	QObject::disconnect(repeating);

	// The device goes in the middle: it ran, and nobody can say so here.
	vanish = [&device] { device.listener.disconnectClient(); };
	CHECK(static_cast<ux::TelemetryCommand&>(go).execute() && await([&] { return !go.busy(); }));
	vanish = {};
	CHECK(vanished == 1 && go.outcome() == ux::Outcome::Unknown && go.outcomeText() == QStringLiteral("the reply was lost, and it may have run"));
	CHECK(await([&] { return !go.available(); }) && go.problem() == QStringLiteral("No device is connected."));
	// Nothing is repeated by itself once the device is back.
	CHECK(await([&] { return !session->connecting() && !device.listener.connected(); }) && session->open());
	CHECK(await([&] { return go.available(); }));
	QTest::qWait(100);
	CHECK(vanished == 1 && go.outcome() == ux::Outcome::Unknown);
	CHECK(static_cast<ux::TelemetryCommand&>(go).execute() && await([&] { return go.outcome() == ux::Outcome::Done; }) && vanished == 2);

	// Called again from the handler of a property: each end is told once, with
	// its own outcome, and before the next call changes anything.
	{
		QList<ux::Outcome> ends;
		unsigned more = 2;
		const auto telling = QObject::connect(&start, &Call::finished, &start, [&] { ends.append(start.outcome()); });
		const auto hasty = QObject::connect(&start, &Call::busyChanged, &start, [&] {
			if (!start.busy() && more > 0)
				CHECK(invoke("begin", more-- == 2 ? 0 : 1));
		});
		CHECK(invoke("begin", 2) && await([&] { return ends.size() == 3; }));
		CHECK(ends == QList<ux::Outcome>({ux::Outcome::Done, ux::Outcome::Refused, ux::Outcome::Done}) && !start.busy());
		QObject::disconnect(telling);
		QObject::disconnect(hasty);
	}
	// Another path with a call on its way: that call is dropped, its end never
	// told, and the next one's is.
	{
		ux::TelemetryCommand moved;
		unsigned ends = 0;
		QObject::connect(&moved, &Call::finished, &moved, [&ends] { ++ends; });
		moved.setSession(session);
		moved.setPath(QStringLiteral("control/Start"));
		CHECK(await([&] { return moved.available(); }));
		CHECK(moved.execute(QVariantMap{{QStringLiteral("rate"), 1}, {QStringLiteral("mode"), 1}, {QStringLiteral("times"), 1}}) && moved.busy());
		moved.setPath(QStringLiteral("device/Reset"));
		CHECK(!moved.busy() && moved.outcome() == ux::Outcome::None);
		QTest::qWait(100);
		CHECK(ends == 0 && moved.outcome() == ux::Outcome::None);
		CHECK(moved.execute() && await([&] { return ends == 1; }) && moved.outcome() == ux::Outcome::Done);
	}

	// The session ended by a handler, and gone before the element with a call
	// on its way: it ends, as one that may have run.
	ux::TelemetryCommand orphan;
	{
		auto brief = std::make_unique<ux::TelemetrySession>();
		brief->setPort(int(device.listener.port()));
		brief->setAllowChanges(true);
		session->close();
		CHECK(await([&] { return !session->connected() && !device.listener.connected(); }) && brief->open());
		orphan.setSession(brief.get());
		orphan.setPath(QStringLiteral("device/Reset"));
		CHECK(await([&] { return orphan.available(); }) && orphan.execute() && orphan.busy());
	}
	CHECK(await([&] { return !orphan.busy(); }) && orphan.outcome() == ux::Outcome::Unknown && !orphan.session() && !orphan.available());
	// The same, the element destroyed by the handler that hears of it.
	auto doomed = std::make_unique<ux::TelemetryCommand>();
	{
		auto brief = std::make_unique<ux::TelemetrySession>();
		brief->setPort(int(device.listener.port()));
		brief->setAllowChanges(true);
		CHECK(await([&] { return !device.listener.connected(); }) && brief->open());
		doomed->setSession(brief.get());
		doomed->setPath(QStringLiteral("device/Reset"));
		CHECK(await([&] { return doomed->available(); }) && doomed->execute() && doomed->busy());
		QObject::connect(doomed.get(), &Call::availableChanged, doomed.get(), [&doomed] { doomed.reset(); });
	}
	CHECK(await([&] { return !doomed; }));
	QTest::qWait(50);
}

// One reader for everyone: a path is asked for once, at the shortest interval
// anyone wants it at, and the panels' Watchlist serves where it reads it.
void sharing()
{
	config = {};
	voltage = 10;
	Device device;
	ux::TelemetrySession session;
	session.setPort(int(device.listener.port()));
	session.setAllowChanges(true);
	const auto made = [&session](const char* path, int interval) {
		auto field = std::make_unique<ux::TelemetryField>();
		field->setInterval(interval);
		field->setSession(&session);
		field->setPath(QLatin1String(path));
		return field;
	};
	const auto voltagePath = "measure/Voltage";
	auto slow = made(voltagePath, 60), quick = made(voltagePath, 50), gain = made("device/Config.gain", 60);
	CHECK(session.open() && await([&] { return slow->available() && quick->available() && gain->available(); }));
	unsigned lost = 0;
	for (auto* each : {slow.get(), gain.get()})
		QObject::connect(each, &ux::TelemetryField::availableChanged, each, [&lost, each] { lost += !each->available(); });
	// How often the device is asked for the voltage in a second.
	const auto rate = [] {
		QTest::qWait(150);
		const auto before = voltageReads;
		QTest::qWait(1000);
		return voltageReads - before;
	};
	// 20 a second and not 20 and 16 more.
	auto asked = rate();
	CHECK(asked >= 8 && asked <= 23);
	// As often as the quickest asks, however slow the others are.
	slow->setInterval(1000);
	asked = rate();
	CHECK(asked >= 8 && asked <= 23);
	// Everyone hears every reading, the slower one too.
	unsigned slowHeard = 0, quickHeard = 0;
	QObject::connect(slow.get(), &ux::TelemetryField::valueChanged, slow.get(), [&slowHeard] { ++slowHeard; });
	QObject::connect(quick.get(), &ux::TelemetryField::valueChanged, quick.get(), [&quickHeard] { ++quickHeard; });
	climbing = true;
	(void)rate();
	climbing = false;
	CHECK(slowHeard > 8 && slowHeard == quickHeard);
	// The quick one gone, as often as the one left asks; its value stays.
	quick.reset();
	slow->setInterval(250);
	asked = rate();
	CHECK(asked >= 2 && asked <= 6 && slow->available() && !lost);

	// The panels' Watchlist reads it as often or more often: it serves.
	auto& panels = *session.provider();
	slow->setInterval(60);
	CHECK(panels.addWatchPaths({QLatin1String(voltagePath), QStringLiteral("device/Config.gain")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	panels.setWatchIntervalMs(50);
	panels.startWatch();
	CHECK(await([&] { return panels.watchActive(); }));
	asked = rate();
	CHECK(asked >= 8 && asked <= 24 && slow->available() && !lost);
	slowHeard = 0;
	climbing = true;
	(void)rate();
	climbing = false;
	CHECK(slowHeard > 8);
	// Written while it is the Watchlist's: the field's own way, read back.
	CHECK(gain->write(4) && gain->writing() && gain->wanted() == QVariant(4.0));
	CHECK(await([&] { return !gain->writing(); }) && gain->value() == QVariant(4.0) && config.gain == 4.0F && gain->writeOutcomeText().isEmpty());
	CHECK(!gain->write(40) && gain->writeOutcomeText().contains(QStringLiteral("0 to 10 V/V")));
	// A slower Watchlist does not serve: the field keeps its own pace.
	panels.setWatchIntervalMs(1000);
	asked = rate();
	CHECK(asked >= 8 && asked <= 20 && !lost);
	// Stopped, and the person's row gone: the field goes on, never without a value.
	panels.setWatchIntervalMs(50);
	(void)rate();
	panels.stopWatch();
	asked = rate();
	CHECK(asked >= 8 && asked <= 20 && slow->available() && !lost);
	panels.clearWatch();
	asked = rate();
	CHECK(asked >= 8 && asked <= 20 && slow->available() && !lost);
	// Nobody left to show it: nobody asks.
	slow.reset();
	CHECK(rate() == 0);
	// Sixty-four values are more than any Plot draws: another one is not offered for them (MS-1).
	const auto many = panels.checkPlotPath(QStringLiteral("scope/Spectrum"));
	CHECK(many.value(QStringLiteral("status")) == QStringLiteral("refused") && !many.value(QStringLiteral("newPlot")).toBool());
}

// A program that writes one value and reads another, each again from the answer of the one before, so that the
// line is never idle (FQ-1). The panels' Watchlist has its turn beside it, and what shows a value the Watchlist
// reads has it too: at least once in three of its intervals. The program goes on between its readings.
void turns()
{
	config = {};
	voltage = 10;
	Device device;
	ux::TelemetrySession session;
	session.setPort(int(device.listener.port()));
	session.setAllowChanges(true);
	auto& panels = *session.provider();
	CHECK(session.open() && await([&] { return session.connected() && panels.connected(); }));
	QObject program;
	unsigned wrote = 0, read = 0;
	const std::function<void()> writeOn = [&] {
		session.connection()->endpoint(QStringLiteral("measure/Choice")).write(&program, QStringLiteral("Odd"), [&](const auto& answer) {
			wrote += bool(answer);
			writeOn();
		});
	};
	const std::function<void()> readOn = [&] {
		session.connection()->endpoint(QStringLiteral("measure/Serial")).template read<std::uint64_t>(&program, [&](const auto& answer) {
			read += bool(answer);
			readOn();
		});
	};
	writeOn();
	readOn();
	// As a program runs: qWait() looks at the line every ten milliseconds only.
	const auto run = [](int milliseconds) {
		QEventLoop loop;
		QTimer::singleShot(milliseconds, Qt::PreciseTimer, &loop, &QEventLoop::quit);
		loop.exec();
	};
	run(200);
	const auto pace = [&](int milliseconds) {
		const auto before = wrote + read;
		run(milliseconds);
		return (wrote + read - before) * 1000 / unsigned(milliseconds);
	};
	const auto alone = pace(1000);
	CHECK(alone > 20 && wrote > 5 && read > 5);

	// The longest time between two of its readings and until the first, and how many there were.
	constexpr int interval = 100;
	unsigned readings = 0;
	const auto longest = [&](int milliseconds) {
		QElapsedTimer all, since;
		all.start();
		since.start();
		qint64 most = 0;
		auto reads = voltageReads;
		while (all.elapsed() < milliseconds) {
			run(1);
			if (reads != voltageReads) {
				reads = voltageReads;
				++readings;
				most = std::max(most, since.restart());
			}
		}
		return std::max(most, since.elapsed());
	};
	ux::TelemetryField shared;
	shared.setInterval(interval);
	shared.setSession(&session);
	shared.setPath(QStringLiteral("measure/Voltage"));
	CHECK(panels.addWatchPaths({QStringLiteral("measure/Voltage")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	panels.setWatchPushAllowed(false);
	panels.setWatchIntervalMs(interval);
	panels.startWatch();
	const auto had = wrote + read;
	const auto gap = longest(3000);
	const auto between = wrote + read - had;
	const auto beside = pace(1000);
	std::printf("  turns: the longest wait %lld ms at an interval of %d ms, %u readings in 3 s; the program %u a second alone, %u beside the Watchlist\n",
	            static_cast<long long>(gap), interval, readings, alone, beside);
	// A turn, not more of them than it asks for: every write would have it read again at once.
	CHECK(readings <= 3000 / interval + 3);
	// And no more than the program: it has its turns between them. How many a second is the computer's affair, and
	// one second of it is not like another when others work beside.
	CHECK(between >= 2 * readings);
	CHECK(gap <= 3 * interval && shared.available() && shared.value() == QVariant(10.0));
}

// A line of its own: a number, another, and a table as large as all the room the session has for requests.
using Table = std::array<float, 1024>;
Table table{};
float level = 5, other = 7;
unsigned levelReads = 0;
float readLevel() noexcept
{
	++levelReads;
	return level;
}
Table readTable() noexcept { return table; }
telemetry::WriteResult writeTable(const Table& value) noexcept
{
	table = value;
	return telemetry::WriteResult::Applied;
}
constexpr telemetry::Model line{telemetry::group("line", telemetry::field<&readLevel>("Level"), telemetry::field("Other", other),
                                                 telemetry::field<&readTable, &writeTable>("Table"))};

// A place behind others is not always to be had, and may take long to come to its turn (FQ-1). A Watchlist beside a
// program that fills the session's room with every write is there when the program ends. One that keeps all eight places
// of the queue has every request taken. And behind half a minute of others' requests the Watchlist has its reading and
// the connection stays.
void crowded()
{
	resource::telemetry::v3::IdentityFile identity;
	CHECK(identity.set("QML-0002", "Bench", "Line", "1.0"));
	tcp::DeviceServer<line, {.rxBytes = 8192, .txBytes = 8192, .files = 1, .pushFields = 32}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
	CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen());
	Relay relay(listener.port());
	ux::TelemetrySession session;
	session.setPort(int(relay.port()));
	session.setAllowChanges(true);
	auto& panels = *session.provider();
	CHECK(session.open() && await([&] { return session.connected() && panels.connected(); }));
	CHECK(panels.addWatchPaths({QStringLiteral("line/Level")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	panels.setWatchPushAllowed(false);
	const auto run = [](int milliseconds) {
		QEventLoop loop;
		QTimer::singleShot(milliseconds, Qt::PreciseTimer, &loop, &QEventLoop::quit);
		loop.exec();
	};
	const auto until = [&run](const std::function<bool()>& there) {
		QElapsedTimer clock;
		clock.start();
		while (!there() && clock.elapsed() < 30000)
			run(20);
		return there();
	};
	const auto endpoint = [&](const char* path) { return session.connection()->endpoint(QLatin1String(path)); };
	const auto reads = [&](int more) {
		const auto before = levelReads;
		return await([&] { return levelReads >= before + unsigned(more); });
	};
	QObject program;

	unsigned wrote = 0;
	bool going = true;
	const QVariantList values(1024, 1.5);
	const std::function<void()> writeOn = [&] {
		endpoint("line/Table").write(&program, values, [&](const auto& answer) {
			wrote += bool(answer);
			if (going)
				writeOn();
		});
	};
	panels.setWatchIntervalMs(100);
	panels.startWatch();
	CHECK(reads(2));
	writeOn();
	run(1000);
	CHECK(until([&] { return wrote >= 100; }));
	const bool on = panels.watchActive();
	going = false;
	std::printf("  crowded: %u large writes, the Watchlist is %s: %s\n", wrote, on ? "on" : "OFF", qPrintable(panels.watchStatus()));
	CHECK(on && reads(3));

	// All eight places of the queue, each asked for again from its answer.
	unsigned answered = 0, refused = 0;
	going = true;
	const std::function<void()> readOn = [&] {
		endpoint("line/Other").template read<float>(&program, [&](const auto& answer) {
			++(answer.busy() ? refused : answered);
			// In the next turn: its own place is free once this one is over.
			if (going)
				QTimer::singleShot(0, &program, readOn);
		});
	};
	// Until so many answers have come and the Watchlist has had so many readings: how long that is, is the computer's affair.
	const auto places = [&](int count, unsigned answers, unsigned readings) {
		going = true;
		answered = refused = 0;
		// From an empty queue: a read that the Watchlist began in a gap has its place until its answer is home, and
		// the device has counted it before that.
		CHECK(await([&] { return !session.connection()->busy(); }));
		for (int i = 0; i < count; ++i)
			readOn();
		const auto before = levelReads;
		run(500);
		const bool had = until([&] { return answered >= answers && levelReads - before >= readings; });
		going = false;
		std::printf("  crowded: %d places: %u answers, %u refused, %u readings of the Watchlist\n", count, answered, refused, levelReads - before);
		CHECK(had && refused == 0 && panels.watchActive());
		CHECK(reads(3));
	};
	places(8, 1000, 0);
	places(4, 100, 10);

	// Two calls of 16.5 s each before it: longer than the half minute a request may take by default.
	panels.stopWatch();
	CHECK(await([&] { return !panels.watchActive() && !session.connection()->busy(); }));
	relay.slowMs = 16500;
	relay.slow = 2;
	unsigned done = 0;
	for (int i = 0; i < 2; ++i)
		endpoint("line/Other").template read<float>(&program, [&](const auto& answer) { done += bool(answer); }, 60000);
	panels.setWatchIntervalMs(1000);
	panels.startWatch();
	const auto before = levelReads;
	run(34000);
	std::printf("  crowded: %u slow answers, connected %d, the Watchlist is %s: %s\n", done, session.connected(), panels.watchActive() ? "on" : "OFF",
	            qPrintable(panels.watchStatus()));
	CHECK(done == 2 && session.connected() && panels.watchActive() && levelReads > before && reads(2));
}

// A value never goes back to a reading older than the one it was shown with,
// whoever made it: the panels' Watchlist reads it slowly, the write's own reading
// comes before the Watchlist's next, and a slow one may be on its way meanwhile.
void neverBack()
{
	config = {};
	Device device;
	ux::TelemetrySession session;
	session.setPort(int(device.listener.port()));
	session.setAllowChanges(true);
	ux::TelemetryField gain;
	gain.setInterval(250);
	gain.setSession(&session);
	gain.setPath(QStringLiteral("device/Config.gain"));
	CHECK(session.open() && await([&] { return gain.available(); }));
	auto& panels = *session.provider();
	panels.setWatchIntervalMs(250);
	CHECK(panels.addWatchPaths({QStringLiteral("device/Config.gain")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	panels.startWatch();
	QTest::qWait(600);
	// Heard at every change, however short.
	QVariant now, before;
	bool made = false;
	unsigned back = 0;
	const auto heard = [&] {
		made = made || !gain.writing();
		back += gain.wanted() != now || !gain.available() || (gain.value() != now && (made || gain.value() != before));
	};
	for (int turn = 1; turn <= 24; ++turn) {
		const double written = turn % 12 / 2.0 + 0.25;
		now = written;
		before = gain.value();
		made = false;
		// At another time of the Watchlist's turn each time.
		QTest::qWait(turn * 11);
		CHECK(gain.write(written) && gain.writing() && gain.wanted() == now);
		QList<QMetaObject::Connection> hearing;
		for (const auto signal : {&ux::TelemetryField::valueChanged, &ux::TelemetryField::wantedChanged, &ux::TelemetryField::writingChanged,
		                          &ux::TelemetryField::availableChanged})
			hearing.append(QObject::connect(&gain, signal, &gain, heard));
		QTest::qWait(400);
		for (const auto& each : hearing)
			QObject::disconnect(each);
		CHECK(!back);
		CHECK(made && gain.value() == now && gain.writeOutcomeText().isEmpty() && config.gain == float(written));
	}
}

// Readings given by hand, with the time and the connection they say they are of:
// what a race brings once in a thousand runs, every time.
void givenReadings()
{
	config = {};
	voltage = 100;
	Device device;
	ux::TelemetrySession session;
	session.setPort(int(device.listener.port()));
	session.setAllowChanges(true);
	// Read once, and not again while this runs.
	session.setFieldInterval(60000);
	ux::TelemetryField volts, gain;
	volts.setPath(QStringLiteral("measure/Voltage"));
	gain.setPath(QStringLiteral("device/Config.gain"));
	volts.setSession(&session);
	gain.setSession(&session);
	CHECK(session.open() && await([&] { return volts.available() && gain.available(); }) && volts.text() == QStringLiteral("100"));
	auto& panels = *session.provider();
	CHECK(panels.addWatchPaths({QStringLiteral("measure/Voltage"), QStringLiteral("device/Config.gain")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	const auto now = [] { return ux::WatchTimestamp::now().monotonicNs; };
	// As the panels' Watchlist would publish a read of its row.
	const auto frame = [&](int row, float value, qint64 begunNs) {
		const auto storage = session.connection()->storage();
		ux::WatchFrame out;
		out.source = {storage->inspector.session(), storage->schema.fingerprint(), storage->schema.generation()};
		out.phase = ux::WatchCompletionPhase::Current;
		out.startedNs = begunNs;
		out.completed = ux::WatchTimestamp::now();
		out.count = 1;
		const auto key = panels.watchlist()->index(row, 0).data(ux::WatchlistModel::WatchKeyRole).toULongLong();
		out.rows[0].id = quint32(key);
		out.rows[0].leaf = quint32(key >> 32);
		out.rows[0].itemStatus = out.rows[0].valueStatus = 0;
		out.rows[0].value.type = {1, ux::WatchScalar::F32, 4, false};
		CHECK(out.rows[0].value.assign(reinterpret_cast<const std::byte*>(&value), sizeof value));
		return out;
	};
	const auto give = [&](const ux::WatchFrame& given) {
		Q_EMIT panels.watchCompleted(given);
		QTest::qWait(20);
	};
	const auto before = now();
	give(frame(0, 111, now()));
	CHECK(volts.text() == QStringLiteral("111"));
	// Begun before the one shown, though it came after it.
	give(frame(0, 112, before));
	CHECK(volts.text() == QStringLiteral("111"));
	// Of another connection, of another device, of another reading of its descriptor.
	auto other = frame(0, 113, now());
	++other.source.nativeSession;
	give(other);
	other = frame(0, 113, now());
	++other.source.fingerprint;
	give(other);
	other = frame(0, 113, now());
	++other.source.schemaGeneration;
	give(other);
	CHECK(volts.text() == QStringLiteral("111") && volts.available());
	// One that failed says why and leaves the value; the next one is there again.
	auto failed = frame(0, 0, now());
	failed.phase = ux::WatchCompletionPhase::Failed;
	failed.native.client = qint32(telemetry::client::Status::Timeout);
	failed.rows[0].value.size = 0;
	give(failed);
	CHECK(!volts.available() && !volts.problem().isEmpty() && volts.text() == QStringLiteral("111"));
	give(frame(0, 114, now()));
	CHECK(volts.available() && volts.problem().isEmpty() && volts.text() == QStringLiteral("114"));

	// A write is confirmed by a reading begun after it. One begun just before it
	// comes after the device took it: in the middle of the read that confirms.
	const auto writes = configWrites;
	const auto early = frame(1, 1, now());
	unsigned given = 0, wrong = 0;
	configRead = [&] {
		if (configWrites == writes || given++)
			return;
		Q_EMIT panels.watchCompleted(early);
	};
	const auto heard = [&] { wrong += gain.wanted() != QVariant(3.0) || (!gain.writing() && gain.value() != QVariant(3.0)); };
	CHECK(gain.write(3));
	for (const auto signal : {&ux::TelemetryField::valueChanged, &ux::TelemetryField::wantedChanged, &ux::TelemetryField::writingChanged})
		QObject::connect(&gain, signal, &gain, heard);
	CHECK(await([&] { return !gain.writing(); }) && given && !wrong && gain.value() == QVariant(3.0));
	configRead = {};
}

// How each stands, for a program to compare, beside the words a person reads: the
// same names for a value, an array, a call, a plot and the session.
void statuses()
{
	config = {};
	voltage = 100;
	Device device;
	QQmlEngine engine;
	QQmlComponent component(&engine);
	component.setData(R"(
import QtQml
import Telemetry
QtObject {
    id: page
    property alias session: dev
    property string named: "measure/Voltage"
    property TelemetrySession dev: TelemetrySession { id: dev; fieldInterval: 30 }
    property TelemetryField volts: TelemetryField { session: dev; path: page.named }
    property TelemetryField gain: TelemetryField { session: dev; path: "device/Config.gain" }
    property TelemetryField nothing: TelemetryField { session: dev }
    property TelemetryArray wave: TelemetryArray { session: dev; path: "scope/Samples"; interval: 50 }
    property TelemetryArray number: TelemetryArray { session: dev; path: "measure/Voltage" }
    property TelemetryCommand reset: TelemetryCommand { session: dev; path: "device/Reset" }
    property TelemetryService wrong: TelemetryService { session: dev; path: "device/Reset" }
    property TelemetryTraces drawn: TelemetryTraces { session: dev; paths: ["measure/Voltage"] }
    property TelemetryTraces missing: TelemetryTraces { session: dev; paths: ["measure/Volts"] }
    property TelemetryTraces empty: TelemetryTraces { session: dev }
    // By their names, as a program writes them.
    readonly property bool away: volts.status === Telemetry.NoDevice && wave.status === Telemetry.NoDevice
                                 && reset.status === Telemetry.NoDevice && drawn.status === Telemetry.NoDevice
    readonly property bool there: dev.status === Telemetry.Ok && volts.status === Telemetry.Ok && wave.status === Telemetry.Ok
                                  && drawn.status === Telemetry.Ok && reset.status === Telemetry.NotAllowed
                                  && number.status === Telemetry.NoSuchPath && wrong.status === Telemetry.NoSuchPath
                                  && missing.status === Telemetry.NoSuchPath && empty.status === Telemetry.Idle
                                  && nothing.status === Telemetry.Idle
}
)", QUrl(QStringLiteral("qrc:/statuses.qml")));
	std::unique_ptr<QObject> page(component.create());
	if (!page)
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	CHECK(page);
	auto& session = *page->property("dev").value<ux::TelemetrySession*>();
	auto& volts = *page->property("volts").value<ux::TelemetryField*>();
	auto& gain = *page->property("gain").value<ux::TelemetryField*>();
	auto& wave = *page->property("wave").value<ux::TelemetryArray*>();
	using ux::Outcome, ux::Status;
	CHECK(session.status() == Status::Idle && await([&] { return page->property("away").toBool(); }));
	// A port nobody listens at: failed, and why.
	session.setPort(1);
	CHECK(session.open() && session.status() == Status::Waiting);
	CHECK(await([&] { return session.status() == Status::Failed; }) && !session.problem().isEmpty());
	session.setPort(int(device.listener.port()));
	QList<Status> seen;
	QObject::connect(&volts, &ux::TelemetryField::statusChanged, &volts, [&] { seen.append(volts.status()); });
	CHECK(session.open() && await([&] { return page->property("there").toBool(); }));
	CHECK(seen == QList<Status>({Status::Waiting, Status::Ok}));
	// A value inside a Field too large for the Watchlist to read is said not to be
	// watched, and not waited for for ever.
	{
		ux::TelemetryField big;
		big.setSession(&session);
		big.setPath(QStringLiteral("scope/Huge[3]"));
		CHECK(await([&] { return !big.problem().isEmpty(); }));
		CHECK(big.problem() == QStringLiteral("scope/Huge is larger than the Watchlist reads at once (64 KiB), so it can't be watched.") &&
		      !big.available() && big.status() != Status::Waiting);
	}
	// What was asked to be written, refused each for its reason and made.
	CHECK(gain.writeOutcome() == Outcome::None && !gain.write(2) && gain.writeOutcome() == Outcome::Refused);
	session.setAllowChanges(true);
	CHECK(await([&] { return page->property("reset").value<ux::TelemetryCommand*>()->status() == Status::Ok; }));
	CHECK(gain.write(2) && gain.writeOutcome() == Outcome::None && await([&] { return !gain.writing(); }) && gain.writeOutcome() == Outcome::Done);
	CHECK(!gain.write(20) && gain.writeOutcome() == Outcome::Refused && gain.write(7) && gain.writeOutcome() == Outcome::None);
	CHECK(await([&] { return gain.writeOutcome() == Outcome::Refused; }) && await([&] { return !gain.writing(); }) && config.gain == 2.0F);
	// Another path: nothing is known of it yet.
	page->setProperty("named", QStringLiteral("device/Reset"));
	CHECK(await([&] { return volts.status() == Status::NoSuchPath; }) && !volts.available() && !volts.problem().isEmpty());
	page->setProperty("named", QString());
	CHECK(volts.status() == Status::Idle && volts.problem().isEmpty());
	page->setProperty("named", QStringLiteral("measure/Voltage"));
	CHECK(await([&] { return volts.status() == Status::Ok; }));
	// The device goes while a write is with it: the answer is lost, and it may have
	// been made. One that waits behind it was never sent.
	ux::TelemetryField mode;
	mode.setSession(&session);
	mode.setPath(QStringLiteral("device/Config.mode"));
	CHECK(await([&] { return mode.available() && mode.writable(); }));
	configWritten = [&] { device.listener.disconnectClient(); };
	CHECK(gain.write(3) && mode.write(QStringLiteral("Run")));
	CHECK(await([&] { return page->property("away").toBool(); }));
	configWritten = {};
	CHECK(gain.writeOutcome() == Outcome::Unknown && config.gain == 3.0F);
	CHECK(mode.writeOutcome() == Outcome::Refused && mode.writeOutcomeText() == QStringLiteral("The connection ended before it was sent.") && config.mode == Mode::Idle);
	CHECK(wave.status() == Status::NoDevice && !wave.values().isEmpty());
}

// An element whose session is destroyed reads as one with none: Idle, as the table
// of QmlElements says, with the last reading kept.
void sessionGone()
{
	Device device;
	auto session = std::make_unique<ux::TelemetrySession>();
	session->setPort(int(device.listener.port()));
	ux::TelemetryField volts;
	ux::TelemetryArray wave;
	volts.setSession(session.get());
	volts.setPath(QStringLiteral("measure/Voltage"));
	wave.setSession(session.get());
	wave.setPath(QStringLiteral("scope/Samples"));
	CHECK(session->open() && await([&] { return volts.available() && wave.available(); }));
	const auto text = volts.text();
	session.reset();
	CHECK(await([&] { return volts.status() == ux::Status::Idle && wave.status() == ux::Status::Idle; }) && !volts.session() && !wave.session());
	ux::TelemetryField never;
	CHECK(volts.status() == ux::Status::Idle && wave.status() == ux::Status::Idle && never.status() == ux::Status::Idle);
	CHECK(volts.problem().isEmpty() && wave.problem().isEmpty() && !volts.available() && !wave.available());
	CHECK(volts.text() == text && wave.count() == 4000);
}

// A plot declared: its own readings, the curves the program's, the Watchlist
// untouched.
void plots()
{
	config = {};
	voltage = 230;
	Device device;
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("port"), int(device.listener.port())}});
	engine.loadData(R"(
import QtQuick
import QtQuick.Layouts
import Telemetry
TelemetryWindow {
    id: window
    width: 900; height: 640; visible: true
    property alias port: dev.port
    property alias plain: plain
    property alias dressed: dressed
    property list<string> shown: ["measure/Voltage", "device/Config.mode"]
    property real tenfold: 10
    property TelemetrySession dev: TelemetrySession { id: dev; allowChanges: true }
    property TelemetryField volts: TelemetryField { session: dev; path: "measure/Voltage"; interval: 1000 }
    ColumnLayout {
        anchors.fill: parent
        TelemetryPlot {
            id: plain
            Layout.fillWidth: true; Layout.fillHeight: true
            session: dev; paths: window.shown; interval: 50; timeSpan: 30000
        }
        TelemetryPlot {
            id: dressed
            Layout.fillWidth: true; Layout.fillHeight: true
            session: dev; interval: 50
            TelemetryCurve { path: "measure/Voltage"; color: "#58a6ff" }
            TelemetryCurve { path: "device/Config.gain"; multiplier: window.tenfold; offset: 1 }
        }
    }
}
)", QUrl(QStringLiteral("qrc:/plots.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(window);
	auto& session = *window->property("dev").value<ux::TelemetrySession*>();
	auto* plain = window->property("plain").value<QQuickItem*>();
	auto* dressed = window->property("dressed").value<QQuickItem*>();
	CHECK(plain && dressed);
	const auto tracesOf = [](QQuickItem* plot) { return plot->property("traces").value<ux::WatchTraces*>(); };
	auto &first = *tracesOf(plain), &second = *tracesOf(dressed);
	auto* graph = named(plain, QStringLiteral("telemetryPlot"));
	CHECK(graph && graph->property("waitingText") == QStringLiteral("No device is connected."));
	const auto voltagePath = QStringLiteral("measure/Voltage"), gainPath = QStringLiteral("device/Config.gain"),
	           modePath = QStringLiteral("device/Config.mode");
	CHECK(first.plotted() == QStringList({voltagePath, modePath}) && second.plotted() == QStringList({voltagePath, gainPath}));

	CHECK(session.open() && await([&] { return first.count(voltagePath) > 5 && second.count(gainPath) > 5; }));
	CHECK(first.latest(voltagePath) == QVariant(230.0) && first.unit(voltagePath) == QStringLiteral("V") && first.watched(voltagePath));
	CHECK(first.categorical(modePath) && first.stateText(modePath, 0) == QStringLiteral("Idle") && first.bounds(voltagePath).size() == 2);
	CHECK(second.color(voltagePath) == QStringLiteral("#58a6ff") && second.multiplier(gainPath) == 10 && second.offset(gainPath) == 1);
	CHECK(qFuzzyCompare(graph->property("spanSeconds").toDouble(), 30.0) && plain->property("problem").toString().isEmpty());
	// No Watchlist behind it, and the device asked once for the two plots and the field.
	CHECK(session.provider()->watchPaths().isEmpty() && !session.provider()->watchActive());
	QTest::qWait(200);
	const auto before = voltageReads;
	const auto drawn = first.count(voltagePath), also = second.count(voltagePath);
	QTest::qWait(1000);
	const auto asked = voltageReads - before;
	CHECK(asked >= 8 && asked <= 23);
	CHECK(std::abs(first.count(voltagePath) - drawn - int(asked)) <= 2 && std::abs(second.count(voltagePath) - also - int(asked)) <= 2);
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
		window->grabWindow().save(shots + QStringLiteral("/qml-plots.png"));

	// Another number and another state, as they change.
	config.mode = Mode::Run;
	voltage = 250;
	CHECK(await([&] { return first.latest(voltagePath) == QVariant(250.0) && first.stateText(modePath, first.latest(modePath)) == QStringLiteral("Run"); }));

	// The curves are the program's: none is taken off by hand, its look may be
	// changed, and stays until the program gives another.
	CHECK(!named(plain, QStringLiteral("plotChipRemove"))->isVisible() && !named(plain, QStringLiteral("plotDrop"))->isEnabled());
	CHECK(second.setAppearance(gainPath, QStringLiteral("#ff0000"), 2, 0));
	window->setProperty("shown", QStringList({modePath, voltagePath, QStringLiteral("device/Config.gain")}));
	CHECK(await([&] { return first.count(gainPath) > 2; }) && first.plotted() == QStringList({voltagePath, modePath, gainPath}));
	CHECK(second.multiplier(gainPath) == 2 && second.color(gainPath) == QStringLiteral("#ff0000"));
	window->setProperty("tenfold", 5);
	CHECK(second.multiplier(gainPath) == 5 && second.color(gainPath).isEmpty());
	window->setProperty("shown", QStringList({voltagePath}));
	CHECK(first.plotted() == QStringList({voltagePath}));

	// What cannot be drawn is said; the rest is.
	window->setProperty("shown", QStringList({voltagePath, QStringLiteral("measure/Volts")}));
	CHECK(await([&] { return plain->property("problem") == QStringLiteral("This device has no measure/Volts."); }));
	CHECK(graph->property("message") == plain->property("problem"));
	QStringList many;
	for (int at = 0; at < 20; ++at)
		many.append(QStringLiteral("data/Samples[%1]").arg(at));
	window->setProperty("shown", many);
	CHECK(plain->property("problem") == QStringLiteral("20 curves are declared; a plot draws 16.") && first.plotted().size() == 16);
	window->setProperty("shown", QStringList({voltagePath}));
	CHECK(await([&] { return plain->property("problem").toString().isEmpty(); }));

	// The device gone and back: a gap, and on.
	const auto had = first.count(voltagePath);
	CHECK(had > 10);
	device.listener.disconnectClient();
	CHECK(await([&] { return !first.watched(voltagePath); }) && !first.pauses().empty() && !first.pauses().back().toNs);
	CHECK(await([&] { return !session.connected() && !session.connecting(); }) && session.open());
	CHECK(await([&] { return first.count(voltagePath) > had + 3; }) && first.pauses().back().toNs && first.watched(voltagePath));
	// Nobody left who shows it: nobody asks.
	window->setProperty("shown", QStringList{});
	dressed->setProperty("session", QVariant::fromValue<ux::TelemetrySession*>(nullptr));
	window->property("volts").value<ux::TelemetryField*>()->setPath({});
	QTest::qWait(200);
	const auto quiet = voltageReads;
	QTest::qWait(300);
	CHECK(voltageReads == quiet && second.plotted().size() == 2);
}

// The controls a widget of one's own is made of, in the panels' style: worked by
// the keyboard, no target lower than a control, and a picture of them all.
// A combo box that says no width is as wide as its words: in a row as programs write
// one, whatever is chosen or typed. ("Netw" and "1152" stood where Network and 115200 were.)
void combosFit()
{
	QQmlApplicationEngine engine;
	engine.loadData(R"(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
TelemetryWindow {
    width: 1200; height: 120; visible: true
    RowLayout {
        ComboBox { objectName: "words"; model: ["Network", "Serial port"] }
        TextField { text: "127.0.0.1" }
        ComboBox { objectName: "shown"; model: []; displayText: currentIndex < 0 ? "Choose a port" : currentText }
        ComboBox { objectName: "typed"; editable: true; model: [9600, 115200, 921600]; editText: "115200" }
        ComboBox { objectName: "chosen"; editable: true; model: ["9600", "115200", "1000000"]; currentIndex: 1 }
        ComboBox { objectName: "short"; model: ["1", "16"] }
    }
}
)", QUrl(QStringLiteral("qrc:/combos.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(window);
	QTest::qWait(150);
	bool whole = true;
	const auto look = [&](const char* name) -> QQuickItem& {
		auto* box = named(window->contentItem(), QLatin1String(name));
		CHECK(box);
		auto* text = box->property("contentItem").value<QQuickItem*>();
		CHECK(text);
		const auto words = text->property("text").toString();
		const auto wide = text->property("contentWidth").toDouble();
		std::fprintf(stderr, "combo %s: '%s' takes %.1f of %.1f px\n", name, qPrintable(words), wide, text->width());
		whole = whole && !words.isEmpty() && wide > 0 && wide <= text->width();
		return *box;
	};
	const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS");
	if (!shots.isEmpty())
		CHECK(window->grabWindow().save(shots + QStringLiteral("/combos.png")));
	for (const auto* name : {"words", "shown", "typed", "chosen", "short"})
		(void)look(name);
	look("words").setProperty("currentIndex", 1);
	look("chosen").setProperty("currentIndex", 2);
	QTest::qWait(100);
	(void)look("words");
	(void)look("chosen");
	CHECK(whole);
}

void controlsOfTheStyle()
{
	QQmlApplicationEngine engine;
	engine.loadData(R"(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
TelemetryWindow {
    id: window
    width: 760; height: 520; visible: true
    component Set: GroupBox {
        id: set
        Layout.fillWidth: true
        Layout.fillHeight: true
        property string prefix: ""
        ColumnLayout {
            anchors.fill: parent
            spacing: Type.groupSpacing
            Switch { objectName: set.prefix + "switch"; text: "Pump" }
            Switch { text: "Fan"; checked: true }
            RowLayout {
                RadioButton { objectName: set.prefix + "radioA"; text: "Local"; checked: true }
                RadioButton { objectName: set.prefix + "radioB"; text: "Remote" }
            }
            Slider { objectName: set.prefix + "slider"; from: 0; to: 100; stepSize: 10; value: 40; Layout.fillWidth: true }
            RangeSlider { objectName: set.prefix + "range"; from: 0; to: 100; stepSize: 10; first.value: 20; second.value: 70; Layout.fillWidth: true }
            ProgressBar { objectName: set.prefix + "progress"; value: 0.6; Layout.fillWidth: true }
            ProgressBar { indeterminate: true; Layout.fillWidth: true }
            RowLayout {
                Dial {
                    objectName: set.prefix + "dial"
                    from: 0; to: 100; stepSize: 10; value: 60
                    Label { anchors.centerIn: parent; text: Math.round(parent.value) + " %" }
                }
                Slider { orientation: Qt.Vertical; value: 0.3; Layout.fillHeight: true }
                RangeSlider { orientation: Qt.Vertical; first.value: 0.2; second.value: 0.8; Layout.fillHeight: true }
                TextArea { objectName: set.prefix + "area"; placeholderText: "Notes"; Layout.fillWidth: true; Layout.fillHeight: true }
            }
        }
    }
    RowLayout {
        anchors.fill: parent
        anchors.margins: Type.groupSpacing
        spacing: Type.groupSpacing
        Set { title: "Motor" }
        Set { title: "Not now"; enabled: false; prefix: "off-" }
    }
}
)", QUrl(QStringLiteral("qrc:/style.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(window);
	QTest::qWait(150);
	const auto item = [&](const char* name) -> QQuickItem& {
		auto* found = named(window->contentItem(), QLatin1String(name));
		CHECK(found);
		return *found;
	};
	const auto press = [&](const char* name, Qt::Key key) {
		item(name).forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(window, key);
	};
	for (const auto* name : {"switch", "radioA", "slider", "range"})
		CHECK(item(name).height() >= 24);
	press("switch", Qt::Key_Space);
	CHECK(item("switch").property("checked").toBool());
	press("radioB", Qt::Key_Space);
	CHECK(item("radioB").property("checked").toBool() && !item("radioA").property("checked").toBool());
	press("slider", Qt::Key_Right);
	CHECK(item("slider").property("value").toDouble() == 50);
	press("dial", Qt::Key_Up);
	CHECK(item("dial").property("value").toDouble() == 70);
	item("area").forceActiveFocus(Qt::TabFocusReason);
	for (const char key : {'t', 'w', 'o'})
		QTest::keyClick(window, key);
	QTest::keyClick(window, Qt::Key_Return);
	for (const char key : {'l', 'i', 'n', 'e', 's'})
		QTest::keyClick(window, key);
	CHECK(item("area").property("text") == QStringLiteral("two\nlines"));
	// A disabled one takes nothing.
	CHECK(!item("off-switch").isEnabled() && !item("off-dial").isEnabled());
	item("switch").forceActiveFocus(Qt::TabFocusReason);
	QTest::qWait(200);
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty()) {
		window->grabWindow().save(shots + QStringLiteral("/style.png"));
		item("dial").forceActiveFocus(Qt::TabFocusReason);
		QTest::qWait(100);
		window->grabWindow().save(shots + QStringLiteral("/style-dial.png"));
	}
}

// What a state of a control is told by: the focus of a button in the accent's colour, a check box that cannot be
// ticked, and the whole name of a tab that has a count.
void statesOfTheStyle()
{
	// Letters of a fraction of a pixel, as a screen of 150 % has them.
	const auto font = QGuiApplication::font();
	auto fine = font;
	fine.setHintingPreference(QFont::PreferNoHinting);
	QGuiApplication::setFont(fine);
	QQmlApplicationEngine engine;
	engine.loadData(R"(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
TelemetryWindow {
    id: window
    width: 640; height: 400; visible: true
    ColumnLayout {
        x: 12; y: 12
        RowLayout {
            Button { objectName: "plain"; text: "Browse" }
            Button { objectName: "accented"; text: "Create"; highlighted: true }
            Button { objectName: "checked"; text: "Quick"; checkable: true; checked: true }
        }
        RowLayout {
            CheckBox { objectName: "box"; text: "Take the Fields"; checked: true }
            CheckBox { objectName: "off-box"; text: "Take the Fields"; checked: true; enabled: false }
            CheckBox { objectName: "off-part"; text: "Take the Fields"; tristate: true; checkState: Qt.PartiallyChecked; enabled: false }
        }
        Repeater {
            model: ["Your programs", "Problems", "Log", "Watchlist", "Device files", "Transfers", "Your own Qt programs"]
            Row {
                id: row
                required property string modelData
                spacing: 6
                Repeater {
                    model: [1, 4, 12, 27, 118]
                    TabButton { required property int modelData; objectName: "tab"; text: row.modelData + " " + modelData; checked: modelData === 4; autoExclusive: false; width: implicitWidth }
                }
            }
        }
    }
}
)", QUrl(QStringLiteral("qrc:/states.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	const auto item = [&](const char* name) -> QQuickItem& {
		auto* found = named(window->contentItem(), QLatin1String(name));
		CHECK(found);
		return *found;
	};
	const auto pictured = [&](const char* name) {
		QTest::qWait(120);
		const auto whole = window->grabWindow();
		const auto place = item(name).mapRectToScene(item(name).boundingRect());
		const auto scale = double(whole.width()) / window->width();
		return whole.copy(QRectF(place.topLeft() * scale, place.size() * scale).toAlignedRect());
	};
	const auto light = [](QRgb colour) {
		const auto part = [](int value) {
			const double c = value / 255.0;
			return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
		};
		return 0.2126 * part(qRed(colour)) + 0.7152 * part(qGreen(colour)) + 0.0722 * part(qBlue(colour));
	};
	const auto contrast = [&](QRgb a, QRgb b) {
		const auto x = light(a), y = light(b);
		return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
	};
	// Focus is a frame that is told from what was there: at least two lines round the button, 3:1.
	for (const auto* name : {"plain", "accented", "checked"}) {
		item("box").forceActiveFocus(Qt::MouseFocusReason);
		const auto rest = pictured(name);
		item(name).forceActiveFocus(Qt::TabFocusReason);
		const auto focused = pictured(name);
		CHECK(rest.size() == focused.size());
		int seen = 0;
		for (int y = 0; y < rest.height(); ++y)
			for (int x = 0; x < rest.width(); ++x)
				seen += contrast(rest.pixel(x, y), focused.pixel(x, y)) >= 3;
		std::printf("  focus of \"%s\": %d of %d pixels\n", name, seen, rest.width() * rest.height());
		CHECK(seen >= 2 * (rest.width() + rest.height()));
	}
	// The words, the frame and the mark: all quieter, as a radio button's.
	const auto brightest = [&](const char* name) {
		const auto image = pictured(name);
		double most = 0;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
				most = std::max(most, light(image.pixel(x, y)));
		return most;
	};
	const double on = brightest("box"), off = brightest("off-box"), part = brightest("off-part");
	std::printf("  a check box: %.2f, one that cannot be ticked: %.2f, partly: %.2f\n", on, off, part);
	CHECK(off < on / 2 && part < on / 2);
	unsigned tabs = 0;
	const std::function<void(QQuickItem*)> look = [&](QQuickItem* parent) {
		for (auto* child : parent->childItems()) {
			if (child->property("truncated").toBool())
				std::printf("  cut: %s\n", qUtf8Printable(child->property("text").toString()));
			CHECK(!child->property("truncated").toBool());
			tabs += child->objectName() == QLatin1String("tab");
			look(child);
		}
	};
	look(window->contentItem());
	CHECK(tabs == 35);
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty()) {
		item("accented").forceActiveFocus(Qt::TabFocusReason);
		QTest::qWait(100);
		window->grabWindow().save(shots + QStringLiteral("/style-states.png"));
	}
	QGuiApplication::setFont(font);
}

// A whole array, read at once for everyone, and its pictures.
void arrays()
{
	Device device;
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("port"), int(device.listener.port())}});
	engine.loadData(R"(
import QtQuick
import QtQuick.Layouts
import Telemetry
TelemetryWindow {
    id: window
    width: 900; height: 560; visible: true
    property alias port: dev.port
    property TelemetrySession dev: TelemetrySession { id: dev }
    property TelemetryArray wave: TelemetryArray { session: dev; path: "scope/Samples"; interval: 100 }
    property TelemetryArray again: TelemetryArray { session: dev; path: "scope/Samples"; interval: 400 }
    property TelemetryArray lines: TelemetryArray { session: dev; path: "scope/Spectrum"; interval: 200 }
    property TelemetryArray wrong: TelemetryArray { session: dev }
    property real sum: wave.count > 10 ? wave.values[1] + wave.values.length : 0
    ColumnLayout {
        anchors.fill: parent
        TelemetryArrayPlot {
            objectName: "scope"
            Layout.fillWidth: true; Layout.fillHeight: true
            array: window.wave; step: 1 / 31250; stepUnit: "s"
        }
        TelemetryArrayPlot {
            objectName: "spectrum"
            Layout.fillWidth: true; Layout.fillHeight: true
            array: window.lines; step: 50; stepUnit: "Hz"; form: TelemetryArrayPlot.Bars; curveColor: "#56c8a0"
        }
    }
}
)", QUrl(QStringLiteral("qrc:/arrays.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(window);
	auto& session = *window->property("dev").value<ux::TelemetrySession*>();
	const auto array = [&](const char* name) -> ux::TelemetryArray& { return *window->property(name).value<ux::TelemetryArray*>(); };
	auto &wave = array("wave"), &again = array("again"), &lines = array("lines"), &wrong = array("wrong");
	auto* scope = named(window->contentItem(), QStringLiteral("scope"));
	auto* spectrum = named(window->contentItem(), QStringLiteral("spectrum"));
	CHECK(scope && spectrum);
	CHECK(await([&] { return wave.problem() == QStringLiteral("No device is connected."); }) && !wave.available() && wave.count() == 0);
	CHECK(named(scope, QStringLiteral("arrayProblem"))->isVisible());

	CHECK(session.open() && await([&] { return wave.available() && again.available() && lines.available(); }));
	CHECK(wave.count() == 4000 && wave.unit() == QStringLiteral("V") && lines.count() == 64 && lines.unit() == QStringLiteral("mV"));
	CHECK(wave.values()[1234] == 9.0 && std::abs(wave.values()[250] - 3) < 1e-5 && lines.values()[10] == 800);
	CHECK(window->property("sum").toDouble() > 4000 && !named(scope, QStringLiteral("arrayProblem"))->isVisible());
	// Once for both that want it, at the shorter interval; a frame is one answer.
	QTest::qWait(150);
	const auto before = scopeReads;
	unsigned heard = 0, also = 0;
	QObject::connect(&wave, &ux::TelemetryArray::valuesChanged, &wave, [&heard] { ++heard; });
	QObject::connect(&again, &ux::TelemetryArray::valuesChanged, &again, [&also] { ++also; });
	QTest::qWait(1000);
	const auto asked = scopeReads - before;
	CHECK(asked >= 4 && asked <= 11 && heard == also && heard >= 4);
	// (The next answer may be on its way.)
	CHECK(await([&] { return wave.values()[0] == double(frames); }) && again.values() == wave.values());

	// The picture: the axis round the spike and not shaken by its going; the
	// cursor by the keyboard, its place in the unit that reads best.
	auto& view = *qobject_cast<ux::TelemetryArrayView*>(named(scope, QStringLiteral("arrayView")));
	frames = 0; // its first sample counts up, and would widen the axis
	CHECK(await([&] { return view.axisLow() <= -3 && view.axisHigh() >= 9; }));
	const auto high = view.axisHigh();
	spike = 0;
	CHECK(await([&] { return wave.values()[1234] == 0; }) && view.axisHigh() == high);
	spike = 9;
	scope->forceActiveFocus(Qt::TabFocusReason);
	QTest::keyClick(window, Qt::Key_Home);
	CHECK(scope->property("cursor").toInt() == 0 && view.cursorText().startsWith(QStringLiteral("0 ms \u00b7 ")) && view.cursorText().endsWith(QStringLiteral(" V")));
	QTest::keyClick(window, Qt::Key_End);
	CHECK(scope->property("cursor").toInt() == 3999 && view.cursorText().startsWith(QStringLiteral("127.968 ms")));
	QTest::keyClick(window, Qt::Key_Escape);
	CHECK(scope->property("cursor").toInt() == -1 && view.cursorText().isEmpty());
	auto& bars = *qobject_cast<ux::TelemetryArrayView*>(named(spectrum, QStringLiteral("arrayView")));
	CHECK(bars.axisLow() == 0 && bars.axisHigh() == 1000 && bars.indexAt(0) == 0 && bars.indexAt(1e6) == 63);
	spectrum->setProperty("cursor", 10);
	// On an axis in kHz a line under one kHz is said in Hz, and one over it as the axis has it.
	CHECK(bars.cursorText() == QStringLiteral("500 Hz \u00b7 800 mV"));
	spectrum->setProperty("cursor", 63);
	CHECK(bars.cursorText().startsWith(QStringLiteral("3.15 kHz")));
	// A unit that takes no prefix, or has one, gets none.
	for (const char* unit : {"rpm", "ms", "%", "min"}) {
		spectrum->setProperty("stepUnit", QString::fromLatin1(unit));
		CHECK(bars.cursorText().startsWith(QStringLiteral("3150 ") + QLatin1String(unit) + u' '));
	}
	spectrum->setProperty("stepUnit", QStringLiteral("Hz"));
	CHECK(await([&] { return wave.values()[1234] == 9; }));
	scope->setProperty("cursor", 1234);
	QTest::qWait(100);
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
		window->grabWindow().save(shots + QStringLiteral("/qml-arrays.png"));

	// A span or a first place that the double's spacing swallows: the ticks end, the
	// window is not frozen. (Before: the loop stepped by less than the double's
	// spacing and never returned.)
	{
		const auto first = view.first(), step = view.step();
		view.setFrom(1e17);
		view.setTo(1e17 + 16);
		CHECK(view.indexAt(0) == 0);
		view.setFrom({});
		view.setTo({});
		view.setFirst(1e20);
		view.setStep(1 / 31250.0);
		CHECK(!window->grabWindow().isNull());
		view.setFirst(first);
		view.setStep(step);
	}

	// Moved to another path whose count of readings is the same: the numbers are
	// another's, and are told. Two begun together, read once each, are in step.
	{
		ux::TelemetryArray first, second;
		for (auto* each : {&first, &second}) {
			each->setSession(&session);
			each->setInterval(60000);
		}
		first.setPath(QStringLiteral("scope/First"));
		second.setPath(QStringLiteral("scope/Second"));
		CHECK(await([&] { return first.available() && second.available(); }));
		CHECK(first.values().first() == 1 && second.values().first() == 2 && first.count() == second.count());
		unsigned told = 0;
		QObject::connect(&first, &ux::TelemetryArray::valuesChanged, &first, [&told] { ++told; });
		first.setPath(QStringLiteral("scope/Second"));
		CHECK(first.values().first() == 2 && told == 1);
		// Back to one nobody reads now: its entry is new, with nothing yet.
		first.setPath(QStringLiteral("scope/First"));
		CHECK(first.values().isEmpty() && told == 2);
	}

	// Paths that name no array of numbers, each for its own reason.
	const auto why = [&](const char* path) {
		wrong.setPath(QLatin1String(path));
		CHECK(await([&] { return !wrong.problem().isEmpty(); }) && !wrong.available());
		return wrong.problem();
	};
	CHECK(why("scope/None") == QStringLiteral("This device has no scope/None."));
	CHECK(why("device/Config") == QStringLiteral("device/Config is no array of numbers."));
	CHECK(why("control/Go") == QStringLiteral("control/Go is called, not read."));
	// Destroyed by the handler that hears of its reading, and the device gone.
	auto brief = std::make_unique<ux::TelemetryArray>();
	QObject::connect(brief.get(), &ux::TelemetryArray::valuesChanged, brief.get(), [&brief] { brief.reset(); });
	brief->setSession(&session);
	brief->setPath(QStringLiteral("scope/Samples"));
	CHECK(await([&] { return !brief; }));
	device.listener.disconnectClient();
	CHECK(await([&] { return !wave.available(); }) && wave.problem() == QStringLiteral("No device is connected.") && wave.count() == 4000);
	CHECK(await([&] { return !session.connected() && !session.connecting(); }) && session.open());
	CHECK(await([&] { return wave.available(); }) && wave.problem().isEmpty());
	for (auto* each : {&wave, &again})
		each->setPath({});
	QTest::qWait(150);
	const auto quiet = scopeReads;
	QTest::qWait(300);
	CHECK(scopeReads == quiet && wave.count() == 0);
}

// A connection kept by the program, with nobody there: made when the device
// comes, made again when it went, and not once it is closed.
void kept()
{
	quint16 port = 0;
	{
		Device device;
		port = device.listener.port();
	}
	ux::TelemetrySession session;
	ux::TelemetryField volts;
	volts.setSession(&session);
	volts.setPath(QStringLiteral("measure/Voltage"));
	session.setPort(port);
	session.setReconnectInterval(60);
	unsigned tries = 0;
	// Once there is a reason it stays said, also while the next attempt runs.
	unsigned silent = 0;
	bool known = false;
	const auto counting = QObject::connect(&session, &ux::TelemetrySession::stateChanged, &session, [&] {
		tries += session.connecting();
		known |= !session.problem().isEmpty();
		silent += known && session.problem().isEmpty();
	});
	// Nobody answers yet: tried again and again, and why is said.
	// (Windows takes two seconds to refuse a port nobody listens on.)
	CHECK(session.open() && await([&] { return tries >= 3; }, 30000) && !session.connected());
	CHECK(await([&] { return !session.problem().isEmpty(); }));
	std::fprintf(stderr, "tried %u times: %u changes without the reason\n", tries, silent);
	CHECK(silent == 0 && QObject::disconnect(counting));
	auto device = std::make_unique<Device>(port);
	CHECK(await([&] { return session.connected() && volts.available(); }) && session.problem().isEmpty());
	for (int time = 0; time < 3; ++time) {
		device->listener.disconnectClient();
		CHECK(await([&] { return !session.connected(); }));
		CHECK(await([&] { return session.connected() && volts.available(); }));
	}
	// The device itself gone, and another start of it.
	device.reset();
	CHECK(await([&] { return !session.connected(); }));
	device = std::make_unique<Device>(port);
	CHECK(await([&] { return session.connected() && volts.available(); }));
	// Closed is closed; off, one that ends stays ended.
	session.close();
	CHECK(await([&] { return !session.connected(); }));
	QTest::qWait(250);
	CHECK(!session.connected() && !session.connecting());
	CHECK(session.open() && await([&] { return session.connected(); }));
	session.setReconnectInterval(0);
	device->listener.disconnectClient();
	CHECK(await([&] { return !session.connected(); }));
	QTest::qWait(250);
	CHECK(!session.connected() && !session.connecting());
	// Asked for while it is missing: made then.
	session.setReconnectInterval(30);
	CHECK(await([&] { return session.connected(); }));
}
} // namespace

// A run of the Batch keeps the value of every item it read, whatever its later
// items do; a change made elsewhere makes the values old and keeps them.
void runs()
{
	config = {};
	climbing = true;
	// Room for the longest reply a Batch of this library takes.
	const auto held_ = std::make_unique<DeviceOf<70000>>();
	auto& device = *held_;
	QQmlApplicationEngine engine;
	QQmlComponent component(&engine);
	component.setData("import Telemetry\nTelemetrySession {}", QUrl(QStringLiteral("qrc:/runs.qml")));
	std::unique_ptr<QObject> made(component.create());
	auto* session = qobject_cast<ux::TelemetrySession*>(made.get());
	CHECK(session);
	session->setPort(int(device.listener.port()));
	session->setAllowChanges(true);
	CHECK(session->open() && await([&] { return session->connected(); }));
	auto& provider = *session->provider();
	provider.setAllowMutations(true);
	CHECK(await([&] { return provider.batchSupported() && endpoint(provider.endpoints(), QStringLiteral("device/Reset")).isValid(); }));

	const auto items = [&] { return provider.batchItems(); };
	const auto role = [&](int row, const char* name) {
		return items()->index(row, 0).data(items()->roleNames().key(name, -1));
	};
	const auto add = [&](const char* path, int times = 1) {
		for (int i = 0; i < times; ++i)
			CHECK(provider.addBatchPaths({QLatin1String(path)}).value(QStringLiteral("refused")).toList().isEmpty());
	};
	const auto run = [&](const std::function<bool()>& start) {
		CHECK(start());
		CHECK(await([&] { return !provider.batchPending() && !provider.busy(); }));
		QTest::qWait(30);
	};
	// The item's value as its pane shows it, and whether it is old there.
	struct Shown {
		QString text, status;
		bool old = false;
	};
	const auto pane = [&](int row) {
		CHECK(provider.selectBatch(row));
		QTest::qWait(10);
		auto* item = provider.batchItem();
		auto* values = item->property("values").value<QAbstractItemModel*>();
		CHECK(values && values->rowCount() > 0);
		return Shown{values->index(0, 0).data(values->roleNames().key("editorText", -1)).toString(),
		             item->property("status").toMap().value(QStringLiteral("text")).toString(),
		             values->property("stale").toBool()};
	};
	const auto held = [&](const std::vector<int>& rows) {
		for (const int row : rows)
			if (!role(row, "hasValue").toBool())
				std::fprintf(stderr, "item %d of %d holds no value: %s\n", row + 1, items()->rowCount(),
				             qPrintable(role(row, "outcome").toString()));
		for (const int row : rows)
			CHECK(role(row, "hasValue").toBool() && !role(row, "old").toBool());
	};

	// Runs of one, two and three transfers: every read item's value stays.
	for (const auto& [count, transfers] : std::vector<std::pair<int, int>>{{31, 1}, {32, 1}, {33, 2}, {64, 2}, {65, 3}}) {
		CHECK(provider.batchCount() == 0 || provider.clearBatch());
		add("measure/Voltage", count - 1);
		add("device/Reset");
		CHECK(provider.batchTransfers().size() == transfers);
		run([&] { return provider.executeBatch(); });
		std::vector<int> reads;
		for (int row = 0; row < count - 1; ++row)
			reads.push_back(row);
		held(reads);
	}

	// Read Voltage, Read Serial, a Command, Read Voltage, ... a Command.
	CHECK(provider.clearBatch());
	add("measure/Voltage");
	add("measure/Part", 30);
	add("measure/Serial");
	add("device/Reset");
	add("measure/Voltage");
	add("measure/Part", 30);
	add("device/Reset");
	CHECK(provider.batchCount() == 65 && provider.batchTransfers().size() == 3);
	run([&] { return provider.executeBatch(); });
	held({0, 31, 33, 34, 63});
	const auto first = pane(0), serialShown = pane(31), second = pane(33);
	for (const auto& shown : {first, serialShown, second})
		std::printf("pane '%s' old=%d '%s'\n", qPrintable(shown.text), int(shown.old), qPrintable(shown.status));
	CHECK(!first.old && !second.old && !serialShown.old && first.text != second.text);
	CHECK(first.text.toDouble() > 200 && second.text.toDouble() > first.text.toDouble() && serialShown.text == QStringLiteral("18446744073709551615"));
	CHECK(second.status.endsWith(QStringLiteral("in the Batch")));
	// Again from the second transfer: what it does not run keeps its values.
	run([&] { return provider.executeBatchFrom(32); });
	held({0, 31, 33});
	CHECK(pane(0).text == first.text && pane(33).text != second.text && !pane(0).old);

	// A Command elsewhere, from Details: the values stay, old.
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("device/Reset"))));
	CHECK(provider.executeCommand());
	CHECK(await([&] { return !provider.busy(); }));
	QTest::qWait(30);
	CHECK(role(0, "hasValue").toBool() && role(33, "hasValue").toBool() && role(0, "old").toBool());
	const auto after = pane(0);
	CHECK(after.text == first.text && after.old && after.status.endsWith(QStringLiteral("the device may have changed since")));

	// A stop: the values read before it stay, the rest is not sent.
	CHECK(provider.clearBatch());
	add("measure/Voltage");
	add("control/Start");
	add("measure/Part", 31);
	run([&] { return provider.executeBatch(); });
	held({0});
	CHECK(role(32, "outcome").toString() == QStringLiteral("Not sent"));
	CHECK(pane(32).status == QStringLiteral("Not sent \u00b7 the run stopped at item 2"));
	run([&] { return provider.executeBatchFrom(32); });
	held({0, 32});

	// The reply's bytes, not the count, end a transfer.
	CHECK(provider.clearBatch());
	add("measure/Voltage");
	add("scope/First");
	add("scope/Second");
	add("scope/Samples");
	add("scope/First");
	add("scope/Second");
	add("measure/Voltage");
	add("device/Reset");
	std::printf("limits %s transfers %d\n",
	            qPrintable(QString::fromUtf8(QJsonDocument::fromVariant(provider.batchLimits()).toJson(QJsonDocument::Compact))),
	            int(provider.batchTransfers().size()));
	CHECK(provider.batchTransfers().size() > 1);
	run([&] { return provider.executeBatch(); });
	held({0, 1, 2, 3, 4, 5, 6});
	climbing = false;
	voltage = 230.5F;
}

// A session of its own over a device, with its panels' provider.
struct Bench {
	DeviceOf<70000> device;
	QQmlApplicationEngine engine;
	std::unique_ptr<QObject> made;
	ux::TelemetrySession* session = nullptr;
	ux::DynamicConfiguratorProvider* provider = nullptr;

	Bench()
	{
		QQmlComponent component(&engine);
		component.setData("import Telemetry\nTelemetrySession {}", QUrl(QStringLiteral("qrc:/bench.qml")));
		made.reset(component.create());
		session = qobject_cast<ux::TelemetrySession*>(made.get());
		CHECK(session);
		session->setPort(int(device.listener.port()));
		session->setAllowChanges(true);
		CHECK(session->open() && await([&] { return session->connected(); }));
		provider = session->provider();
		provider->setAllowMutations(true);
		CHECK(await([&] { return provider->batchSupported() && endpoint(provider->endpoints(), QStringLiteral("device/Config")).isValid(); }));
		CHECK(!provider->batchCount() || provider->clearBatch());
	}
	bool idle()
	{
		const bool done = await([&] { return !provider->batchPending() && !provider->busy(); });
		QTest::qWait(30);
		return done;
	}
	void close()
	{
		session->close();
		CHECK(await([&] { return !session->connected(); }));
	}
};

// A row's text under a role's name.
QString cellText(const QAbstractItemModel* model, int row, const char* role)
{
	return model && row < model->rowCount() ? model->index(row, 0).data(model->roleNames().key(role, -1)).toString()
	                                        : QStringLiteral("no row");
}

// NU-1: a float reads as it was meant, and alike, wherever it stands: Details,
// the Watchlist, a Batch row, its item's pane and the line Ctrl+C writes.
void floatsAsMeant()
{
	config = {};
	Bench bench;
	auto& provider = *bench.provider;
	const auto same = [](const QString& seen, const char* meant, const char* where) {
		if (seen != QLatin1String(meant))
			std::fprintf(stderr, "%s shows %s for %s\n", where, qPrintable(seen), meant);
		CHECK(seen == QLatin1String(meant));
	};
	CHECK(provider.addWatchPaths({QStringLiteral("measure/Voltage")}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	provider.startWatch();
	const std::pair<float, const char*> cases[] = {
	    {0.2F, "0.2"},          {0.1F, "0.1"},   {229.87F, "229.87"},     {-3.3F, "-3.3"},
	    {100000.0F, "100000"},  {0.0001F, "0.0001"}, {1e-5F, "1e-05"},    {123456789.0F, "123456792"},
	    {2e9F, "2e+09"},        {0.0F, "0"},     {3.4028235e38F, "3.4028235e+38"}, {1.0F / 3, "0.33333334"}};
	for (const auto& [number, meant] : cases) {
		CHECK(QString::fromLatin1(meant).toFloat() == number);
		voltage = number;
		CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("measure/Voltage"))));
		CHECK(provider.refresh() && bench.idle());
		same(cellText(provider.values(), 0, "value"), meant, "Details");
		same(cellText(provider.values(), 0, "editorText"), meant, "Copy value");
		CHECK(await([&] { return cellText(provider.watchlist(), 0, "sampleValue").toFloat() == number; }));
		same(cellText(provider.watchlist(), 0, "shownText"), meant, "The Watchlist");
		CHECK(!provider.batchCount() || provider.clearBatch());
		CHECK(provider.addBatchPaths({QStringLiteral("measure/Voltage"), QStringLiteral("control/Scale value=%1 factor=1").arg(double(number), 0, 'g', 17)})
		          .value(QStringLiteral("added")).toInt() == 2);
		CHECK(provider.executeBatch() && bench.idle());
		same(cellText(provider.batchItems(), 0, "value"), meant, "The Batch row");
		CHECK(provider.batchLines().at(1) == QStringLiteral("control/Scale value=%1 factor=1").arg(QLatin1String(meant)));
		CHECK(provider.selectBatch(0));
		QTest::qWait(10);
		same(cellText(provider.batchItem()->property("values").value<QAbstractItemModel*>(), 0, "value"), meant, "The item's pane");
	}
	provider.stopWatch();
	voltage = 230.5F;
	bench.close();
}

// BA-9: what Ctrl+C copies from a Batch item, the "+" row takes back whole; an
// enum by its name, by its code or by the two together; and a reply's enum has
// its type's name, in the Batch as in Details, before the call and after it.
void batchTakesItsLines()
{
	config = {};
	Bench bench;
	auto& provider = *bench.provider;
	const auto add = [&](const char* line) {
		const auto answer = provider.addBatchPaths({QString::fromUtf8(line)});
		const auto refused = answer.value(QStringLiteral("refused")).toList();
		return refused.isEmpty() ? QString{} : refused.first().toMap().value(QStringLiteral("reason")).toString();
	};
	const auto taken = [&](const char* line, const char* copied) {
		const auto why = add(line);
		const auto last = provider.batchLines().value(provider.batchCount() - 1);
		if (!why.isEmpty() || last != QLatin1String(copied))
			std::fprintf(stderr, "'%s': %s, copied as '%s'\n", line, qPrintable(why), qPrintable(last));
		CHECK(why.isEmpty() && last == QLatin1String(copied));
	};
	const auto refused = [&](const char* line, const char* words) {
		const int before = provider.batchCount();
		const auto why = add(line);
		if (why != QString::fromUtf8(words))
			std::fprintf(stderr, "'%s' is refused with: %s\n", line, qPrintable(why));
		CHECK(why == QString::fromUtf8(words) && provider.batchCount() == before);
	};
	for (const char* mode : {"Run", "1", "Run (1)", "Run(1)", "run (1)", "0x1", "Run (0x01)"})
		taken(qPrintable(QStringLiteral("control/Start rate=0.2 mode=%1 times=3").arg(QLatin1String(mode))),
		      "control/Start rate=0.2 mode=Run (1) times=3");
	taken("control/Start rate=2 times=3 mode=7", "control/Start rate=2 mode=7 (no name) times=3");
	taken("control/Start rate=2 mode=7 (no name) times=3", "control/Start rate=2 mode=7 (no name) times=3");
	taken("control/Start mode=Fault (2)", "control/Start rate=0 mode=Fault (2) times=0");
	// A code that is not the name's, and no name of the type's.
	refused("control/Start rate=2 mode=Run (2) times=3", "mode: Run is 1, not 2.");
	refused("control/Start mode=Run (x)", "mode: Run is 1, not x.");
	CHECK(add("control/Start mode=Walk (1) times=3").contains(QStringLiteral("Walk")));
	CHECK(add("control/Start mode=Walk").contains(QStringLiteral("Walk")));
	// An enum alone, codes past what a double holds, and a Field written whole.
	taken("measure/Choice = Odd (9007199254740993)", "measure/Choice = Odd (9007199254740993)");
	taken("measure/Choice = Last", "measure/Choice = Last (18446744073709551615)");
	taken("measure/Choice = 18446744073709551615", "measure/Choice = Last (18446744073709551615)");
	taken("measure/Choice = 5 (no name)", "measure/Choice = 5 (no name)");
	taken("device/Config gain=0.2 enabled=false mode=Fault (2)", "device/Config gain=0.2 enabled=false mode=Fault (2)");
	// The rest of what a line can hold.
	taken("control/Scale value=NaN factor=-Infinity", "control/Scale value=NaN factor=-Infinity");
	taken("control/Scale value=-0 factor=3.4028235e+38", "control/Scale value=-0 factor=3.4028235e+38");
	taken("measure/Voltage", "measure/Voltage");

	const auto copied = provider.batchLines();
	CHECK(provider.batchCount() == copied.size() && copied.size() > 10);
	CHECK(provider.clearBatch());
	const auto pasted = provider.addBatchPaths(copied);
	CHECK(pasted.value(QStringLiteral("refused")).toList().isEmpty() && provider.batchLines() == copied);

	// The reply's types, row by row, with the shape and with the answer.
	const auto types = [](QAbstractItemModel* rows) {
		QStringList out;
		const auto root = rows->index(0, 0);
		if (rows->canFetchMore(root))
			rows->fetchMore(root);
		const auto parent = rows->rowCount(root) ? root : QModelIndex{};
		for (int row = 0; row < rows->rowCount(parent); ++row)
			out << rows->index(row, 0, parent).data(rows->roleNames().key("typeText", -1)).toString();
		return out.join(QLatin1Char(' '));
	};
	CHECK(provider.clearBatch() && add("control/Scale value=2 factor=3").isEmpty() && add("measure/Part").isEmpty());
	CHECK(provider.selectBatch(0));
	QTest::qWait(10);
	const auto responses = [&] { return provider.batchItem()->property("responses").value<QAbstractItemModel*>(); };
	const auto values = [&] { return provider.batchItem()->property("values").value<QAbstractItemModel*>(); };
	const auto shape = types(responses());
	CHECK(shape == QStringLiteral("f32 Mode u64"));
	CHECK(provider.executeBatch() && bench.idle());
	CHECK(provider.selectBatch(0));
	QTest::qWait(10);
	if (types(responses()) != shape)
		std::fprintf(stderr, "The reply's types were '%s', are '%s'\n", qPrintable(shape), qPrintable(types(responses())));
	CHECK(types(responses()) == shape);
	CHECK(provider.selectBatch(1));
	QTest::qWait(10);
	CHECK(types(values()) == QStringLiteral("Part"));
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("control/Scale"))));
	CHECK(bench.idle() && types(provider.responses()) == shape);
	CHECK(provider.callService() && bench.idle() && types(provider.responses()) == shape);
	bench.close();
}

// DE-2: a Batch row says its request with the units; Ctrl+C, the "+" row's
// form and BatchItemDetails::line() stay bare; the row's line typed into "+"
// makes the same request; the item's pane stands still when the reply arrives
// and copies a value bare.
void batchUnits()
{
	config = {};
	const auto held_ = std::make_unique<DeviceOf<70000>>();
	auto& device = *held_;
	QQmlApplicationEngine engine;
	QQmlComponent component(&engine);
	component.setData("import Telemetry\nTelemetrySession {}", QUrl(QStringLiteral("qrc:/units.qml")));
	std::unique_ptr<QObject> made(component.create());
	auto* session = qobject_cast<ux::TelemetrySession*>(made.get());
	CHECK(session);
	session->setPort(int(device.listener.port()));
	session->setAllowChanges(true);
	CHECK(session->open() && await([&] { return session->connected(); }));
	auto& provider = *session->provider();
	provider.setAllowMutations(true);
	CHECK(await([&] { return provider.batchSupported() && endpoint(provider.endpoints(), QStringLiteral("control/Scale")).isValid(); }));
	CHECK(!provider.batchCount() || provider.clearBatch());

	const auto add = [&](const QString& line) {
		const auto refused = provider.addBatchPaths({line}).value(QStringLiteral("refused")).toList();
		if (!refused.isEmpty())
			std::fprintf(stderr, "Not added: %s: %s\n", qPrintable(line),
			             qPrintable(refused.first().toMap().value(QStringLiteral("reason")).toString()));
		CHECK(refused.isEmpty());
	};
	const auto line = [&](int row) {
		auto* items = provider.batchItems();
		return items->index(row, 0).data(items->roleNames().key("line", -1)).toString();
	};
	add(QStringLiteral("control/Scale value=1000 factor=1000"));
	CHECK(line(0) == QStringLiteral("value=1000 V  factor=1000 V/V"));
	CHECK(provider.selectBatch(0));

	QQmlComponent window(&engine);
	engine.rootContext()->setContextProperty(QStringLiteral("unitsProvider"), &provider);
	window.setData("import QtQuick\nimport QtQuick.Window\nimport Telemetry.UX\n"
	               "Window { width: 1200; height: 640; visible: true; color: Theme.surfaceWindow\n"
	               "    BatchPanel { anchors.fill: parent; provider: unitsProvider }\n}\n",
	               QUrl(QStringLiteral("qrc:/unitsWindow.qml")));
	std::unique_ptr<QObject> shown(window.create());
	auto* view = qobject_cast<QQuickWindow*>(shown.get());
	if (!view)
		std::fprintf(stderr, "%s\n", qPrintable(window.errorString()));
	CHECK(view);
	QQuickItem* pane = nullptr;
	auto* toggle = named(view->contentItem(), QStringLiteral("batchToggle"));
	CHECK(toggle && toggle->setProperty("checked", true));
	CHECK(await([&] {
		pane = named(view->contentItem(), QStringLiteral("batchItemPane"));
		return pane && pane->isVisible() && pane->width() > 0;
	}));
	QTest::qWait(200);
	// Chosen before the pane was made, the item has each of its values once.
	auto* shownTree = named(pane, QStringLiteral("valueTree"));
	CHECK(shownTree && shownTree->property("rows").toInt() == 2);
	// Every value's cell, unit and column title: where each stands.
	const auto geometry = [&] {
		QStringList out;
		const std::function<void(QQuickItem*)> walk = [&](QQuickItem* item) {
			if (!item->isVisible())
				return;
			const auto name = item->objectName();
			if (name == QStringLiteral("valueCell") || name == QStringLiteral("responseCell") || name == QStringLiteral("valueUnit")
			    || name == QStringLiteral("valueFrame") || name.startsWith(QStringLiteral("tableHeading")))
				out << QStringLiteral("%1 %2 %3").arg(name).arg(item->mapToItem(pane, QPointF{}).x()).arg(item->width());
			for (auto* child : item->childItems())
				walk(child);
		};
		walk(pane);
		out.sort();
		return out;
	};
	const auto before = geometry();
	// Every value cell, of the request and of the reply not yet come, has its unit.
	CHECK(before.filter(QStringLiteral("valueUnit")).size() >= 3);
	CHECK(before.filter(QStringLiteral("valueUnit")).size() == before.filter(QStringLiteral("Cell ")).size());
	CHECK(provider.executeBatch());
	CHECK(await([&] { return !provider.batchPending() && !provider.busy(); }));
	CHECK(provider.selectBatch(0));
	QTest::qWait(200);
	// The reply takes the dash's place: the unit stays, and so do the columns,
	// for the reply's enum keeps its type's name (BA-9).
	const auto after = geometry();
	CHECK(after.filter(QStringLiteral("valueUnit")).size() == after.filter(QStringLiteral("Cell ")).size());
	if (before != after)
		std::fprintf(stderr, "Before: %s\nAfter: %s\n", qPrintable(before.join(QStringLiteral("; "))),
		             qPrintable(after.join(QStringLiteral("; "))));
	CHECK(before == after);
	// The pane's row menu copies the bare value, as Details' does.
	auto* row = named(pane, QStringLiteral("valueRow"));
	CHECK(row);
	CHECK(QMetaObject::invokeMethod(pane, "openMenu", Q_ARG(QVariant, row->property("tree")),
	                                Q_ARG(QVariant, row->property("row")), Q_ARG(QVariant, QVariant(4)),
	                                Q_ARG(QVariant, QVariant(4))));
	QTest::qWait(100);
	auto* copy = pane->findChild<QObject*>(QStringLiteral("detailsCopyValue"));
	CHECK(copy && copy->property("offered").toBool());
	CHECK(QMetaObject::invokeMethod(copy, "triggered"));
	CHECK(QGuiApplication::clipboard()->text() == QStringLiteral("1000"));
	auto* menu = pane->findChild<QObject*>(QStringLiteral("detailsRowMenu"));
	CHECK(menu && QMetaObject::invokeMethod(menu, "close"));
	add(QStringLiteral("device/Config gain=2 enabled=false mode=Idle"));
	CHECK(line(1) == QStringLiteral("gain=2 V/V  enabled=false  mode=Idle (0)"));
	const auto bare = provider.batchLines();
	std::printf("bare '%s'\n", qPrintable(bare.join(QStringLiteral(" | "))));
	CHECK(bare.first() == QStringLiteral("control/Scale value=1000 factor=1000"));
	add(QStringLiteral("control/Scale ") + line(0));
	CHECK(line(2) == line(0) && provider.batchLines().at(2) == bare.first());
	add(QStringLiteral("device/Config ") + line(1));
	CHECK(line(3) == line(1));
	CHECK(provider.selectBatch(0));
	CHECK(provider.batchItem()->property("line").toString() == QStringLiteral("value=1000 factor=1000"));

	const auto shots = qEnvironmentVariable("TELEMETRY_UNITS_SHOTS");
	QTest::qWait(300);
	if (!shots.isEmpty())
		CHECK(view->grabWindow().save(shots + QStringLiteral("/batch.png")));
	session->close();
	CHECK(await([&] { return !session->connected(); }));
}

// DE-4: the first row of every Field's table has the Field's name, a single
// value's as a struct's, in Details and in the Batch's item pane, before a
// read, after it and after a write by the Batch; a screen reader hears it too. The name stands whole
// where there is room, and the columns end where they did when the value
// comes.
void fieldsNameTheirRow()
{
	config = {};
	voltage = 230.5F;
	Bench bench;
	auto& provider = *bench.provider;
	bench.engine.rootContext()->setContextProperty(QStringLiteral("namesProvider"), &provider);
	QQmlComponent window(&bench.engine);
	window.setData("import QtQuick\nimport QtQuick.Window\nimport Telemetry.UX\n"
	               "Window { width: 1400; height: 620; visible: true; color: Theme.surfaceWindow\n"
	               "    EndpointPanel { objectName: \"details\"; width: 460; height: parent.height; provider: namesProvider }\n"
	               "    BatchPanel { x: 480; width: 920; height: parent.height; provider: namesProvider }\n}\n",
	               QUrl(QStringLiteral("qrc:/namesWindow.qml")));
	std::unique_ptr<QObject> shown(window.create());
	auto* view = qobject_cast<QQuickWindow*>(shown.get());
	if (!view)
		std::fprintf(stderr, "%s\n", qPrintable(window.errorString()));
	CHECK(view);
	auto* details = named(view->contentItem(), QStringLiteral("details"));
	auto* toggle = named(view->contentItem(), QStringLiteral("batchToggle"));
	CHECK(details && toggle && toggle->setProperty("checked", true));

	// The top row of a panel's value table, whichever table shows it.
	const auto first = [](QQuickItem* panel) {
		QQuickItem* top = nullptr;
		const std::function<void(QQuickItem*)> walk = [&](QQuickItem* item) {
			if (!item->isVisible())
				return;
			if ((item->objectName() == QStringLiteral("valueRow") || item->objectName() == QStringLiteral("endpointRow")) &&
			    (!top || item->mapToItem(panel, QPointF{}).y() < top->mapToItem(panel, QPointF{}).y()))
				top = item;
			for (auto* child : item->childItems())
				walk(child);
		};
		walk(panel);
		return top;
	};
	struct Row {
		QString name, spoken, ends;
		bool cut = true;
		bool operator==(const Row&) const = default;
	};
	const auto read = [&](QQuickItem* panel) {
		Row out;
		if (auto* row = first(panel)) {
			out.name = row->property("cellName").toString();
			out.spoken = QQmlExpression(qmlContext(row), row, QStringLiteral("Accessible.name")).evaluate().toString();
			if (auto* label = named(row, QStringLiteral("detailCellName")))
				out.cut = label->property("truncated").toBool();
			for (const char* title : {"tableHeadingValue", "tableHeadingRange", "tableHeadingType"})
				if (auto* heading = named(panel, QLatin1String(title)); heading && heading->isVisible())
					out.ends += QStringLiteral("%1 ").arg(heading->mapToItem(panel, QPointF{heading->width(), 0}).x());
		}
		return out;
	};
	const auto shots = qEnvironmentVariable("TELEMETRY_UNITS_SHOTS");
	const auto same = [&](QQuickItem* panel, const QString& path, const char* where) {
		const auto name = path.section(QLatin1Char('/'), -1);
		const auto row = read(panel);
		if (row.name != name || row.spoken != name + QStringLiteral(", Field") || row.cut)
			std::fprintf(stderr, "%s, %s: the first row is '%s', heard as '%s'%s\n", qPrintable(path), where, qPrintable(row.name),
			             qPrintable(row.spoken), row.cut ? ", cut" : "");
		CHECK(row.name == name && row.spoken == name + QStringLiteral(", Field") && !row.cut);
		return row;
	};
	for (const char* field : {"measure/Voltage", "measure/Choice", "measure/Serial", "device/Config", "measure/Samples"}) {
		const auto path = QString::fromLatin1(field);
		// Details, held from reading by itself (the table of the type), and read.
		CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("device/Reset"))) && bench.idle());
		CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), path)));
		CHECK(details->property("readArmed").toBool() && details->setProperty("readArmed", false));
		QTest::qWait(150);
		CHECK(static_cast<ux::ValueModel*>(provider.values())->shape());
		same(details, path, "Details, not read");
		CHECK(provider.refresh() && bench.idle());
		QTest::qWait(150);
		same(details, path, "Details, read");
		// The item's pane, before the Batch has run and after it.
		CHECK(!provider.batchCount() || provider.clearBatch());
		CHECK(provider.addBatchPaths({path}).value(QStringLiteral("added")).toInt() == 1 && provider.selectBatch(0));
		QQuickItem* pane = nullptr;
		CHECK(await([&] {
			pane = named(view->contentItem(), QStringLiteral("batchItemPane"));
			return pane && pane->isVisible() && first(pane);
		}));
		QTest::qWait(150);
		const auto before = same(pane, path, "the Batch's item, not read");
		if (!shots.isEmpty())
			CHECK(view->grabWindow().save(shots + QStringLiteral("/names-%1-before.png").arg(path.section(QLatin1Char('/'), -1))));
		CHECK(provider.executeBatch() && bench.idle() && provider.selectBatch(0));
		QTest::qWait(150);
		const auto after = same(pane, path, "the Batch's item, read");
		if (!shots.isEmpty())
			CHECK(view->grabWindow().save(shots + QStringLiteral("/names-%1.png").arg(path.section(QLatin1Char('/'), -1))));
		if (after.ends != before.ends)
			std::fprintf(stderr, "%s: the columns ended at %s, end at %s\n", field, qPrintable(before.ends), qPrintable(after.ends));
		CHECK(!before.ends.isEmpty() && after.ends == before.ends);
	}
	// A write of one value: the editor's name says whose. The Batch writes
	// it, and Details, with what it had read, keeps the row's name.
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("measure/Choice"))));
	QTest::qWait(150);
	CHECK(bench.idle());
	CHECK(provider.clearBatch() && provider.addBatchPaths({QStringLiteral("measure/Choice = Odd")}).value(QStringLiteral("added")).toInt() == 1);
	CHECK(provider.selectBatch(0));
	QTest::qWait(200);
	auto* pane = named(view->contentItem(), QStringLiteral("batchItemPane"));
	same(pane, QStringLiteral("measure/Choice"), "the Batch's write");
	CHECK(named(pane, QStringLiteral("valueCell"))->property("scalarName").toString() == QStringLiteral("Choice"));
	if (!shots.isEmpty())
		CHECK(view->grabWindow().save(shots + QStringLiteral("/names-write.png")));
	CHECK(provider.executeBatch() && bench.idle());
	QTest::qWait(150);
	CHECK(choice == Ticket::Odd && static_cast<ux::ValueModel*>(provider.values())->shape());
	same(details, QStringLiteral("measure/Choice"), "Details, written by the Batch");
	if (!shots.isEmpty())
		CHECK(view->grabWindow().save(shots + QStringLiteral("/names-written.png")));
	bench.close();
}

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	// The panels' own style, which TelemetryUX::qml brings.
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	if (application.arguments().contains(QStringLiteral("--units"))) {
		floatsAsMeant();
		batchTakesItsLines();
		batchUnits();
		fieldsNameTheirRow();
		std::printf("Qml session units checks=%u warnings=%u\n", checks, warnings);
		return warnings == 0 ? 0 : 1;
	}
	if (application.arguments().contains(QStringLiteral("--crowded"))) {
		crowded();
		std::printf("Qml session crowded checks=%u warnings=%u\n", checks, warnings);
		return warnings == 0 ? 0 : 1;
	}
	if (application.arguments().contains(QStringLiteral("--turns"))) {
		turns();
		std::printf("Qml session turns checks=%u warnings=%u\n", checks, warnings);
		return warnings == 0 ? 0 : 1;
	}
	if (application.arguments().contains(QStringLiteral("--style"))) {
		controlsOfTheStyle();
		statesOfTheStyle();
		std::printf("Qml session style checks=%u warnings=%u\n", checks, warnings);
		return warnings == 0 ? 0 : 1;
	}
	window();
	asked();
	fields();
	permission();
	controls();
	calls();
	sharing();
	turns();
	neverBack();
	givenReadings();
	statuses();
	sessionGone();
	plots();
	combosFit();
	controlsOfTheStyle();
	statesOfTheStyle();
	arrays();
	kept();
	runs();
	floatsAsMeant();
	batchTakesItsLines();
	batchUnits();
	fieldsNameTheirRow();
	quietClose();
	closeOnSilence();
	QTest::qWait(50);
	std::printf("Qml session checks=%u warnings=%u\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}
