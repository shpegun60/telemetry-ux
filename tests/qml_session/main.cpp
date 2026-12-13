// A connection made and owned in QML (S1-B): the example's own window, loaded
// as a program loads it - nothing registered, created or connected from C++ -
// over a device served in this process by the SDK's DeviceListener. The
// connection at start, the panels' work over it, its end and its return, an
// address that names no device, a second set of panels, and the window closed
// while the device is connected. Any QML warning fails the run. MIT.
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/WatchlistModel.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QElapsedTimer>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>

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

struct Config {
	float gain = 1.5F;
	bool enabled = true;
};

float voltage = 230.5F;
Config config{};

telemetry::WriteResult setConfig(const Config& value) noexcept
{
	config = value;
	return telemetry::WriteResult::Applied;
}

Config getConfig() noexcept
{
	return config;
}

constexpr telemetry::Model model{telemetry::group("measure", telemetry::field("Voltage", voltage)),
                                 telemetry::group("device", telemetry::field<&getConfig, &setConfig>("Config"))};

// The device: what a firmware serves, on a port of this computer's.
struct Device {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = 8192, .files = 1, .pushFields = 32}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};

	Device()
	{
		CHECK(identity.set("QML-0001", "Bench", "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen());
	}
};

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
	CHECK(!session->connecting() && session->error().isEmpty() && device.listener.connected());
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
	for (const auto* panel : {"tree", "details", "watchlist", "trend"}) {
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
	CHECK(session->history()->source() == provider.watchlist());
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

	// An address that names no device: why, in words, and it is forgotten
	// with the next attempt.
	session->close();
	CHECK(await([&] { return !session->connected(); }));
	session->setPort(0);
	CHECK(!session->open() && session->error() == QStringLiteral("0 is no port: a port is 1 to 65535."));
	session->setPort(70000);
	CHECK(!session->open() && session->error().startsWith(QStringLiteral("70000 is no port")));
	session->setHost(QStringLiteral("  "));
	session->setPort(int(device.listener.port()));
	CHECK(!session->open() && session->error() == QStringLiteral("No device address is given."));
	auto* label = named(window->contentItem(), QStringLiteral("errorLabel"));
	CHECK(label && label->property("text").toString() == session->error());
	session->setHost(QStringLiteral(" 127.0.0.1 "));
	CHECK(session->open() && await([&] { return session->connected(); }) && session->error().isEmpty());
	// Nobody answers there.
	session->close();
	CHECK(await([&] { return !session->connected(); }));
	{
		// A port that was free a moment ago.
		tcp::DeviceServer<model> unused;
		qt::DeviceListener none{unused};
		CHECK(none.listen());
		session->setPort(int(none.port()));
	}
	CHECK(session->open() && await([&] { return !session->connecting(); }));
	CHECK(!session->connected() && !session->error().isEmpty());

	// The window closed with the device connected: the connection goes with it.
	session->setPort(int(device.listener.port()));
	CHECK(session->open() && await([&] { return session->connected(); }));
	provider.startWatch();
	engine.reset();
	CHECK(await([&] { return !device.listener.connected(); }));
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
	CHECK(!session->connecting() && !session->connected() && session->error().isEmpty() && !device.listener.connected());
	CHECK(session->open() && await([&] { return session->connected(); }));
	// Not allowed by the application: a panel cannot allow it.
	session->provider()->setAllowMutations(true);
	CHECK(!session->provider()->allowMutations());
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	// The panels' own style, which TelemetryUX::qml brings.
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	window();
	asked();
	QTest::qWait(50);
	std::printf("Qml session checks=%u warnings=%u\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}
