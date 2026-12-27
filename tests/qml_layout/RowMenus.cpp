// Every menu of the panels that stands on a row, a chip, a line or a tab (SC-1), over the demo device: opened
// from the keyboard and with the right button, its row taken away while it is open, closed. The window's
// shortcuts work after it, each time. The style is TelemetryDark, whose menus are windows of their own; the
// menus of Qt's own styles are not, and lose nothing. MIT.
#include <Telemetry/UX/DeviceFileTransfers.hpp>
#include <Telemetry/UX/DeviceFilesModel.hpp>
#include <Telemetry/UX/DynamicConfiguratorProvider.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <Telemetry/UX/FileContent.hpp>
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/QtConnectionBinding.hpp>
#include <Telemetry/UX/TelemetryCodecs.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include <telemetry/Telemetry.hpp>
#include <telemetry/descriptor/Descriptor.hpp>
#include "TcpDemoServer.hpp"
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <array>
#include <cstdio>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

namespace menus {
namespace ts = telemetry;
template<int N>
float value() noexcept
{
	return float(N);
}
struct Request {
	float value = 0;
	float factor = 0;
};
struct Reply {
	float result = 0;
};
inline Reply scale(const Request& request) noexcept { return {request.value * request.factor}; }
inline constexpr ts::Model model{
    ts::group("measure", ts::field<&value<1>>("Voltage"), ts::field<&value<2>>("Current"), ts::field<&value<3>>("Power")),
    ts::group("control", ts::field<&value<4>>("Level"), ts::service<&scale>("Scale"))};
inline constexpr ts::descriptor::Descriptor descriptor{model};
inline constexpr auto packed = ts::descriptor::packDescriptor<descriptor>();
// Another device: the first one's rows are not in its tree.
inline constexpr ts::Model otherModel{ts::group("room", ts::field<&value<5>>("Heat"))};
inline constexpr ts::descriptor::Descriptor otherDescriptor{otherModel};
inline constexpr auto otherPacked = ts::descriptor::packDescriptor<otherDescriptor>();
template<class Bytes>
QByteArray bytes(const Bytes& of)
{
	return QByteArray(reinterpret_cast<const char*>(of.data()), qsizetype(of.size()));
}
} // namespace menus

namespace {
namespace ux = telemetry::ux;
int checks = 0, warnings = 0, failed = 0;
#define CHECK(...)                                                                                            \
	do {                                                                                                      \
		++checks;                                                                                             \
		if (!(__VA_ARGS__))                                                                                   \
			throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #__VA_ARGS__);     \
	} while (false)

bool await(const std::function<bool()>& ready, int milliseconds = 5000)
{
	QElapsedTimer clock;
	clock.start();
	while (!ready() && clock.elapsed() < milliseconds)
		QTest::qWait(5);
	return ready();
}
void settle(int rounds = 4)
{
	for (int i = 0; i < rounds; ++i) {
		QTest::qWait(20);
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}
}
QQuickItem* named(QQuickItem* from, const QString& name)
{
	if (!from || !from->isVisible())
		return nullptr;
	// "tableCell_*": the first of a table's cells, which its columns name.
	if (from->width() > 0 && (from->objectName() == name || (name.endsWith(QLatin1Char('*')) && from->objectName().startsWith(name.chopped(1)))))
		return from;
	for (auto* child : from->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}

const char* const window_qml = R"qml(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX
ApplicationWindow {
    id: host
    // Within the offscreen platform's screen, 800 by 800: a menu is moved to be on it.
    x: 0; y: 0; width: 780; height: 720; visible: true
    color: Theme.surfaceWindow
    font.pointSize: Type.body
    property int heard: 0
    property int shown: 0
    property var file: null
    Shortcut { sequence: "Ctrl+J"; onActivated: host.heard++ }
    StackLayout {
        anchors.fill: parent
        currentIndex: host.shown
        WatchlistPanel { objectName: "watch"; provider: menusProvider; collapsible: false }
        EndpointPanel { objectName: "details"; provider: menusProvider }
        BatchPanel { objectName: "batch"; provider: menusProvider }
        EndpointTreePanel { objectName: "tree"; provider: menusProvider }
        TracePlot { objectName: "plot"; provider: menusProvider }
        DeviceFilesPanel { objectName: "files"; files: menusFiles; transfers: menusTransfers }
        FileViewer { objectName: "viewer"; content: host.file }
    }
    // Only the same menu, opened on what is there, gives the window its shortcuts back: after a place that
    // took them, so that the next is judged by itself.
    function heal(menu) { menu.popup(host.contentItem, 1, 1); menu.close() }
}
)qml";
enum Panel { Watch, Details, Batch, Tree, Plot, Files, Viewer };

struct Bench {
	QQuickWindow* window = nullptr;

	QQuickItem* item(const char* name) const
	{
		auto* found = named(window->contentItem(), QString::fromLatin1(name));
		if (!found)
			throw std::runtime_error(std::string("not shown: ") + name);
		return found;
	}
	QVariant js(QObject* scope, const char* code) const
	{
		QQmlExpression expression(qmlContext(scope), scope, QString::fromLatin1(code));
		const auto value = expression.evaluate();
		if (expression.hasError())
			throw std::runtime_error(expression.error().toString().toStdString());
		return value;
	}
	void show(Panel panel) const
	{
		window->setProperty("shown", int(panel));
		settle();
	}
	void key(Qt::Key key, Qt::KeyboardModifiers with = {}) const { QTest::keyClick(window, key, with); }
	void right(QQuickItem* on) const
	{
		QTest::mouseClick(window, Qt::RightButton, {}, on->mapToScene(QPointF(std::min(on->width() / 2, 30.0), on->height() / 2)).toPoint());
	}
	// A shortcut of the window works, its window active as the desktop makes it once a menu's window goes.
	bool hears() const
	{
		window->requestActivate();
		if (!await([&] { return window->isActive(); }, 1000)) {
			std::printf("        the window is not active: %s is\n", QGuiApplication::focusWindow() ? QGuiApplication::focusWindow()->metaObject()->className() : "none");
			return false;
		}
		const int before = window->property("heard").toInt();
		key(Qt::Key_J, Qt::ControlModifier);
		return await([&] { return window->property("heard").toInt() == before + 1; }, 500);
	}
	static bool closed(QObject* menu)
	{
		// Escape goes to the menu's own window; offscreen that has the keys only where it was made active.
		if (auto* own = QGuiApplication::focusWindow(); own && menu->property("visible").toBool())
			QTest::keyClick(own, Qt::Key_Escape);
		if (menu->property("visible").toBool())
			QMetaObject::invokeMethod(menu, "close");
		return await([&] { return !menu->property("visible").toBool(); }, 1000);
	}
	// No more there, out of sight, or put away by a table that has no rows.
	static bool away(const QQuickItem* on)
	{
		if (!on || !on->isVisible() || !on->window())
			return true;
		for (const auto* at = on->parentItem(); at; at = at->parentItem())
			if (at->inherits("QQuickTableView"))
				return at->property("rows").toInt() == 0;
		return false;
	}
	// open() opens the menu and says what it was opened on; goes() takes that away. A menu that opens at
	// the mouse is not held to its place: no pointer of the platform is moved here.
	enum class Stands { AtItsRow, AtTheMouse };
	void over(const char* place, const char* name, const std::function<QQuickItem*()>& open, const std::function<void()>& goes,
	          Stands stands = Stands::AtItsRow) const
	{
		QPointer<QObject> menu; // it goes with its view, when a tab is closed
		std::string said;
		try {
			CHECK(hears());
			const QPointer<QQuickItem> on = open();
			// The menu of the panel that is shown: some panels have one of the same name.
			CHECK(await([&] {
				for (auto* each : window->findChildren<QObject*>(QString::fromLatin1(name)))
					if (each->property("opened").toBool())
						menu = each;
				return menu != nullptr;
			}, 2000));
			CHECK(on);
			settle(1); // the menu's window says where it stands once it is there
			// Where it was asked for: in what it was opened on, or right under it.
			auto* of = menu->property("parent").value<QQuickItem*>();
			CHECK(of);
			const auto at = on->mapFromItem(of, QPointF(menu->property("x").toReal(), menu->property("y").toReal()));
			if (stands == Stands::AtItsRow && !QRectF(-1, -1, on->width() + 2, on->height() + 2).contains(at))
				throw std::runtime_error("it stands at " + std::to_string(at.x()) + ", " + std::to_string(at.y()) + " of its row");
			goes();
			settle();
			CHECK(away(on));
			CHECK(!menu || closed(menu));
			settle(1);
			CHECK(hears());
			std::printf("ok      %s\n", place);
			return;
		} catch (const std::exception& error) {
			said = error.what();
		}
		++failed;
		std::printf("FAILED  %s: %s\n", place, said.c_str());
		if (menu)
			QMetaObject::invokeMethod(window, "heal", Q_ARG(QVariant, QVariant::fromValue<QObject*>(menu)));
		settle(2);
	}
};
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(text));
	});
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	try {
		inspector_qml::TcpDemoServer device;
		device.setDescriptorOverride(menus::bytes(menus::packed));
		device.setBatchFingerprint(menus::descriptor.fingerprint());
		CHECK(device.listen());
		telemetry::integration::qt::ConnectionSession connection;
		ux::QtConnectionBinding binding{&connection};
		auto* provider = binding.createProvider();
		ux::DeviceFilesModel files(&connection);
		ux::DeviceFileTransfers transfers(&connection);
		const auto connected = [&] {
			CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), device.port()));
			CHECK(await([&] { return connection.ready() && provider->connected() && provider->endpoints()->rowCount() > 0; }));
			CHECK(await([&] { return provider->batchSupported() && files.available() && files.fileCount() > 1; }));
			binding.setMutationsAllowed(true);
			provider->setAllowMutations(true);
			settle();
		};
		const auto gone = [&] { connection.disconnect(); };
		connected();

		QTemporaryDir folder;
		CHECK(folder.isValid());
		// A file and the same file with next to nothing left in it, as read again.
		const auto file = [&](const char* name, const QByteArray& bytes) {
			const auto path = folder.filePath(QString::fromLatin1(name));
			QDir().mkpath(QFileInfo(path).path());
			QFile out(path);
			CHECK(out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size());
			return path;
		};

		QQmlEngine engine;
		engine.rootContext()->setContextProperty(QStringLiteral("menusProvider"), provider);
		engine.rootContext()->setContextProperty(QStringLiteral("menusFiles"), &files);
		engine.rootContext()->setContextProperty(QStringLiteral("menusTransfers"), &transfers);
		QQmlComponent component(&engine);
		component.setData(window_qml, QUrl(QStringLiteral("row-menus.qml")));
		if (!component.isReady())
			std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
		std::unique_ptr<QObject> made(component.create());
		Bench bench{qobject_cast<QQuickWindow*>(made.get())};
		CHECK(bench.window && QTest::qWaitForWindowExposed(bench.window));
		settle();
		// The list has the keys, its first row is current, and the Menu key opens the row's menu.
		const auto fromKeys = [&](const char* list, const char* row) {
			return [&bench, list, row] {
				bench.item(list)->forceActiveFocus();
				bench.key(Qt::Key_Home);
				settle(2);
				// A list may keep another row current; a tree goes to its first.
				auto* on = bench.item(list)->property("currentItem").value<QQuickItem*>();
				if (!on)
					on = bench.item(row);
				bench.key(Qt::Key_Menu);
				return on;
			};
		};
		const auto fromMouse = [&](const char* row) {
			return [&bench, row] {
				auto* on = bench.item(row);
				bench.right(on);
				return on;
			};
		};

		// ---- The Watchlist, as a list and as a tree ----
		const auto watched = [&] {
			provider->addWatchPaths({QStringLiteral("measure/Voltage"), QStringLiteral("measure/Current")});
			settle();
			CHECK(provider->watchCount() == 2);
		};
		bench.show(Watch);
		for (const bool tree : {false, true}) {
			bench.js(bench.item("watch"), tree ? "rows.tree = true" : "rows.tree = false");
			watched();
			bench.over(tree ? "the Watchlist's tree, from the keyboard" : "the Watchlist's list, from the keyboard", "watchRowMenu",
			           fromKeys("watchlistView", "watchlistRow"), [&] { provider->clearWatch(); });
			watched();
			bench.over(tree ? "the Watchlist's tree, the right button" : "the Watchlist's list, the right button", "watchRowMenu",
			           fromMouse("watchlistRow"), [&] { provider->clearWatch(); });
		}

		// ---- Details: a Service's arguments ----
		const auto select = [&](const char* path) {
			CHECK(provider->tree()->selectEndpoint(qobject_cast<ux::EndpointModel*>(provider->endpoints())->indexOfPath(QString::fromLatin1(path))));
			settle();
		};
		bench.show(Details);
		select("control/Scale");
		bench.over("Details, from the keyboard", "detailsRowMenu", fromKeys("valueTree", "valueRow"), gone);
		connected();
		select("control/Scale");
		bench.over("Details, the right button", "detailsRowMenu", fromMouse("valueRow"), gone);
		connected();

		// ---- The Batch ----
		const auto batched = [&] {
			provider->clearBatch();
			provider->addBatchPaths({QStringLiteral("measure/Voltage"), QStringLiteral("measure/Current")});
			settle();
			CHECK(provider->batchCount() == 2);
		};
		bench.show(Batch);
		bench.item("batchToggle")->setProperty("checked", true);
		batched();
		bench.over("the Batch, from the keyboard", "batchRowMenu", fromKeys("batchList", "batchRow"), [&] { provider->clearBatch(); });
		batched();
		bench.over("the Batch, the right button", "batchRowMenu", fromMouse("batchRow"), [&] { provider->clearBatch(); });
		batched();
		bench.over("the Batch, the row's button", "batchRowMenu", [&] {
			bench.item("batchList")->forceActiveFocus();
			bench.key(Qt::Key_Home);
			settle(2);
			auto* on = bench.item("batchRowMenuButton");
			QMetaObject::invokeMethod(on, "clicked");
			return on;
		}, [&] { provider->clearBatch(); });

		// ---- The Device tree: the connection goes, and another device comes in its place ----
		bench.show(Tree);
		const auto first = [&] { return bench.item("endpointTree"); };
		bench.over("the Device tree, from the keyboard", "endpointContextMenu", fromKeys("endpointTree", "endpointRow"), gone);
		connected();
		bench.over("the Device tree, the right button", "endpointContextMenu", fromMouse("endpointRow"), gone);
		connected();
		bench.over("the Device tree, another device", "endpointContextMenu", fromMouse("endpointRow"), [&] {
			connection.disconnect();
			device.setDescriptorOverride(menus::bytes(menus::otherPacked));
			device.setBatchFingerprint(menus::otherDescriptor.fingerprint());
			CHECK(connection.connectTcpReference(QStringLiteral("127.0.0.1"), device.port()));
			CHECK(await([&] { return connection.ready() && provider->connected(); }));
			settle();
			first();
		});
		connection.disconnect();
		device.setDescriptorOverride(menus::bytes(menus::packed));
		device.setBatchFingerprint(menus::descriptor.fingerprint());
		connected();

		// ---- The Plot: a chip, a row of its measurements, the graph ----
		auto* traces = qobject_cast<ux::WatchTraces*>(provider->watchTraces());
		const auto plotted = [&] {
			provider->plotPaths({QStringLiteral("measure/Voltage"), QStringLiteral("measure/Current")});
			settle();
			CHECK(traces && traces->plotted().size() == 2);
		};
		const auto none = [&] { traces->unplotMany(QStringList(traces->plotted())); };
		const auto one = [&] { traces->unplot(QStringLiteral("measure/Voltage")); };
		const auto chipFromKeys = [&] {
			auto* on = bench.item("plotChipSettings");
			on->forceActiveFocus(Qt::TabFocusReason);
			bench.key(Qt::Key_Menu);
			return on;
		};
		bench.show(Plot);
		plotted();
		bench.over("the Plot's chip, from the keyboard", "plotChipMenu", chipFromKeys, none);
		plotted();
		bench.over("the Plot's chip, the right button", "plotChipMenu", fromMouse("plotChip"), none, Bench::Stands::AtTheMouse);
		// The chip that the menu was opened on goes after it is closed; the next menu is another chip's.
		plotted();
		(void)chipFromKeys();
		settle();
		auto* chipMenu = bench.window->findChild<QObject*>(QStringLiteral("plotChipMenu"));
		CHECK(chipMenu && Bench::closed(chipMenu));
		one();
		settle();
		bench.over("the Plot's other chip, once the first has gone", "plotChipMenu", fromMouse("plotChip"), none, Bench::Stands::AtTheMouse);
		plotted();
		bench.item("plot")->setProperty("measuring", true);
		settle();
		bench.over("the Plot's measurements, from the keyboard", "plotChipMenu", [&] {
			auto* on = bench.item("plotMeasureRow");
			on->forceActiveFocus(Qt::TabFocusReason);
			bench.key(Qt::Key_Menu);
			return on;
		}, none);
		plotted();
		bench.over("the Plot's measurements, the right button", "plotChipMenu", fromMouse("plotMeasureRow"), none,
		           Bench::Stands::AtTheMouse);
		bench.item("plot")->setProperty("measuring", false);

		// ---- The device's files ----
		bench.show(Files);
		bench.over("the files, from the keyboard", "deviceFileMenu", fromKeys("deviceFilesTree", "deviceFileRow"), gone);
		connected();
		bench.over("the files, the right button", "deviceFileMenu", fromMouse("deviceFileRow"), gone);
		connected();

		// ---- A file's views: read again, with nothing left of what the menu stands on; and its tab closed ----
		bench.show(Viewer);
		ux::OpenFiles open;
		ux::installTelemetryCodecs(open);
		const auto view = [&](const QString& path, const char* devicePath, const char* mode) {
			open.open(path, QString::fromLatin1(devicePath));
			auto* content = open.contentFor(path);
			CHECK(content && await([&] { return content->loaded(); }));
			auto* viewer = bench.item("viewer");
			viewer->setProperty("mode", QString::fromLatin1(mode));
			bench.window->setProperty("file", QVariant::fromValue<QObject*>(content));
			settle();
			return content;
		};
		const auto none_open = [&] { bench.window->setProperty("file", QVariant::fromValue<QObject*>(nullptr)); };
		const auto json = file("a.json", R"({"one": 1, "two": [1, 2, 3], "three": {"x": 1}})");
		const auto json2 = file("b.json", "7");
		view(json, "/a.json", "decoded");
		bench.over("JSON, from the keyboard", "jsonMenu", fromKeys("jsonTree", "valuesRow"), [&] { view(json2, "/b.json", "decoded"); });
		view(json, "/a.json", "decoded");
		bench.over("JSON, the right button, its tab closed", "jsonMenu", fromMouse("valuesRow"), none_open);
		const auto described = file("telemetry/descriptor.bin", menus::bytes(menus::packed));
		view(described, "/telemetry/descriptor.bin", "decoded");
		bench.over("the descriptor, from the keyboard", "descriptorMenu", fromKeys("descriptorTree", "descriptorRow"), none_open);
		view(described, "/telemetry/descriptor.bin", "decoded");
		bench.over("the descriptor, the right button", "descriptorMenu", fromMouse("descriptorRow"), [&] { view(json, "/a.json", "decoded"); });
		const auto csv = file("a.csv", "name,value\none,1\ntwo,2\nthree,3\n");
		view(csv, "/a.csv", "table");
		bench.over("a table, from the keyboard", "tableMenu", fromKeys("fileViewerTable", "tableCell_*"), none_open);
		view(csv, "/a.csv", "table");
		bench.over("a table, its rows filtered away", "tableMenu", fromKeys("fileViewerTable", "tableCell_*"),
		           [&] { bench.item("tableFilter")->setProperty("text", QStringLiteral("nothing has this")); QTest::qWait(400); });
		const auto text = file("a.txt", "one\ntwo\nthree\n");
		view(text, "/a.txt", "text");
		bench.over("a text, the right button", "textMenu", fromMouse("textLines"), none_open);
		view(text, "/a.txt", "hex");
		bench.over("the bytes, from the keyboard", "hexContextMenu", fromKeys("fileViewerHex", "fileViewerHex"), none_open);

		made.reset();
		connection.disconnect();
		settle();
		CHECK(warnings == 0 && failed == 0);
		std::printf("Row menus checks=%d warnings=%d\n", checks, warnings);
		return 0;
	} catch (const std::exception& error) {
		std::printf("Row menus check failed after %d checks, %d places, %d warnings: %s\n", checks, failed, warnings, error.what());
		return 1;
	}
}
