// DeviceFilesPanel with live models over a real session, off screen: the
// states, the tree, the download button following the marks, a transfer row
// with its progress and its result, and not one QML warning. MIT.
#include "../support/ColumnSizingChecks.hpp"
#include "../support/PlainContrast.hpp"
#include "../support/PressUnderChecks.hpp"
#include <Telemetry/UX/ColumnArrangement.hpp>
#include <Telemetry/UX/DeviceBytes.hpp>
#include <Telemetry/UX/DeviceFileTransfers.hpp>
#include <Telemetry/UX/DeviceFilesModel.hpp>
#include <Telemetry/UX/FileContent.hpp>
#include <Telemetry/UX/HexView.hpp>
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/TelemetryCodecs.hpp>
#include <Telemetry/UX/ToolIcon.hpp>
#include <integration/tcp/Server.hpp>
#include <integration/telemetry/v3/ValuesFile.hpp>
#include <resource/BytesFile.hpp>
#include <telemetry/descriptor/Descriptor.hpp>
#include <QAccessible>
#include <QClipboard>
#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QPainter>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickItemGrabResult>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <thread>
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
using telemetry::ux::DeviceFilesModel;
using telemetry::ux::DeviceFileTransfers;

namespace {
unsigned checks = 0;
QStringList warnings;
// Called when Qt says that a layout goes round without an end.
std::function<void()> endless;

void check(bool ok, int line)
{
	++checks;
	if (!ok) {
		// A GUI process may have no console here; leave the reason in a file too.
		if (auto* log = std::fopen("panel-failure.txt", "w")) {
			std::fprintf(log, "check %u failed at line %d\n", checks, line);
			for (const auto& warning : warnings)
				std::fprintf(log, "  %s\n", qPrintable(warning));
			std::fclose(log);
		}
		std::fprintf(stderr, "Device files panel check %u failed at line %d\n", checks, line);
		for (const auto& warning : warnings)
			std::fprintf(stderr, "  %s\n", qPrintable(warning));
		std::exit(1);
	}
}

#define CHECK(...) check(bool(__VA_ARGS__), __LINE__)

// The panel check measures no time, so it keeps the plain loop: waiting on
// events here makes Qt Quick's animation driver report "stopAnimationDriver:
// driver is not running" off screen. The model check waits on events instead.
bool await(const std::function<bool()>& done, int milliseconds = 15000)
{
	QElapsedTimer deadline;
	deadline.start();
	while (!done() && deadline.elapsed() < milliseconds) {
		QCoreApplication::processEvents();
		QThread::msleep(1);
	}
	return done();
}

struct Device {
	std::uint32_t read() noexcept
	{
		return 42;
	}
} device;

constexpr telemetry::Model model{
    telemetry::group("test",
        telemetry::field<&Device::read>("Value", device))};
constexpr telemetry::descriptor::Descriptor descriptor{model};
constexpr auto packed = telemetry::descriptor::packDescriptor<descriptor>();

std::array<std::byte, 300> eventsBytes{};
std::array<std::byte, 200000> largeBytes{};
const resource::BytesFile descriptorFile{packed};
const resource::BytesFile eventsFile{eventsBytes};
const resource::BytesFile largeFile{largeBytes};
const auto table = resource::filesystem(resource::file("/telemetry/descriptor.bin", descriptorFile),
                                        resource::file("/logs/events.csv", eventsFile),
                                        resource::file("/logs/large.bin", largeFile));

// A descriptor that declares everything a column shows (DV-2): a long enum,
// a struct, a Command and a Service.
enum class Stage : std::uint8_t {
	Idle,
	Running,
	Faulted,
	Servicing,
	Calibrating
};

struct Trim {
	float offset = 0.0f;
};

struct Setup {
	std::uint32_t rateHz = 1000;
	Stage stage = Stage::Running;
	std::array<Trim, 2> trims{};
};

struct Gain {
	float gain = 1.0f;
};

struct Facts {
	float volts = 230.0f;
	Setup setup{};

	Setup readSetup() noexcept
	{
		return setup;
	}

	void apply(Gain to) noexcept
	{
		volts = to.gain;
	}

	Setup measure(Gain to) noexcept
	{
		volts = to.gain;
		return setup;
	}
} facts;

constexpr telemetry::Model factsModel{
    telemetry::group("facts",
        telemetry::field("Volts", facts.volts).range(0, 300).unit("V").defaultValue(230).step(0.5),
        telemetry::field("Stage", facts.setup.stage).defaultValue(Stage::Running),
        telemetry::field<&Facts::readSetup>("Setup", facts),
        telemetry::command<&Facts::apply>("Apply", facts),
        telemetry::service<&Facts::measure>("Measure", facts))};
constexpr telemetry::descriptor::Descriptor factsDescriptor{factsModel};
constexpr auto factsPacked = telemetry::descriptor::packDescriptor<factsDescriptor>();

// values.bin as the device serves it, for the Viewer's Values view.
alignas(32) std::array<std::byte, model.maxScratch() + 1> valuesScratch{};
telemetry::Workspace valuesWorkspace{valuesScratch};
const resource::telemetry::v3::ValuesFile valuesFile{descriptor, valuesWorkspace};

QByteArray valuesBytes()
{
	QByteArray bytes;
	std::array<std::byte, 4096> piece{};
	resource::Cursor cursor = 0;
	for (int guard = 0; guard < 100; ++guard) {
		const auto result = valuesFile.read(cursor, piece);
		if (result.status != resource::Status::Ok)
			return {};
		bytes.append(reinterpret_cast<const char*>(piece.data()), static_cast<qsizetype>(result.written));
		cursor = result.next;
		if (result.eof)
			return bytes;
	}
	return {};
}

class Peer {
public:
	QTcpServer listener;
	QPointer<QTcpSocket> socket;
	std::unique_ptr<tcp::Server> server;
	alignas(32) std::array<std::byte, model.maxScratch()> scratch{};
	telemetry::Workspace workspace{scratch};
	std::array<std::byte, 4096> rx{}, tx{};
	QByteArray pending;

	Peer()
	{
		CHECK(listener.listen(QHostAddress::LocalHost, 0));
		QObject::connect(&listener, &QTcpServer::newConnection, &listener, [this] {
			auto* candidate = listener.nextPendingConnection();
			socket = candidate;
			pending.clear();
			server = std::make_unique<tcp::Server>(model.view(), workspace, table.view(), rx, tx);
			QObject::connect(candidate, &QTcpSocket::readyRead, &listener, [this, candidate] {
				if (socket == candidate)
					read();
			});
		});
	}

	~Peer()
	{
		if (socket) {
			QObject::disconnect(socket, nullptr, &listener, nullptr);
			socket->abort();
		}
	}

	void read()
	{
		pending += socket->readAll();
		while (!pending.isEmpty()) {
			const auto result = server->receive({reinterpret_cast<const std::byte*>(pending.constData()),
			                                     static_cast<std::size_t>(pending.size())});
			pending.remove(0, static_cast<qsizetype>(result.consumed));
			if (result.status == tcp::Status::NeedMore)
				break;
			const auto bytes = server->reply();
			socket->write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size()));
			server->releaseReply();
		}
	}
};

QObject* child(QObject* root, const char* name)
{
	return root->findChild<QObject*>(QString::fromLatin1(name));
}

// View delegates have a visual parent only, so findChild misses them.
QQuickItem* visualChild(QQuickItem* from, const QString& name)
{
	if (!from)
		return nullptr;
	if (from->objectName() == name)
		return from;
	for (auto* item : from->childItems())
		if (auto* found = visualChild(item, name))
			return found;
	return nullptr;
}

QQuickItem* delegate(QObject* root, const char* name)
{
	auto* window = qobject_cast<QQuickWindow*>(root);
	return visualChild(window ? window->contentItem() : qobject_cast<QQuickItem*>(root),
	                   QString::fromLatin1(name));
}

void visualChildren(QQuickItem* from, const QString& name, QList<QQuickItem*>& into)
{
	if (!from)
		return;
	if (from->objectName() == name)
		into << from;
	for (auto* item : from->childItems())
		visualChildren(item, name, into);
}

// How many shown cells of the given names, in every shown row of `view`, stand
// midway up their row; -1 when one does not. The base style pads a row from
// its content's implicit height, so a row can line its columns up and still
// draw them all too low.
int midway(QQuickItem* view, const char* rowName, std::initializer_list<const char*> cellNames)
{
	QList<QQuickItem*> rows;
	visualChildren(view, QString::fromLatin1(rowName), rows);
	int cells = 0;
	for (auto* row : rows) {
		if (!row->isVisible())
			continue;
		for (const auto* cellName : cellNames) {
			QList<QQuickItem*> found;
			visualChildren(row, QString::fromLatin1(cellName), found);
			for (auto* cell : found) {
				if (!cell->isVisible())
					continue;
				const auto middle = cell->mapToItem(row, QPointF{0, cell->height() / 2}).y();
				if (std::abs(middle - row->height() / 2) > 1)
					return -1;
				++cells;
			}
		}
	}
	return cells;
}

// The delegate named name whose property equals value: one transfer row, one
// tree row, whatever the order the view made them in.
QQuickItem* delegateWhere(QObject* root, const char* name, const char* property, const QVariant& value)
{
	auto* window = qobject_cast<QQuickWindow*>(root);
	QList<QQuickItem*> found;
	visualChildren(window ? window->contentItem() : qobject_cast<QQuickItem*>(root), QString::fromLatin1(name),
	               found);
	for (auto* item : found)
		if (item->isVisible() && item->property(property) == value)
			return item;
	return nullptr;
}

// DV-2: the Descriptor's columns. Which of them there is room for at each
// width, the titles over the cells, the unit read with the range, the whole
// text on hover, the words for a screen reader, the menu's Copy ID and what
// it asks the host; a column the user hid or asked for.
void descriptorColumns(QObject* root, const QString& folder)
{
	auto* window = qobject_cast<QQuickWindow*>(root);
	auto* viewer = child(root, "viewer");
	auto* panel = qobject_cast<QQuickItem*>(child(root, "panel"));
	CHECK(window && viewer && panel);
	const auto contentBefore = viewer->property("content");
	const auto modeBefore = viewer->property("mode");
	const auto sizeBefore = window->size();
	CHECK(QDir(folder).mkpath(QStringLiteral("dv2/telemetry")));
	const auto path = folder + QStringLiteral("/dv2/telemetry/descriptor.bin");
	{
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly) &&
		      file.write(reinterpret_cast<const char*>(factsPacked.data()), qint64(factsPacked.size())) ==
		          qint64(factsPacked.size()));
	}
	telemetry::ux::OpenFiles open;
	telemetry::ux::installTelemetryCodecs(open);
	open.open(path, QStringLiteral("/telemetry/descriptor.bin"));
	auto* content = open.contentFor(path);
	CHECK(content && content->decoded());
	panel->setVisible(false);
	// The pictures on the panel's own ground, not the harness's window.
	QQmlComponent groundMaker(qmlContext(viewer)->engine());
	groundMaker.setData("import QtQuick\nimport Telemetry.UX\nRectangle { z: -1; anchors.fill: parent; "
	                    "color: Theme.surfaceWindow }", QUrl());
	std::unique_ptr<QQuickItem> ground(qobject_cast<QQuickItem*>(groundMaker.beginCreate(qmlContext(viewer))));
	CHECK(ground);
	groundMaker.completeCreate();
	// The toolbar's own buttons would hold the viewer wider than 280 px.
	const auto toolsBefore = viewer->property("editToolsShown");
	const auto menuBefore = viewer->property("menuButtonShown");
	viewer->setProperty("editToolsShown", false);
	viewer->setProperty("menuButtonShown", false);
	viewer->setProperty("mode", QStringLiteral("decoded"));
	viewer->setProperty("content", QVariant::fromValue<QObject*>(content));
	const auto resize = [&](int width, int height = 600) {
		window->resize(width, height);
		CHECK(await([&] { return window->width() == width; }));
		QTest::qWait(60);
	};
	resize(1200);
	CHECK(await([&] { return delegateWhere(root, "descriptorRow", "name", QStringLiteral("facts")) != nullptr; }));
	auto* view = qobject_cast<QQuickItem*>(child(root, "descriptorView"));
	auto* tree = qobject_cast<QQuickItem*>(child(root, "descriptorTree"));
	auto* headings = qobject_cast<QQuickItem*>(child(root, "descriptorHeadings"));
	auto* layout = child(root, "descriptorColumnLayout");
	CHECK(view && tree && headings && layout);
	const auto rows = [&] { return tree->property("rows").toInt(); };
	// DV-2b: the strip under the tree, with no row chosen yet.
	const auto stripText = [&](const char* part) {
		auto* strip = qobject_cast<QQuickItem*>(child(root, "descriptorStrip"));
		auto* label = strip ? visualChild(strip, QStringLiteral("descriptorStrip") + QLatin1String(part)) : nullptr;
		return label && label->isVisible() ? label->property("text").toString() : QString();
	};
	CHECK(await([&] { return stripText("Facts") == QStringLiteral("Choose a row to see all that is declared for it."); }) &&
	      stripText("Path").isEmpty() && stripText("Kind").isEmpty());
	// In a plain window, on the ground it paints itself.
	{
		const auto found = plain_contrast::settled(window, qobject_cast<QQuickItem*>(viewer));
		for (const auto& each : found.unreadable)
			std::fprintf(stderr, "the viewer, in a plain window: %s\n", qPrintable(each));
		CHECK(found.looked > 5 && found.unreadable.isEmpty());
	}
	tree->forceActiveFocus();
	QTest::keyClick(window, Qt::Key_Home);
	QTest::keyClick(window, Qt::Key_Asterisk);
	// The group's five, the struct's two members, the Command's argument and
	// the Service's Request and Response with theirs.
	CHECK(await([&] { return rows() >= 12; }));
	const auto row = [&](const char* name) {
		return delegateWhere(root, "descriptorRow", "name", QString::fromLatin1(name));
	};
	const auto cell = [&](const char* name, const char* part) {
		return visualChild(row(name), QStringLiteral("descriptorRow") + QLatin1String(part));
	};
	const auto title = [&](const char* part) {
		return visualChild(headings, QStringLiteral("descriptor") + QLatin1String(part) + QStringLiteral("Heading"));
	};
	const auto sceneX = [](QQuickItem* item) { return item->mapToScene(QPointF{}).x(); };
	const std::array<const char*, 7> parts{"Type", "Access", "Unit", "Range", "Step", "Default", "Id"};
	const auto shown = [&] {
		QStringList out;
		for (const auto* part : parts)
			if (auto* heading = title(part); heading && heading->isVisible())
				out << QLatin1String(part);
		return out.join(QLatin1Char(' '));
	};
	// Every row's cells stand under their titles; a column with no title has none.
	const auto lined = [&] {
		QList<QQuickItem*> all;
		visualChildren(tree, QStringLiteral("descriptorRow"), all);
		int seen = 0;
		for (auto* item : all) {
			if (!item->isVisible() || item->property("container").toBool())
				continue;
			for (const auto* part : parts) {
				auto* found = visualChild(item, QStringLiteral("descriptorRow") + QLatin1String(part));
				auto* heading = title(part);
				const bool titled = heading && heading->isVisible();
				if ((found && found->isVisible()) != titled)
					return false;
				if (titled && (std::abs(sceneX(found) - sceneX(heading)) > 0.5 ||
				               std::abs(found->width() - heading->width()) > 0.5))
					return false;
				seen += titled;
			}
		}
		return seen > 0;
	};
	const auto nameWidth = [&] { return title("Name")->width(); };
	const auto picture = [&](int width, const char* what = "descriptor") {
		const auto shots = qEnvironmentVariable("TELEMETRY_UX_SHOTS");
		if (shots.isEmpty())
			return;
		ground->setParentItem(view);
		QTest::qWait(100);
		CHECK(window->grabWindow().save(QDir(shots).filePath(QStringLiteral("%1-%2.png").arg(QLatin1String(what)).arg(width))));
	};
	const auto evaluate = [](QObject* object, const char* expression) {
		QQmlExpression read(qmlContext(object), object, QString::fromLatin1(expression));
		return read.evaluate().toString();
	};
	// Columns leave in order as the view narrows: Step, ID and Default, then
	// the unit (into the range), the access, and at last the range.
	const struct {
		int width;
		const char* columns;
	} sizes[] = {{1200, "Type Access Unit Range Step Default Id"},
	             {900, "Type Access Unit Range Step Default Id"},
	             {600, "Type Access Unit Range"},
	             {420, "Type Range"},
	             {280, "Type"}};
	for (const auto& size : sizes) {
		resize(size.width);
		CHECK(await([&] { return shown() == QLatin1String(size.columns) && lined(); }));
		// Name never under 13 em while anything can give.
		CHECK(nameWidth() >= 173 - 1);
		// Nothing reaches past the view.
		CHECK(headings->width() <= view->width() + 0.5 && tree->width() <= view->width() + 0.5);
		// And midway up their rows.
		CHECK(midway(tree, "descriptorRow", {"descriptorRowKind", "descriptorRowName", "descriptorRowType",
		                                     "descriptorRowAccess", "descriptorRowRange", "descriptorRowUnit",
		                                     "descriptorRowCount"}) >= 12);
		picture(size.width);
		// A group's count starts where Type does.
		auto* count = cell("facts", "Count");
		CHECK(count && count->isVisible() && std::abs(sceneX(count) - sceneX(title("Type"))) < 0.5);
	}
	CHECK(view->property("accessShown").toBool() == false);
	// The unit stands apart while there is room, and joins the range when not.
	resize(1200);
	CHECK(await(lined));
	CHECK(title("Range")->property("text").toString() == QStringLiteral("Range"));
	CHECK(cell("Volts", "Range")->property("text").toString() == QStringLiteral("0 to 300") &&
	      cell("Volts", "Unit")->property("text").toString() == QStringLiteral("V") &&
	      cell("Volts", "Step")->property("text").toString() == QStringLiteral("0.5") &&
	      cell("Volts", "Default")->property("text").toString() == QStringLiteral("230") &&
	      cell("Volts", "Id")->property("text").toString().contains(QLatin1Char(':')));
	CHECK(cell("rateHz", "Id")->property("text").toString().isEmpty() &&
	      cell("rateHz", "Step")->property("text").toString().isEmpty());
	// A long list ends in "…", whole on hover.
	{
		const auto whole = QStringLiteral("Idle (0), Running (1), Faulted (2), Servicing (3), Calibrating (4)");
		auto* range = cell("Stage", "Range");
		CHECK(range && range->property("text").toString() == whole && range->property("truncated").toBool());
		QTest::mouseMove(window, range->mapToScene(QPointF(20, range->height() / 2)).toPoint());
		auto* tip = range->findChild<QObject*>(QStringLiteral("descriptorCellTip"));
		CHECK(tip && await([&] { return tip->property("visible").toBool(); }) && tip->property("text").toString() == whole);
		QTest::mouseMove(window, QPoint(1, window->height() - 2));
	}
	// A screen reader hears the row, then what its columns say.
	{
		auto* volts = row("Volts");
		CHECK(evaluate(volts, "Accessible.name") == QStringLiteral("Volts, Field, f32, read and write"));
		const auto id = cell("Volts", "Id")->property("text").toString();
		CHECK(evaluate(volts, "Accessible.description") ==
		      QStringLiteral("range 0 to 300 V, step 0.5, default 230, ID %1").arg(id));
		CHECK(evaluate(row("Request"), "Accessible.name").startsWith(QStringLiteral("Request, part of a Service, ")) &&
		      evaluate(row("Response"), "Accessible.name").startsWith(QStringLiteral("Response, part of a Service, ")));
	}
	resize(420);
	CHECK(await(lined));
	CHECK(title("Range")->property("text").toString() == QStringLiteral("Range, unit"));
	CHECK(cell("Volts", "Range")->property("text").toString() == QStringLiteral("0 to 300 V"));
	// A column the user asked for goes after the others; one they hid stays away.
	{
		const auto set = [&](const char* id, bool on) {
			bool done = false;
			CHECK(QMetaObject::invokeMethod(layout, "setShown", Q_RETURN_ARG(bool, done),
			                                Q_ARG(QString, QString::fromLatin1(id)), Q_ARG(bool, on)));
		};
		resize(600);
		set("default", true);
		CHECK(await([&] { return shown() == QStringLiteral("Type Access Range Default") && lined(); }));
		CHECK(title("Range")->property("text").toString() == QStringLiteral("Range, unit"));
		set("default", false);
		set("unit", false);
		CHECK(await([&] { return shown() == QStringLiteral("Type Access Range Id") && lined(); }) ||
		      (std::fprintf(stderr, "shown: %s\n", qPrintable(shown())), false));
		// A unit the user hid is not read with the range either.
		CHECK(cell("Volts", "Range")->property("text").toString() == QStringLiteral("0 to 300"));
		bool done = false;
		CHECK(QMetaObject::invokeMethod(layout, "reset", Q_RETURN_ARG(bool, done)));
	}
	// The strip: the current row in full, always as high; the whole of a long
	// list; a Tab stop whose text can be selected; gone from a view too low.
	{
		auto* strip = qobject_cast<QQuickItem*>(child(root, "descriptorStrip"));
		CHECK(strip);
		const auto choose = [&](const char* name) {
			for (int i = 0; i < rows(); ++i) {
				QModelIndex index;
				CHECK(QMetaObject::invokeMethod(tree, "index", Q_RETURN_ARG(QModelIndex, index), Q_ARG(int, i),
				                                Q_ARG(int, 0)));
				if (index.data().toString() == QLatin1String(name)) {
					tree->property("selectionModel")
					    .value<QItemSelectionModel*>()
					    ->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
					return true;
				}
			}
			return false;
		};
		const auto whole = QStringLiteral("values Idle (0), Running (1), Faulted (2), Servicing (3), Calibrating (4) · "
		                                  "default Running (1)");
		resize(1200);
		const double high = strip->height();
		CHECK(high > 4 * 12 && high < 100 && strip->isVisible());
		for (const int width : {1200, 420, 280}) {
			resize(width);
			for (const auto* name : {"facts", "Volts", "rateHz", "Apply", "Request", "Stage"}) {
				CHECK(choose(name));
				QTest::qWait(30);
				CHECK(strip->isVisible() && strip->height() == high && strip->width() <= view->width() + 0.5);
			}
			CHECK(await([&] { return stripText("Facts") == whole; }));
			picture(width, "descriptor-strip");
		}
		resize(1200);
		CHECK(choose("Volts"));
		CHECK(await([&] { return stripText("Path") == QStringLiteral("facts/Volts"); }));
		CHECK(stripText("Facts") == QStringLiteral("range 0 to 300 V · step 0.5 · default 230"));
		const auto id = cell("Volts", "Id")->property("text").toString();
		CHECK(stripText("Kind").startsWith(QStringLiteral("Field · f32 · read and write · ID %1 (0x").arg(id)));
		CHECK(choose("rateHz"));
		CHECK(await([&] { return stripText("Path") == QStringLiteral("facts/Setup.rateHz"); }));
		CHECK(stripText("Kind") == QStringLiteral("member · u32") &&
		      stripText("Facts") == QStringLiteral("No unit, range, step or default is given."));
		CHECK(choose("facts"));
		CHECK(await([&] { return stripText("Kind") == QStringLiteral("group"); }));
		CHECK(stripText("Facts") == QStringLiteral("3 Fields · 1 Command · 1 Service"));
		resize(280);
		CHECK(choose("Stage"));
		CHECK(await([&] { return stripText("Facts") == whole; }));
		auto* text = visualChild(strip, QStringLiteral("descriptorStripFacts"));
		CHECK(text && text->activeFocusOnTab() && text->height() > 2 * strip->property("lineHeight").toReal());
		tree->forceActiveFocus();
		QTest::keyClick(window, Qt::Key_Tab);
		CHECK(await([&] { return text->hasActiveFocus(); }));
		CHECK(QMetaObject::invokeMethod(text, "selectAll") && text->property("selectedText").toString() == whole);
		// The keys reach what two lines do not hold, and Esc goes back.
		auto* flick = text->parentItem()->parentItem();
		QTest::keyClick(window, Qt::Key_End, Qt::ControlModifier);
		CHECK(await([&] { return flick->property("contentY").toReal() > 0; }));
		QTest::keyClick(window, Qt::Key_Escape);
		CHECK(await([&] { return tree->hasActiveFocus(); }));
		// Fewer than six rows left for the tree: no strip.
		resize(900, 330);
		CHECK(await([&] { return !strip->isVisible(); }));
		CHECK(tree->height() >= 6 * evaluate(view, "Type.rowHeight").toDouble());
		resize(900, 600);
		CHECK(await([&] { return strip->isVisible(); }));
		CHECK(tree->height() >= 6 * evaluate(view, "Type.rowHeight").toDouble());
	}
	// What the user did to the columns comes back through the store, by the
	// view's key, as after a restart.
	{
		resize(1200);
		auto* store = telemetry::ux::ColumnStore::instance();
		const auto before = store->layouts();
		const auto call = [&](const char* method, const char* id, auto value) {
			bool done = false;
			CHECK(QMetaObject::invokeMethod(layout, method, Q_RETURN_ARG(bool, done),
			                                Q_ARG(QString, QString::fromLatin1(id)), Q_ARG(decltype(value), value)));
			CHECK(done);
		};
		call("setWidthEms", "unit", 8.0);
		call("move", "default", 2);
		call("setShown", "step", false);
		const auto sized = [&] {
			return shown() == QStringLiteral("Type Access Unit Range Default Id") && lined() &&
			       sceneX(title("Default")) < sceneX(title("Type")) + title("Type")->width() + 40 &&
			       sceneX(title("Default")) < sceneX(title("Access")) &&
			       std::abs(title("Unit")->width() - 8 * evaluate(view, "Type.bodyPixels").toDouble()) < 1;
		};
		CHECK(await(sized));
		const auto kept = store->layouts();
		CHECK(kept.contains(QStringLiteral("viewer.descriptor")));
		store->setLayouts({});
		CHECK(await([&] { return shown() == QStringLiteral("Type Access Unit Range Step Default Id"); }));
		store->setLayouts(kept);
		CHECK(await(sized));
		// And in a view made anew.
		viewer->setProperty("content", contentBefore);
		CHECK(await([&] { return !row("facts"); }));
		viewer->setProperty("content", QVariant::fromValue<QObject*>(content));
		CHECK(await([&] { return row("facts") != nullptr; }));
		// The view before is gone, not only out of sight.
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		view = qobject_cast<QQuickItem*>(child(root, "descriptorView"));
		tree = qobject_cast<QQuickItem*>(child(root, "descriptorTree"));
		headings = qobject_cast<QQuickItem*>(child(root, "descriptorHeadings"));
		layout = child(root, "descriptorColumnLayout");
		CHECK(view && tree && headings && layout);
		tree->forceActiveFocus();
		QTest::keyClick(window, Qt::Key_Home);
		QTest::keyClick(window, Qt::Key_Asterisk);
		CHECK(await([&] { return rows() >= 12 && sized(); }));
		store->setLayouts(before);
		CHECK(await([&] { return shown() == QStringLiteral("Type Access Unit Range Step Default Id"); }));
	}
	// The header's lines, by the rules of every header (CO-2).
	for (const int width : {1200, 420}) {
		resize(width);
		CHECK(await(lined));
		auto* sizing = qobject_cast<QQuickItem*>(child(root, "descriptorColumnHeader"));
		CHECK(sizing && column_sizing::passes(window, sizing, QStringLiteral("descriptor-%1").arg(width)));
	}
	// The row's menu: Copy ID, and what it asks a host that shows the device.
	{
		resize(900);
		tree->forceActiveFocus();
		const auto choose = [&](const char* name) {
			for (int i = 0; i < rows(); ++i) {
				QModelIndex index;
				CHECK(QMetaObject::invokeMethod(tree, "index", Q_RETURN_ARG(QModelIndex, index), Q_ARG(int, i),
				                                Q_ARG(int, 0)));
				if (index.data().toString() == QLatin1String(name)) {
					auto* selection = tree->property("selectionModel").value<QItemSelectionModel*>();
					selection->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
					return true;
				}
			}
			return false;
		};
		auto* menu = child(root, "descriptorMenu");
		const auto openMenu = [&] {
			QTest::keyClick(window, Qt::Key_Menu);
			CHECK(await([&] { return menu->property("opened").toBool(); }));
		};
		const auto closeMenu = [&] {
			CHECK(QMetaObject::invokeMethod(menu, "close"));
			CHECK(await([&] { return !menu->property("visible").toBool(); }));
		};
		const auto item = [&](const char* name) { return child(root, name); };
		auto* copyId = item("descriptorCopyId");
		auto* details = item("descriptorShowDetails");
		auto* inTree = item("descriptorShowInTree");
		auto* watch = item("descriptorAddToWatchlist");
		auto* plot = item("descriptorAddToPlot");
		CHECK(menu && copyId && details && inTree && watch && plot);
		CHECK(choose("Volts"));
		openMenu();
		// No host that shows the device: nothing is asked of one.
		CHECK(!details->property("offered").toBool() && !inTree->property("offered").toBool() &&
		      !watch->property("offered").toBool() && !plot->property("offered").toBool());
		CHECK(copyId->property("enabled").toBool());
		const auto id = cell("Volts", "Id")->property("text").toString();
		QGuiApplication::clipboard()->clear();
		CHECK(QMetaObject::invokeMethod(copyId, "triggered"));
		const auto copied = QGuiApplication::clipboard()->text();
		CHECK(copied.startsWith(id + QStringLiteral(" 0x")) && copied.contains(QStringLiteral(" descriptor 0x")));
		closeMenu();
		// The host says it once to the Viewer, which hands it to the view and the
		// view's requests back; the file's device is the one connected.
		viewer->setProperty("endpointsShown", true);
		viewer->setProperty("reloadable", true);
		CHECK(view->property("endpointsShown").toBool() && view->property("endpointsAway").toString().isEmpty());
		QSignalSpy asked(viewer, SIGNAL(endpointRequested(QString,QString)));
		CHECK(asked.isValid());
		const auto ask = [&](const char* name, QObject* entry) {
			CHECK(choose(name));
			openMenu();
			CHECK(entry->property("offered").toBool() && entry->property("enabled").toBool());
			CHECK(QMetaObject::invokeMethod(entry, "triggered"));
			closeMenu();
		};
		ask("Volts", details);
		ask("gain", inTree);
		ask("facts", inTree);
		CHECK(asked.size() == 3 && asked[0] == (QVariantList{QStringLiteral("facts/Volts"), QStringLiteral("details")}) &&
		      asked[1].at(0).toString().startsWith(QStringLiteral("facts/")) &&
		      !asked[1].at(0).toString().contains(QLatin1Char('.')) && asked[1].at(1).toString() == QStringLiteral("tree") &&
		      asked[2] == (QVariantList{QStringLiteral("facts"), QStringLiteral("tree")}));
		// The Watchlist and the Plot take the value right-clicked, a member by
		// its own path; Details and the tree its endpoint.
		asked.clear();
		ask("Volts", watch);
		ask("rateHz", watch);
		ask("rateHz", plot);
		ask("trims", plot);
		ask("rateHz", details);
		ask("rateHz", inTree);
		const auto sent = [&](int at, const char* path, const char* place) {
			return asked.at(at) == (QVariantList{QString::fromLatin1(path), QString::fromLatin1(place)});
		};
		CHECK(asked.size() == 6 && sent(0, "facts/Volts", "watchlist") && sent(1, "facts/Setup.rateHz", "watchlist") &&
		      sent(2, "facts/Setup.rateHz", "plot") && sent(3, "facts/Setup.trims", "plot") &&
		      sent(4, "facts/Setup", "details") && sent(5, "facts/Setup", "tree"));
		// Not a group, a call or its members, nor a row below an array, which
		// stands for every element and no one value of them.
		for (const auto* name : {"facts", "Apply", "Measure", "gain", "Request", "Response", "offset"}) {
			CHECK(choose(name));
			openMenu();
			CHECK(!watch->property("offered").toBool() && !plot->property("offered").toBool());
			closeMenu();
		}
		// A group has no Details, and a member no ID of its own.
		CHECK(choose("facts"));
		openMenu();
		CHECK(!details->property("offered").toBool() && !copyId->property("offered").toBool());
		closeMenu();
		CHECK(choose("rateHz"));
		openMenu();
		CHECK(copyId->property("offered").toBool() && !copyId->property("enabled").toBool());
		closeMenu();
		viewer->setProperty("reloadable", false);
		CHECK(choose("Volts"));
		openMenu();
		CHECK(!details->property("enabled").toBool() && !inTree->property("enabled").toBool() &&
		      details->property("text").toString() == QStringLiteral("Show &details (not connected)") &&
		      inTree->property("text").toString() == QStringLiteral("Show in the Device &tree (not connected)") &&
		      !watch->property("enabled").toBool() && !plot->property("enabled").toBool() &&
		      watch->property("text").toString() == QStringLiteral("Add to &Watchlist (not connected)") &&
		      plot->property("text").toString() == QStringLiteral("Add to the Pl&ot (not connected)"));
		closeMenu();
		viewer->setProperty("endpointsShown", false);
	}

	viewer->setProperty("content", contentBefore);
	viewer->setProperty("mode", modeBefore);
	CHECK(await([&] { return !row("facts"); }));
	panel->setVisible(true);
	window->resize(sizeBefore);
	CHECK(await([&] { return window->size() == sizeBefore; }));
}

void press(QObject* target, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	QKeyEvent down(QEvent::KeyPress, key, modifiers);
	QKeyEvent up(QEvent::KeyRelease, key, modifiers);
	QCoreApplication::sendEvent(target, &down);
	QCoreApplication::sendEvent(target, &up);
}

// The hex grid on its own: its layout by width, the cursor and the selection
// by key, Copy as in every form, Go to and Select block with their refusals,
// the inspector in both byte orders, a codec's region, the copy limit, Tab
// between the panes and the menu from the keyboard.
void hexView()
{
	using telemetry::ux::HexView;
	QByteArray bytes;
	for (int i = 0; i < 300; ++i)
		bytes.append(static_cast<char>(i));
	HexView view;
	view.setSize(QSizeF(3000, 600));
	view.setBytes(bytes);
	CHECK(view.bytesPerRow() == 32 && view.textColumn() && view.rowCount() == 10 && view.size() == 300);
	view.setSize(QSizeF(160, 600));
	CHECK(view.bytesPerRow() == 8 && !view.textColumn());
	view.setSize(QSizeF(3000, 600));
	CHECK(view.bytesPerRow() == 32);

	// Find, in every kind: the match becomes the selection; next and previous
	// go round once, and say so; the count and the match's place in it.
	view.moveTo(0);
	CHECK(view.find(QStringLiteral("0A 0B"), QStringLiteral("hex")).isEmpty());
	CHECK(view.selectionStart() == 10 && view.selectionLength() == 2 && view.cursor() == 10);
	CHECK(view.matchCount() == 2 && view.matchIndex() == 1 && !view.counting());
	CHECK(view.find(QStringLiteral("0x0A,0x0B"), QStringLiteral("hex")).isEmpty() && view.selectionStart() == 266 &&
	      view.matchIndex() == 2);
	CHECK(view.find(QStringLiteral("0a0b"), QStringLiteral("hex")) == QStringLiteral("Wrapped to the start") &&
	      view.selectionStart() == 10);
	CHECK(view.find(QStringLiteral("0A 0B"), QStringLiteral("hex"), 4, false) == QStringLiteral("Wrapped to the end") &&
	      view.selectionStart() == 266);
	CHECK(view.find(QStringLiteral("ABC"), QStringLiteral("hex")).startsWith(QStringLiteral("Hex is pairs")));
	CHECK(view.find(QStringLiteral("FF FF"), QStringLiteral("hex")) == QStringLiteral("Not found"));
	view.moveTo(0);
	CHECK(view.find(QStringLiteral("ABC"), QStringLiteral("text")).isEmpty() && view.selectionStart() == 65 &&
	      view.selectionLength() == 3);
	CHECK(view.find(QStringLiteral("70000"), QStringLiteral("integer"), 2).contains(QStringLiteral("does not fit")));
	CHECK(view.find(QStringLiteral("x"), QStringLiteral("integer"), 2).startsWith(QStringLiteral("Not an integer")));
	view.clearFind();
	CHECK(view.matchCount() == 0 && view.matchIndex() == 0);
	{
		// Numbers in the inspector's byte order: 1000 is E8 03 little-endian,
		// 03 E8 big-endian; 1.5f is 00 00 C0 3F.
		QByteArray numbers(32, '\0');
		numbers[8] = static_cast<char>(0xe8);
		numbers[9] = 0x03;
		numbers[20] = static_cast<char>(0xc0);
		numbers[21] = 0x3f;
		HexView probe;
		probe.setSize(QSizeF(3000, 600));
		probe.setBytes(numbers);
		CHECK(probe.find(QStringLiteral("1000"), QStringLiteral("integer"), 2).isEmpty() && probe.selectionStart() == 8);
		// The only match again: next goes round to it, and says so.
		CHECK(probe.find(QStringLiteral("0x3E8"), QStringLiteral("integer"), 2) == QStringLiteral("Wrapped to the start") &&
		      probe.selectionStart() == 8);
		CHECK(probe.find(QStringLiteral("1.5"), QStringLiteral("float"), 4).isEmpty() && probe.selectionStart() == 18 &&
		      probe.selectionLength() == 4);
		probe.setBigEndian(true);
		CHECK(probe.find(QStringLiteral("1000"), QStringLiteral("integer"), 2) == QStringLiteral("Not found"));
		CHECK(probe.pattern(QStringLiteral("1000"), QStringLiteral("integer"), 4, nullptr) == QByteArray::fromHex("000003e8"));
		CHECK(probe.pattern(QStringLiteral("-1"), QStringLiteral("integer"), 1, nullptr) == QByteArray::fromHex("ff"));
		for (const bool bigEndian : {false, true}) {
			probe.setBigEndian(bigEndian);
			for (const int width : {1, 2, 4}) {
				const auto limit = quint64{1} << (8 * width);
				QString error;
				CHECK(probe.pattern(QString::number(limit - 1), QStringLiteral("integer"), width, &error) ==
				          QByteArray(width, static_cast<char>(0xff)) && error.isEmpty());
				CHECK(probe.pattern(QString::number(-static_cast<qint64>(limit / 2)), QStringLiteral("integer"),
				                    width, &error).size() == width && error.isEmpty());
				for (const auto& overflow : {QStringLiteral("18446744073709551615"),
				                             QStringLiteral("0xFFFFFFFFFFFFFFFF"), QString::number(limit),
				                             QString::number(-static_cast<qint64>(limit / 2) - 1)}) {
					error.clear();
					CHECK(probe.pattern(overflow, QStringLiteral("integer"), width, &error).isEmpty() &&
					      error.contains(QStringLiteral("does not fit")));
					CHECK(probe.patternBytes(overflow, QStringLiteral("integer"), width) == -1);
					const auto selected = probe.selectionStart();
					const auto length = probe.selectionLength();
					CHECK(probe.find(overflow, QStringLiteral("integer"), width).contains(QStringLiteral("does not fit")) &&
					      probe.selectionStart() == selected && probe.selectionLength() == length);
				}
			}
			QString error;
			CHECK(probe.pattern(QStringLiteral("18446744073709551615"), QStringLiteral("integer"), 8, &error) ==
			          QByteArray(8, static_cast<char>(0xff)) && error.isEmpty());
			CHECK(probe.pattern(QStringLiteral("-9223372036854775808"), QStringLiteral("integer"), 8, &error) ==
			          QByteArray::fromHex(bigEndian ? "8000000000000000" : "0000000000000080") && error.isEmpty());
		}
	}

	// Keys move the cursor; Shift extends the selection.
	view.moveTo(0);
	press(&view, Qt::Key_Right);
	CHECK(view.cursor() == 1 && view.selectionLength() == 0);
	for (int i = 0; i < 3; ++i)
		press(&view, Qt::Key_Right, Qt::ShiftModifier);
	CHECK(view.selectionStart() == 1 && view.selectionLength() == 4 && view.cursor() == 4);
	CHECK(view.status() == QStringLiteral("0x0004 (4) · 4 bytes, 0x0001–0x0004"));
	CHECK(view.accessibleText().contains(QStringLiteral("4 bytes selected, 1 to 4.")));
	CHECK(view.textAs(QStringLiteral("hex")) == QStringLiteral("01 02 03 04"));
	CHECK(view.textAs(QStringLiteral("hexCompact")) == QStringLiteral("01020304"));
	CHECK(view.textAs(QStringLiteral("base64")) == QStringLiteral("AQIDBA=="));
	CHECK(view.textAs(QStringLiteral("offset")) == QStringLiteral("0x0001"));
	CHECK(view.textAs(QStringLiteral("offsetLength")) == QStringLiteral("0x0001, 4"));
	CHECK(view.textAs(QStringLiteral("c")) == QStringLiteral("const uint8_t data[4] = {\n    0x01, 0x02, 0x03, 0x04\n};"));
	press(&view, Qt::Key_Escape);
	CHECK(view.selectionLength() == 0 && view.cursor() == 4);
	press(&view, Qt::Key_Down);
	CHECK(view.cursor() == 36);
	press(&view, Qt::Key_Home);
	CHECK(view.cursor() == 32);
	press(&view, Qt::Key_End, Qt::ControlModifier);
	CHECK(view.cursor() == 299);
	press(&view, Qt::Key_A, Qt::ControlModifier);
	CHECK(view.selectionStart() == 0 && view.selectionLength() == 300);

	// Go to, in every form it takes, and its refusals.
	CHECK(view.goTo(QStringLiteral("0x20")).isEmpty() && view.cursor() == 32 && view.selectionLength() == 0);
	CHECK(view.goTo(QStringLiteral("40h")).isEmpty() && view.cursor() == 64);
	CHECK(view.goTo(QStringLiteral("100")).isEmpty() && view.cursor() == 100);
	CHECK(view.goTo(QStringLiteral("+0x10")).isEmpty() && view.cursor() == 116);
	CHECK(view.goTo(QStringLiteral("-16")).isEmpty() && view.cursor() == 100);
	CHECK(view.goTo(QStringLiteral("end-16")).isEmpty() && view.cursor() == 284);
	CHECK(view.goTo(QStringLiteral("end")).isEmpty() && view.cursor() == 299);
	CHECK(view.goTo(QStringLiteral("zz")).startsWith(QStringLiteral("Not an offset")) && view.cursor() == 299);
	CHECK(view.goTo(QStringLiteral("0x999")) == QStringLiteral("Not in this file: 0 to 0x12B."));
	CHECK(!view.goTo(QString()).isEmpty());

	// Select a block by length or by its end.
	CHECK(view.selectBlock(QStringLiteral("0x10"), QStringLiteral("8"), false).isEmpty() &&
	      view.selectionStart() == 16 && view.selectionLength() == 8);
	CHECK(view.selectBlock(QStringLiteral("0x10"), QStringLiteral("0x13"), true).isEmpty() &&
	      view.selectionStart() == 16 && view.selectionLength() == 4);
	CHECK(!view.selectBlock(QStringLiteral("0x10"), QStringLiteral("0x8"), true).isEmpty());
	CHECK(!view.selectBlock(QStringLiteral("0x120"), QStringLiteral("100"), false).isEmpty());
	// Valid qint64 inputs can still overflow once made relative to the cursor
	// or added as a block length. Refusal keeps both cursor and selection.
	const auto beforeCursor = view.cursor();
	const auto beforeStart = view.selectionStart();
	const auto beforeLength = view.selectionLength();
	for (const auto& expression : {QStringLiteral("+9223372036854775807"),
	                              QStringLiteral("end+9223372036854775807")}) {
		QString error;
		CHECK(view.evaluate(expression, &error) == -1 && !error.isEmpty());
		CHECK(!view.goTo(expression).isEmpty());
		CHECK(view.cursor() == beforeCursor && view.selectionStart() == beforeStart &&
		      view.selectionLength() == beforeLength);
	}
	for (const auto& start : {QStringLiteral("16"), QStringLiteral("9223372036854775807")}) {
		CHECK(!view.selectBlock(start, QStringLiteral("9223372036854775807"), false).isEmpty());
		CHECK(view.cursor() == beforeCursor && view.selectionStart() == beforeStart &&
		      view.selectionLength() == beforeLength);
	}
	view.selectRange(17, std::numeric_limits<qint64>::max());
	CHECK(view.selectionStart() == 17 && view.cursor() == 299 && view.selectionLength() == 283);

	// The inspector at E8 03 00 00: 1000 little-endian, its bytes the other way big-endian.
	QByteArray value(16, '\0');
	value[4] = static_cast<char>(0xe8);
	value[5] = 0x03;
	view.setBytes(value);
	view.moveTo(4);
	const auto read = [&](const QString& type) {
		for (const auto& row : view.inspector())
			if (row.toMap().value(QStringLiteral("type")).toString() == type)
				return row.toMap().value(QStringLiteral("value")).toString();
		return QStringLiteral("(none)");
	};
	CHECK(read(QStringLiteral("int16")) == QStringLiteral("1000") && read(QStringLiteral("uint32")) == QStringLiteral("1000"));
	CHECK(read(QStringLiteral("int8")) == QStringLiteral("-24") && read(QStringLiteral("uint8")) == QStringLiteral("232"));
	CHECK(read(QStringLiteral("bits")) == QStringLiteral("1110 1000"));
	CHECK(read(QStringLiteral("time_t32")) == QStringLiteral("1970-01-01 00:16:40 UTC"));
	view.setBigEndian(true);
	CHECK(read(QStringLiteral("uint16")) == QStringLiteral("59395") && read(QStringLiteral("int16")) == QStringLiteral("-6141"));
	view.moveTo(12);
	CHECK(read(QStringLiteral("uint64")) == QStringLiteral("—") && read(QStringLiteral("uint32")) == QStringLiteral("0"));
	view.setBigEndian(false);

	// A codec's region names the bytes at the cursor.
	view.setRegions({QVariantMap{{QStringLiteral("offset"), 0}, {QStringLiteral("length"), 8},
	                             {QStringLiteral("name"), QStringLiteral("magic")},
	                             {QStringLiteral("path"), QStringLiteral("header › magic")},
	                             {QStringLiteral("kind"), QStringLiteral("field")}}});
	view.moveTo(3);
	CHECK(view.status().contains(QStringLiteral("In: header › magic · 8 bytes at 0x0000")));
	CHECK(view.accessibleText().contains(QStringLiteral("In header › magic")));
	view.moveTo(9);
	CHECK(!view.status().contains(QStringLiteral("In:")));

	// Copying more than 1 MiB is refused with a reason; less is copied.
	view.setBytes(QByteArray(HexView::maxCopyBytes + 1, 'x'));
	view.selectAll();
	CHECK(!view.copy(QStringLiteral("hex")) && view.notice().startsWith(QStringLiteral("Copy is limited to 1 MiB")));
	view.selectRange(0, 3);
	CHECK(view.copy(QStringLiteral("text")) && view.notice().isEmpty());
	CHECK(QGuiApplication::clipboard()->text() == QStringLiteral("xxx"));

	// Tab: hex, then text, then out of the grid.
	view.moveTo(0);
	CHECK(!view.textPane());
	QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
	QCoreApplication::sendEvent(&view, &tab);
	CHECK(view.textPane() && tab.isAccepted());
	QKeyEvent again(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
	QCoreApplication::sendEvent(&view, &again);
	CHECK(view.textPane() && !again.isAccepted());
	press(&view, Qt::Key_Backtab);
	CHECK(!view.textPane());

	// The Menu key and Shift+F10 ask for the context menu.
	int menus = 0;
	QObject::connect(&view, &HexView::contextMenuRequested, &view, [&](qreal, qreal) {
		++menus;
	});
	press(&view, Qt::Key_Menu);
	press(&view, Qt::Key_F10, Qt::ShiftModifier);
	CHECK(menus == 2);

	// Offsets in decimal: wider, and the status keeps the hex.
	view.setBytes(bytes);
	view.setDecimalOffsets(true);
	CHECK(view.decimalOffsets() && view.textAs(QStringLiteral("offset")) == QStringLiteral("0x0000"));

	// An empty file: nothing to move to, the status says so.
	view.setBytes({});
	press(&view, Qt::Key_Right);
	CHECK(view.cursor() == 0 && view.rowCount() == 0 && view.status() == QStringLiteral("This file is empty."));
}

void asyncMatchLifetime()
{
	using telemetry::ux::HexView;
	auto* view = new HexView;
	view->setBytes(QByteArray(HexView::countInlineBytes + 1, 'x'));
	QPointer<HexView> alive(view);
	unsigned completed = 0;
	// The queued worker publication is independent of find()'s stack: a
	// receiver may close the viewer when its count has finished.
	QObject::connect(view, &HexView::matchesChanged, QCoreApplication::instance(), [&] {
		if (view->counting())
			return;
		++completed;
		delete view;
		view = nullptr;
	});
	CHECK(view->find(QStringLiteral("not-present"), QStringLiteral("text")) == QStringLiteral("Not found"));
	CHECK(alive && alive->counting());
	CHECK(await([&] { return alive.isNull(); }));
	CHECK(completed == 1);
}

// Types text as keys with that text, as a keyboard does.
void type(QObject* target, const QString& text)
{
	for (const QChar c : text) {
		const auto upper = c.toUpper().unicode();
		const int key = upper >= 'A' && upper <= 'Z' ? Qt::Key_A + (upper - 'A')
		                : upper >= '0' && upper <= '9' ? Qt::Key_0 + (upper - '0')
		                                             : Qt::Key_unknown;
		QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier, QString(c));
		QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier, QString(c));
		QCoreApplication::sendEvent(target, &down);
		QCoreApplication::sendEvent(target, &up);
	}
}

// Next and Previous difference (F8, Shift+F8): the runs of bytes edited and
// not saved, one after another, each selected; past the last and before the
// first, said in words; none with nothing changed.
void hexDifferences(const QString& folder)
{
	using telemetry::ux::FileContent;
	using telemetry::ux::HexView;
	const auto path = folder + QStringLiteral("/differences.bin");
	{
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly) && file.write("0123456789ABCDEF") == 16);
	}
	FileContent content;
	content.setLocalFile(path);
	HexView view;
	view.setSize(QSizeF(3000, 600));
	view.setContent(&content);
	view.moveTo(0);
	CHECK(view.nextDifference(true) == QStringLiteral("No difference after the cursor.") && view.cursor() == 0);
	content.setEditing(true);
	view.moveTo(2);
	type(&view, QStringLiteral("4142"));
	view.moveTo(10);
	type(&view, QStringLiteral("5A"));
	content.setEditing(false);
	CHECK(content.editedBytes() == 3);
	view.moveTo(0);
	CHECK(view.nextDifference(true).isEmpty() && view.selectionStart() == 2 && view.selectionLength() == 2);
	press(&view, Qt::Key_F8);
	CHECK(view.selectionStart() == 10 && view.selectionLength() == 0 && view.cursor() == 10);
	CHECK(view.nextDifference(true) == QStringLiteral("No difference after the cursor.") &&
	      view.notice() == QStringLiteral("No difference after the cursor.") && view.cursor() == 10);
	press(&view, Qt::Key_F8, Qt::ShiftModifier);
	CHECK(view.selectionStart() == 2 && view.selectionLength() == 2);
	CHECK(view.nextDifference(false) == QStringLiteral("No difference before the cursor."));
	// From a run's first byte, that run; from inside one, the next; from the
	// file's end, the one before.
	view.moveTo(2);
	CHECK(view.nextDifference(true).isEmpty() && view.selectionStart() == 2 && view.selectionLength() == 2);
	view.moveTo(3);
	CHECK(view.nextDifference(true).isEmpty() && view.cursor() == 10);
	view.moveTo(15);
	CHECK(view.nextDifference(false).isEmpty() && view.cursor() == 10);
	// A run of one byte landed on is passed by the next F8, a cursor put
	// there by hand is not.
	view.moveTo(10);
	CHECK(view.nextDifference(true).isEmpty() && view.cursor() == 10);
	CHECK(!view.nextDifference(true).isEmpty() && view.cursor() == 10);
	// The first byte of the file is a run at the cursor too.
	content.setEditing(true);
	view.moveTo(0);
	type(&view, QStringLiteral("39"));
	content.setEditing(false);
	view.moveTo(0);
	CHECK(view.nextDifference(true).isEmpty() && view.cursor() == 0 && view.selectionLength() == 0);
	CHECK(view.nextDifference(true).isEmpty() && view.selectionStart() == 2);
	content.discard();
	view.moveTo(0);
	CHECK(view.nextDifference(true) == QStringLiteral("No difference after the cursor."));
}

// Editing in the grid: nothing until Edit; then two hex digits write a byte
// and move on, a letter in the text column writes one; one Ctrl+Z takes back
// what was typed in one go, Ctrl+Y brings it back; the status says a byte at
// the cursor is edited and not saved.
void hexEditing(const QString& folder)
{
	using telemetry::ux::FileContent;
	using telemetry::ux::HexView;
	const auto path = folder + QStringLiteral("/editing.bin");
	{
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly) && file.write("ABCDEFGH") == 8);
	}
	FileContent content;
	content.setLocalFile(path);
	HexView view;
	view.setSize(QSizeF(3000, 600));
	view.setContent(&content);
	view.moveTo(0);
	type(&view, QStringLiteral("41"));
	CHECK(content.bytes() == QByteArray("ABCDEFGH") && view.cursor() == 0);
	content.setEditing(true);
	type(&view, QStringLiteral("5"));
	// The first digit is the byte's high one; the cursor stays for the second.
	CHECK(content.bytes().at(0) == 0x51 && view.cursor() == 0 && content.editedBytes() == 1);
	type(&view, QStringLiteral("a"));
	CHECK(content.bytes().at(0) == 0x5A && view.cursor() == 1);
	// The grid lets go of its copy before each edit and reads without
	// detaching: typing writes in place, never copying the file.
	const auto* buffer = content.bytes().constData();
	type(&view, QStringLiteral("42"));
	CHECK(content.bytes().constData() == buffer && content.bytes().at(1) == 0x42);
	press(&view, Qt::Key_Left);
	press(&view, Qt::Key_Tab);
	type(&view, QStringLiteral("z"));
	CHECK(content.bytes().startsWith("Zz") && view.cursor() == 2 && content.editedBytes() == 2);
	view.moveTo(1);
	CHECK(view.status().contains(QStringLiteral("Edited, not saved")));
	// One step for what was typed in one go. Ctrl+Z and Ctrl+Y are the
	// window's UndoRouter's (UR-1), never the grid's own: here they do nothing.
	press(&view, Qt::Key_Z, Qt::ControlModifier);
	CHECK(content.bytes().startsWith("Zz") && content.editedBytes() == 2 && content.history()->canUndo());
	CHECK(content.history()->undo());
	CHECK(content.bytes() == QByteArray("ABCDEFGH") && content.editedBytes() == 0 && !content.history()->canUndo());
	press(&view, Qt::Key_Y, Qt::ControlModifier);
	CHECK(content.bytes() == QByteArray("ABCDEFGH"));
	CHECK(content.history()->redo());
	CHECK(content.bytes().startsWith("Zz") && content.editedBytes() == 2);
	// While the host writes the copy to the device its steps wait, in words.
	content.setWriting(true);
	CHECK(!content.history()->canUndo() &&
	      content.history()->blockedReason() == QStringLiteral("Wait for editing.bin to finish writing to the device.") &&
	      !content.history()->undo() && content.bytes().startsWith("Zz"));
	content.setWriting(false);
	CHECK(content.history()->canUndo() && content.history()->blockedReason().isEmpty());
	// A letter outside the printable range is not typed; a hex digit in the
	// text column is a letter there.
	view.moveTo(7);
	type(&view, QStringLiteral("7"));
	CHECK(content.bytes().at(7) == '7' && view.cursor() == 7);
	CHECK(content.save().isEmpty() && !content.modified());
	QFile saved(path);
	CHECK(saved.open(QIODevice::ReadOnly) && saved.readAll() == QByteArray("ZzCDEFG7"));
	content.setEditing(false);
	type(&view, QStringLiteral("q"));
	CHECK(content.bytes() == QByteArray("ZzCDEFG7"));

	// Paste over the bytes: hex in the hex column, written from the cursor,
	// never past the file's end or a selection; bad hex refused in words.
	auto* clipboard = QGuiApplication::clipboard();
	clipboard->setText(QStringLiteral("41 42"));
	CHECK(view.paste() == QStringLiteral("Turn on Edit to paste over the bytes.") && content.bytes() == QByteArray("ZzCDEFG7"));
	content.setEditing(true);
	press(&view, Qt::Key_Backtab);
	view.moveTo(1);
	press(&view, Qt::Key_V, Qt::ControlModifier);
	CHECK(content.bytes() == QByteArray("ZABDEFG7") && view.cursor() == 3 && view.notice() == QStringLiteral("Pasted 2 bytes") &&
	      view.outcome() == QStringLiteral("done"));
	view.moveTo(6);
	clipboard->setText(QStringLiteral("31 32 33"));
	CHECK(view.paste() == QStringLiteral("Pasted 2 of 3 bytes: the rest would pass the file's end") &&
	      content.bytes() == QByteArray("ZABDEF12") && view.outcome() == QStringLiteral("partial"));
	view.selectRange(0, 2);
	clipboard->setText(QStringLiteral("616263"));
	CHECK(view.paste() == QStringLiteral("Pasted 2 of 3 bytes: as many as are selected") && content.bytes().startsWith("ab"));
	view.selectRange(2, 3);
	clipboard->setText(QStringLiteral("2D"));
	CHECK(view.paste() == QStringLiteral("Pasted 1 of the 3 selected bytes") && content.bytes() == QByteArray("ab-DEF12"));
	clipboard->setText(QStringLiteral("4G"));
	CHECK(view.paste().startsWith(QStringLiteral("Not pasted:")) && content.bytes() == QByteArray("ab-DEF12") &&
	      view.outcome() == QStringLiteral("refused"));
	// In the text column the text is UTF-8, as Find reads text.
	press(&view, Qt::Key_Tab);
	view.moveTo(3);
	clipboard->setText(QString::fromUtf8("\xC3\xA9"));
	CHECK(view.paste() == QStringLiteral("Pasted 2 bytes") && content.bytes() == QByteArray("ab-\xC3\xA9" "F12"));
	// One step each: an undo takes back the last paste, the next the one before.
	content.history()->undo();
	CHECK(content.bytes() == QByteArray("ab-DEF12"));
	content.history()->undo();
	CHECK(content.bytes() == QByteArray("abBDEF12"));
	content.discard();
	content.setEditing(false);
}

// Replace: the first press finds, the next writes over and finds on; all at
// once is one step to undo; another length, or without Edit, is refused.
void hexReplacing(const QString& folder)
{
	using telemetry::ux::FileContent;
	using telemetry::ux::HexView;
	const auto path = folder + QStringLiteral("/replace.bin");
	{
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly) && file.write("ab-ab-ab") == 8);
	}
	FileContent content;
	content.setLocalFile(path);
	HexView view;
	view.setSize(QSizeF(3000, 600));
	view.setContent(&content);
	const auto text = QStringLiteral("text");
	const auto ab = QStringLiteral("ab");
	const auto xy = QStringLiteral("XY");
	CHECK(view.replace(ab, text, 4, xy, false) == QStringLiteral("Turn on Edit to replace."));
	content.setEditing(true);
	// A value outside the selected width must never become truncated replacement bytes.
	for (const int width : {1, 2, 4}) {
		const auto original = content.bytes();
		const auto cursor = view.cursor();
		const auto selection = view.selectionLength();
		for (const bool all : {false, true}) {
			CHECK(view.replace(QStringLiteral("97"), QStringLiteral("integer"), width,
			                   QStringLiteral("18446744073709551615"), all).contains(QStringLiteral("does not fit")));
			CHECK(view.outcome() == QStringLiteral("refused") && content.bytes() == original &&
			      !content.modified() && !content.history()->canUndo() && view.cursor() == cursor &&
			      view.selectionLength() == selection);
		}
	}
	CHECK(view.replace(ab, text, 4, QStringLiteral("XYZ"), false).startsWith(QStringLiteral("The replacement is 3 bytes")) &&
	      view.outcome() == QStringLiteral("refused"));
	CHECK(view.patternBytes(QStringLiteral("XYZ"), text, 4) == 3 && view.patternBytes(QStringLiteral("4G"), QStringLiteral("hex"), 4) == -1 &&
	      view.patternBytes(QStringLiteral("7"), QStringLiteral("integer"), 2) == 2);
	CHECK(view.replace(ab, text, 4, QString(), false) == QStringLiteral("Enter what to write instead."));
	CHECK(view.replace(ab, text, 4, xy, false).isEmpty() && view.selectionStart() == 0 &&
	      content.bytes() == QByteArray("ab-ab-ab"));
	CHECK(view.replace(ab, text, 4, xy, false) == QStringLiteral("Replaced; the next one selected") &&
	      content.bytes() == QByteArray("XY-ab-ab") && view.selectionStart() == 3);
	CHECK(view.replace(ab, text, 4, ab, true) == QStringLiteral("The replacement is what is found: nothing would change.") &&
	      view.outcome() == QStringLiteral("refused"));
	CHECK(view.replace(ab, text, 4, xy, true) == QStringLiteral("Replaced 2") && content.bytes() == QByteArray("XY-XY-XY") &&
	      view.outcome() == QStringLiteral("done"));
	content.history()->undo();
	CHECK(content.bytes() == QByteArray("XY-ab-ab"));
	content.history()->undo();
	CHECK(content.bytes() == QByteArray("ab-ab-ab") && !content.modified());
	// One byte: Replace writes a one-byte match too, in either column's kind.
	view.clearFind();
	view.moveTo(0);
	const auto dash = QStringLiteral("-");
	CHECK(view.replace(dash, text, 4, QStringLiteral("+"), false).isEmpty() && view.cursor() == 2);
	CHECK(view.replace(dash, text, 4, QStringLiteral("+"), false) == QStringLiteral("Replaced; the next one selected") &&
	      content.bytes() == QByteArray("ab+ab-ab") && view.cursor() == 5);
	CHECK(view.replace(QStringLiteral("2D"), QStringLiteral("hex"), 4, QStringLiteral("2A"), false) ==
	          QStringLiteral("Replaced; no more matches") &&
	      content.bytes() == QByteArray("ab+ab*ab"));
	content.history()->undo();
	content.history()->undo();
	CHECK(content.bytes() == QByteArray("ab-ab-ab") && !content.modified());
	// Hex as Find reads it; matches never overlap.
	CHECK(view.replace(QStringLiteral("2D"), QStringLiteral("hex"), 4, QStringLiteral("2B"), true) ==
	          QStringLiteral("Replaced 2") &&
	      content.bytes() == QByteArray("ab+ab+ab"));
	CHECK(view.replace(QStringLiteral("zz"), text, 4, QStringLiteral("QQ"), true) == QStringLiteral("Not found"));
}

// The pictograms: each name draws in the colour given, undo's arrow on the
// left and redo's on the right; an unknown name draws nothing.
void toolIcons()
{
	using telemetry::ux::ToolIcon;
	const auto drawn = [](const QString& name) {
		ToolIcon icon;
		icon.setSize(QSizeF(24, 24));
		icon.setName(name);
		icon.setColor(QColor(255, 0, 0));
		QImage image(24, 24, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		QPainter painter(&image);
		icon.paint(&painter);
		painter.end();
		return image;
	};
	const auto ink = [](const QImage& image, int x, int y) {
		const QRgb pixel = image.pixel(x, y);
		return qAlpha(pixel) > 128 && qRed(pixel) > 128 && qGreen(pixel) < 64;
	};
	const auto inked = [&](const QImage& image) {
		int count = 0;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
				count += ink(image, x, y) ? 1 : 0;
		return count;
	};
	for (const char* name : {"edit", "save", "undo", "redo", "lock", "error", "info", "copy", "clear", "folder", "file", "fileCodec", "fileText", "fileTable",
	                         "fileJson", "fileDescriptor", "fileValues", "fileIdentity", "fileSession", "fileCapability"})
		CHECK(inked(drawn(QString::fromLatin1(name))) > 20);
	CHECK(inked(drawn(QStringLiteral("nothing"))) == 0);
	const auto undo = drawn(QStringLiteral("undo"));
	const auto redo = drawn(QStringLiteral("redo"));
	CHECK(ink(undo, 5, 9) && !ink(undo, 19, 9) && ink(redo, 19, 9) && !ink(redo, 5, 9));
}

// A pictogram that cannot act says why (FL-1a): its reason in brackets after
// its name in the tooltip, which shows on hover though it is disabled, and as
// its accessible description; enabled again, its name and shortcut only.
void toolReasons()
{
	QQmlApplicationEngine engine;
	engine.loadData(QByteArrayLiteral(R"(
import QtQuick
import QtQuick.Controls
import Telemetry.UX
Window {
    width: 200; height: 120; visible: true
    property alias tool: tool
    IconToolButton {
        id: tool
        objectName: "reasonTool"
        x: 40; y: 40
        iconName: "refresh"
        text: "Refresh the device's file list"
        shortcutText: "Ctrl+R"
        enabled: false
        disabledReason: "not connected"
        // Off screen the platform asks for no hover effects; a desktop does.
        hoverEnabled: true
    }
}
)"));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	auto* tool = window ? window->findChild<QQuickItem*>(QStringLiteral("reasonTool")) : nullptr;
	CHECK(window && tool);
	const auto value = [&](const char* source) {
		QQmlExpression code(qmlContext(tool), tool, QString::fromLatin1(source));
		return code.evaluate();
	};
	CHECK(value("ToolTip.text").toString() == QStringLiteral("Refresh the device's file list (not connected)"));
	CHECK(value("Accessible.description").toString() == QStringLiteral("not connected"));
	CHECK(value("Accessible.name").toString() == QStringLiteral("Refresh the device's file list"));
	CHECK(QTest::qWaitForWindowExposed(window));
	QTest::mouseMove(window, QPoint(5, 5));
	QTest::mouseMove(window, tool->mapToScene(QPointF(tool->width() / 2, tool->height() / 2)).toPoint());
	CHECK(await([&] { return tool->property("hovered").toBool(); }, 3000));
	CHECK(await([&] { return value("ToolTip.toolTip.visible").toBool(); }, 3000));
	tool->setProperty("enabled", true);
	CHECK(value("ToolTip.text").toString() == QStringLiteral("Refresh the device's file list (Ctrl+R)"));
	CHECK(value("Accessible.description").toString().isEmpty() && !tool->property("reasonShown").toBool());
	// Disabled without a reason: the name alone, nothing invented.
	tool->setProperty("disabledReason", QString());
	tool->setProperty("enabled", false);
	CHECK(value("ToolTip.text").toString() == QStringLiteral("Refresh the device's file list (Ctrl+R)"));
	CHECK(value("Accessible.description").toString().isEmpty());
	QTest::mouseMove(window, QPoint(195, 115));
	CHECK(await([&] { return !tool->property("hovered").toBool(); }, 3000));
}
// The Viewer's Text mode selects as an editor does: one selection across the
// lines, by the mouse and the keys, and Copy takes exactly it. Events only
// through the window (off screen: the clipboard is the program's own).
void textSelection(const QString& folder)
{
	CHECK(QGuiApplication::platformName() == QStringLiteral("offscreen"));
	const auto emoji = QString::fromUcs4(U"\U0001F600");
	const auto accented = QStringLiteral("e") + QChar(0x0301);
	QStringList text{
	    QStringLiteral("zero"),
	    QStringLiteral("alpha beta gamma"),
	    QStringLiteral("one two three"),
	    QStringLiteral("\tindented\twith tabs"),
	    QString(),
	    QStringLiteral("em ") + emoji + QStringLiteral(" and ") + accented + QStringLiteral(" done"),
	    QStringLiteral("word ").repeated(40),
	    QStringLiteral("seventh line here"),
	    QString(10050, QLatin1Char('x')),
	    QStringLiteral("after the long one"),
	};
	for (int row = 10; row < 200; ++row)
		text << QStringLiteral("row %1 of the log").arg(row);
	const auto path = folder + QStringLiteral("/select.txt");
	const auto write = [&](const QStringList& lines) {
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly) && file.write(lines.join(QLatin1Char('\n')).toUtf8()) >= 0);
	};
	write(text);
	telemetry::ux::FileContent content;
	content.setLocalFile(path);
	CHECK(await([&] { return content.loaded(); }));

	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("textContent"), QVariant::fromValue<QObject*>(&content)}});
	engine.loadData(QByteArrayLiteral(R"(
import QtQuick
import QtQuick.Controls
import Telemetry.UX
ApplicationWindow {
    width: 500; height: 300; visible: true
    color: Theme.surfaceWindow
    required property var textContent
    TextPane { anchors.fill: parent; content: textContent }
}
)"));
	CHECK(engine.rootObjects().size() == 1);
	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	window->requestActivate();
	CHECK(await([&] { return window->isActive(); }, 3000));
	auto* pane = qobject_cast<QQuickItem*>(window->findChild<QObject*>(QStringLiteral("textPane")));
	auto* list = qobject_cast<QQuickItem*>(window->findChild<QObject*>(QStringLiteral("textLines")));
	CHECK(pane && list);
	CHECK(await([&] { return list->property("count").toInt() == text.size() && list->height() > 100; }));
	QTest::qWait(100);

	const auto row = [&](int line) {
		QQuickItem* item = nullptr;
		QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, line));
		return item;
	};
	const auto edit = [&](int line) -> QQuickItem* {
		if (auto* item = row(line))
			for (auto* child : item->childItems())
				if (QByteArray(child->metaObject()->className()).contains("TextEdit"))
					return child;
		return nullptr;
	};
	const auto top = [&] {
		QMetaObject::invokeMethod(list, "positionViewAtBeginning");
		list->setProperty("contentX", 0);
		QTest::qWait(30);
	};
	// The point in the window just right of the boundary before column.
	const auto at = [&](int line, int column, qreal into = 1) {
		auto* field = edit(line);
		CHECK(field);
		QRectF box;
		QMetaObject::invokeMethod(field, "positionToRectangle", Q_RETURN_ARG(QRectF, box), Q_ARG(int, column));
		return field->mapToScene(QPointF(box.x() + into, box.center().y())).toPoint();
	};
	const auto number = [&](int line) {
		auto* item = row(line);
		CHECK(item);
		return item->mapToScene(QPointF(8, 10)).toPoint();
	};
	auto* clipboard = QGuiApplication::clipboard();
	const auto copied = [&] {
		clipboard->setText(QStringLiteral("(nothing)"));
		QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
		return clipboard->text();
	};
	const auto pause = [] { QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 60); };
	const auto click = [&](const QPoint& point, Qt::KeyboardModifiers keys = Qt::NoModifier) {
		pause();
		QTest::mouseClick(window, Qt::LeftButton, keys, point);
	};
	const auto drag = [&](const QPoint& from, const QPoint& to) {
		pause();
		QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
		QTest::mouseMove(window, (from + to) / 2);
		QTest::mouseMove(window, to);
		QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
	};
	// The text from (a, x) to (b, y) as Copy takes it.
	const auto between = [&](int a, int x, int b, int y) {
		if (a == b)
			return text.at(a).mid(x, y - x);
		QStringList out{text.at(a).mid(x)};
		for (int line = a + 1; line < b; ++line)
			out << text.at(line);
		out << text.at(b).left(y);
		return out.join(QLatin1Char('\n'));
	};
	const auto current = [&] { return list->property("currentIndex").toInt(); };

	// Drag down from the middle of line 3 to the middle of line 8, and up.
	drag(at(2, 4), at(7, 7));
	CHECK(copied() == between(2, 4, 7, 7));
	CHECK(current() == 7);
	CHECK(pane->property("firstSelected").toInt() == 2 && pane->property("lastSelected").toInt() == 7);
	CHECK(edit(3)->property("selectedText").toString() == text.at(3));
	CHECK(edit(7)->property("selectedText").toString() == text.at(7).left(7));
	{
		QQmlExpression says(qmlContext(list), list, QStringLiteral("Accessible.description"));
		CHECK(says.evaluate().toString().startsWith(QStringLiteral("6 lines selected")));
	}
	drag(at(7, 7), at(2, 4));
	CHECK(copied() == between(2, 4, 7, 7) && current() == 2);
	// Within one line, and a click alone clears it.
	drag(at(1, 6), at(1, 10));
	CHECK(copied() == QStringLiteral("beta") && current() == 1);
	click(at(2, 3));
	CHECK(current() == 2 && copied() == text.at(2) && pane->property("anchorLine").toInt() == -1);
	// Shift+click extends from the caret, again from the same anchor.
	click(at(7, 3), Qt::ShiftModifier);
	CHECK(copied() == between(2, 3, 7, 3) && current() == 7);
	click(at(1, 2), Qt::ShiftModifier);
	CHECK(copied() == between(1, 2, 2, 3) && current() == 1);
	// Right click inside keeps the selection, outside moves the caret; the menu.
	auto* menu = window->findChild<QObject*>(QStringLiteral("textMenu"));
	QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, at(2, 1));
	CHECK(await([&] { return menu->property("visible").toBool(); }, 3000));
	CHECK(pane->property("anchorLine").toInt() == 2);
	QMetaObject::invokeMethod(menu, "close");
	CHECK(await([&] { return !menu->property("visible").toBool(); }, 3000));
	QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, at(7, 2));
	CHECK(await([&] { return menu->property("visible").toBool(); }, 3000));
	CHECK(current() == 7 && pane->property("anchorLine").toInt() == -1);
	QMetaObject::invokeMethod(menu, "close");
	CHECK(await([&] { return !menu->property("visible").toBool(); }, 3000));

	// Past the bottom edge the view scrolls on and the selection with it.
	top();
	pause();
	const auto start = at(1, 0);
	QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
	QTest::mouseMove(window, QPoint(120, window->height() + 10));
	const auto y = [&] { return list->property("contentY").toReal(); };
	const auto y0 = y();
	QTest::qWait(300);
	const auto slow = y() - y0;
	CHECK(slow > 0);
	QTest::mouseMove(window, QPoint(120, window->height() + 200));
	const auto y1 = y();
	QTest::qWait(300);
	CHECK(y() - y1 > slow * 2);
	CHECK(await([&] { return current() == text.size() - 1; }, 20000));
	QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, QPoint(120, window->height() + 200));
	CHECK(copied().startsWith(between(1, 0, 3, int(text.at(3).size()))) && copied().contains(text.at(8)));
	const auto rested = y();
	QTest::qWait(150);
	CHECK(y() == rested);
	// Past the top edge, upwards.
	pause();
	QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, QPoint(150, 100));
	QTest::mouseMove(window, QPoint(150, -150));
	CHECK(await([&] { return current() == 0; }, 20000));
	QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, QPoint(150, -150));
	// Sideways too, unwrapped.
	top();
	pause();
	QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at(1, 0));
	QTest::mouseMove(window, QPoint(window->width() + 80, at(1, 0).y()));
	CHECK(await([&] { return list->property("contentX").toReal() > 200; }, 5000));
	QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier,
	                    QPoint(window->width() + 80, list->mapToScene(QPointF(0, 30)).toPoint().y()));
	top();

	// Double click takes a word, dragging on takes words; triple click a line.
	click(at(1, 7));
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at(1, 7));
	CHECK(copied() == QStringLiteral("beta"));
	pause();
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at(1, 7));
	QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at(1, 7));
	QTest::mouseMove(window, at(2, 5));
	QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at(2, 5));
	CHECK(copied() == between(1, 6, 2, 7));
	pause();
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at(2, 5));
	QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at(2, 5));
	QTest::mouseMove(window, at(1, 8));
	QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at(1, 8));
	CHECK(copied() == between(1, 6, 2, 7));
	pause();
	for (int i = 0; i < 3; ++i)
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at(2, 5));
	CHECK(copied() == text.at(2));

	// The numbers: a click takes the line, a drag takes lines, Shift up to it.
	click(number(2));
	CHECK(copied() == text.at(2));
	drag(number(1), number(4));
	CHECK(copied() == between(1, 0, 4, 0));
	click(number(7), Qt::ShiftModifier);
	CHECK(copied() == between(1, 0, 7, int(text.at(7).size())));
	drag(number(3), number(1));
	CHECK(copied() == between(1, 0, 3, int(text.at(3).size())));

	// The keys.
	const auto key = [&](Qt::Key code, Qt::KeyboardModifiers held = Qt::NoModifier) { QTest::keyClick(window, code, held); };
	top();
	click(at(1, 0));
	key(Qt::Key_Right);
	key(Qt::Key_Right, Qt::ShiftModifier);
	key(Qt::Key_Right, Qt::ShiftModifier);
	CHECK(copied() == QStringLiteral("lp"));
	key(Qt::Key_Left);
	key(Qt::Key_Right, Qt::ShiftModifier);
	CHECK(copied() == QStringLiteral("l"));
	key(Qt::Key_Home);
	key(Qt::Key_End, Qt::ShiftModifier);
	CHECK(copied() == text.at(1));
	key(Qt::Key_Home);
	key(Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(copied() == QStringLiteral("alpha "));
	key(Qt::Key_End);
	key(Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(copied() == QStringLiteral("gamma"));
	key(Qt::Key_Home);
	key(Qt::Key_Down, Qt::ShiftModifier);
	CHECK(copied() == between(1, 0, 2, 0) && current() == 2);
	key(Qt::Key_Up);
	CHECK(current() == 1 && pane->property("anchorLine").toInt() == -1);
	key(Qt::Key_Right, Qt::ShiftModifier);
	key(Qt::Key_Escape);
	CHECK(pane->property("anchorLine").toInt() == -1 && copied() == text.at(1));
	key(Qt::Key_PageDown);
	CHECK(current() > 8);
	key(Qt::Key_PageUp);
	CHECK(current() == 1);
	key(Qt::Key_End, Qt::ControlModifier);
	CHECK(current() == text.size() - 1 && row(text.size() - 1));
	key(Qt::Key_Home, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(current() == 0 && copied() == text.join(QLatin1Char('\n')));
	key(Qt::Key_Home, Qt::ControlModifier);
	key(Qt::Key_A, Qt::ControlModifier);
	CHECK(copied() == text.join(QLatin1Char('\n')));

	// A surrogate pair and a combining mark are one step each, never halves.
	top();
	click(at(5, 3));
	key(Qt::Key_Right, Qt::ShiftModifier);
	CHECK(copied() == emoji);
	click(at(5, int(text.at(5).indexOf(accented))));
	key(Qt::Key_Right, Qt::ShiftModifier);
	CHECK(copied() == accented);
	click(at(5, 3));
	key(Qt::Key_Right);
	key(Qt::Key_Left, Qt::ShiftModifier);
	CHECK(copied() == emoji);
	click(at(5, 3, 3));
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at(5, 3, 3));
	CHECK(copied() == emoji);
	// Tabs stay tabs; an empty line inside a selection shows its mark.
	drag(at(3, 0), at(5, 2));
	CHECK(copied() == between(3, 0, 5, 2) && copied().startsWith(QStringLiteral("\tindented\t")));
	{
		auto* mark = row(4)->findChild<QQuickItem*>(QStringLiteral("textEmptyMark"));
		CHECK(mark && mark->isVisible() && mark->width() > 1);
	}

	// A line longer than is shown: past its shown end Copy takes it whole.
	QMetaObject::invokeMethod(pane, "showLine", Q_ARG(QVariant, 9));
	QTest::qWait(30);
	CHECK(edit(8) && edit(9));
	drag(at(8, 3), at(9, 5));
	CHECK(copied() == between(8, 3, 9, 5) && copied().size() > 10000);
	click(at(9, 0));
	key(Qt::Key_Up);
	key(Qt::Key_Home);
	key(Qt::Key_Right);
	key(Qt::Key_End, Qt::ShiftModifier);
	CHECK(copied() == text.at(8).mid(1));

	// Wrapped: a wrapped line is one line in the clipboard.
	top();
	pane->setProperty("wrap", true);
	QTest::qWait(100);
	click(at(0, 0));
	QMetaObject::invokeMethod(pane, "showLine", Q_ARG(QVariant, 8));
	QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, 6), Q_ARG(int, 0));
	QTest::qWait(30);
	drag(at(6, 2), at(6, 150));
	CHECK(edit(6)->height() > 30 && copied() == text.at(6).mid(2, 148) && !copied().contains(QLatin1Char('\n')));
	// Down moves a row on the screen, within the line.
	click(at(6, 2));
	key(Qt::Key_Down, Qt::ShiftModifier);
	CHECK(current() == 6 && copied().size() > 20 && text.at(6).mid(2).startsWith(copied()));
	drag(at(6, 100), at(7, 7));
	CHECK(copied() == between(6, 100, 7, 7));
	pane->setProperty("wrap", false);
	QTest::qWait(100);

	// The current line's tint follows the caret.
	top();
	const auto tint = [&](int line) {
		auto* item = row(line);
		for (auto* child : item->childItems())
			if (QByteArray(child->metaObject()->className()) == "QQuickRectangle")
				return child->property("color").value<QColor>().alpha() > 0;
		return false;
	};
	drag(at(1, 2), at(6, 2));
	CHECK(tint(6) && !tint(1) && !tint(3));
	drag(at(6, 2), at(1, 2));
	CHECK(tint(1) && !tint(6));
	click(at(3, 1));
	CHECK(tint(3) && !tint(1));

	// Hidden and shown again the selection is as it was; new text clears it.
	drag(at(1, 2), at(3, 2));
	pane->setVisible(false);
	QTest::qWait(50);
	pane->setVisible(true);
	CHECK(await([&] { return edit(3) != nullptr; }, 3000));
	QMetaObject::invokeMethod(pane, "focusContent");
	QTest::qWait(30);
	CHECK(copied() == between(1, 2, 3, 2) && current() == 3 && tint(3));
	for (int line = 0; line < 6; ++line)
		CHECK(edit(line) && edit(line)->property("text").toString() == text.at(line));
	CHECK(edit(2)->property("selectedText").toString() == text.at(2));
	// The view's rows ahead are made in the background: let them finish first.
	QTest::qWait(600);
	write({QStringLiteral("another"), QStringLiteral("text")});
	CHECK(content.reload());
	CHECK(await([&] { return list->property("count").toInt() == 2; }));
	CHECK(pane->property("anchorLine").toInt() == -1 && current() == 0);
	warnings.removeIf([](const QString& said) { return said.startsWith(QStringLiteral("Mouse event at")); });
}
// The table's rows as the user takes them (MV-1a): the first column stays when
// the others scroll, the bars stand beside the rows, a drag, Shift and Ctrl
// select rows that a sort, a filter and a moved column keep, and the keys copy
// them; then 5,000 rows within 100 ms a step.
void tableSelection(const QString& folder)
{
	const auto path = folder + QStringLiteral("/selection.csv");
	{
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly));
		QByteArray text = "time";
		for (int c = 1; c < 16; ++c)
			text += ",column " + QByteArray::number(c);
		text += '\n';
		for (int r = 0; r < 60; ++r) {
			text += "t" + QByteArray::number(r);
			for (int c = 1; c < 16; ++c)
				text += ',' + (c == 1 ? (r % 2 ? QByteArray("odd") : QByteArray("even")) : QByteArray::number(r * 100 + c));
			text += '\n';
		}
		file.write(text);
	}
	telemetry::ux::FileContent content;
	content.setDevicePath(QStringLiteral("/logs/selection.csv"));
	content.setLocalFile(path);
	QQmlEngine engine;
	QQmlComponent component(&engine);
	component.setData("import QtQuick\nimport QtQuick.Controls\nimport Telemetry.UX\n"
	                  "ApplicationWindow { id: w; width: 700; height: 400; visible: true\n"
	                  "  required property var shown\n"
	                  "  TablePane { objectName: \"pane\"; anchors.fill: parent; anchors.bottomMargin: 40; content: w.shown } }",
	                  QUrl());
	std::unique_ptr<QObject> made(component.createWithInitialProperties(
	    {{QStringLiteral("shown"), QVariant::fromValue<QObject*>(&content)}}));
	if (!made)
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	auto* window = qobject_cast<QQuickWindow*>(made.get());
	CHECK(window);
	window->requestActivate();
	auto* pane = visualChild(window->contentItem(), QStringLiteral("pane"));
	auto* rows = content.rows() ? qobject_cast<telemetry::ux::TableRowsModel*>(content.rows()) : nullptr;
	CHECK(pane && rows);
	QQuickItem* table = nullptr;
	QQuickItem* stay = nullptr;
	CHECK(await([&] {
		table = visualChild(window->contentItem(), QStringLiteral("fileViewerTable"));
		stay = visualChild(window->contentItem(), QStringLiteral("fileViewerTableStay"));
		return table && stay && table->property("rows").toInt() == 60 && child(pane, "tableState")->property("stayShown").toInt() == 1;
	}));
	QTest::qWait(100);
	const auto cell = [&](int row, int column) {
		QQuickItem* view = column < child(pane, "tableState")->property("stayShown").toInt() ? stay : table;
		QQuickItem* item = nullptr;
		QMetaObject::invokeMethod(view, "itemAtCell", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(QPoint, QPoint(column, row)));
		return item;
	};
	const auto point = [&](int row, int column) {
		auto* item = cell(row, column);
		return item ? item->mapToScene(QPointF(12, item->height() / 2)).toPoint() : QPoint(-1, -1);
	};
	const auto click = [&](int row, int column, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 10);
		QTest::mouseClick(window, Qt::LeftButton, modifiers, point(row, column));
		QCoreApplication::processEvents();
	};
	const auto key = [&](int code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
		QTest::keyClick(window, Qt::Key(code), modifiers);
		QCoreApplication::processEvents();
	};
	const auto picked = [&] {
		QStringList out;
		for (const auto& row : rows->pickedRows())
			out << rows->cellText(row.toInt(), 0);
		return out.join(QLatin1Char(' '));
	};
	const auto words = [&] { return visualChild(window->contentItem(), QStringLiteral("tableShown"))->property("text").toString(); };
	const auto clipboard = [] { return QGuiApplication::clipboard()->text(); };

	// The bars are beside the rows.
	auto* down = visualChild(window->contentItem(), QStringLiteral("fileViewerTableVerticalBar"));
	auto* across = visualChild(window->contentItem(), QStringLiteral("fileViewerTableHorizontalBar"));
	CHECK(down && down->isVisible() && across && across->isVisible());
	CHECK(down->mapToScene(QPointF(0, 0)).x() >= table->mapToScene(QPointF(table->width(), 0)).x() - 0.5);
	CHECK(across->mapToScene(QPointF(0, 0)).y() >= table->mapToScene(QPointF(0, table->height())).y() - 0.5);
	CHECK(std::abs(across->mapToScene(QPointF(0, 0)).x() - table->mapToScene(QPointF(0, 0)).x()) < 0.5);
	// The first column stays when the others scroll.
	const auto timeAt = point(0, 0);
	table->setProperty("contentX", 400.0);
	QTest::qWait(50);
	CHECK(point(0, 0) == timeAt && cell(0, 0)->property("display").toString() == QStringLiteral("t0"));
	table->setProperty("contentX", 0.0);
	QTest::qWait(50);

	// A click marks the cell and selects nothing.
	click(2, 0);
	CHECK(rows->pickedCount() == 0 && words() == QStringLiteral("60 rows"));
	CHECK(cell(2, 0)->property("current").toBool());
	// Ctrl+C then copies the cell.
	key(Qt::Key_C, Qt::ControlModifier);
	CHECK(clipboard() == QStringLiteral("t2"));
	// Not under a window: its button gets the click, and no row is selected.
	CHECK(press_under::clicked(window, table) && press_under::clicked(window, stay) && rows->pickedCount() == 0);
	// A drag selects the rows it passes; across the two parts.
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 10);
	QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, point(2, 0));
	QTest::mouseMove(window, point(3, 1), 10);
	QTest::mouseMove(window, point(5, 2), 10);
	QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, point(5, 2), 10);
	CHECK(await([&] { return rows->pickedCount() == 4; }));
	CHECK(picked() == QStringLiteral("t2 t3 t4 t5") && words() == QStringLiteral("4 rows selected"));
	CHECK(cell(3, 0)->property("picked").toBool() && !cell(6, 0)->property("picked").toBool());
	key(Qt::Key_C, Qt::ControlModifier);
	CHECK(clipboard().count(QLatin1Char('\n')) == 3 && clipboard().startsWith(QStringLiteral("t2\teven\t202\t")));
	key(Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(clipboard().count(QLatin1Char('\n')) == 4 && clipboard().startsWith(QStringLiteral("time\tcolumn 1\t")));
	// Shift+click to a row, Ctrl+click one in and out.
	click(7, 0, Qt::ShiftModifier);
	CHECK(picked() == QStringLiteral("t2 t3 t4 t5 t6 t7"));
	click(9, 0, Qt::ControlModifier);
	CHECK(picked() == QStringLiteral("t2 t3 t4 t5 t6 t7 t9"));
	click(3, 1, Qt::ControlModifier);
	CHECK(picked() == QStringLiteral("t2 t4 t5 t6 t7 t9"));
	// A sort keeps the rows; so does a moved column.
	rows->sortColumn(2, true);
	CHECK(rows->pickedCount() == 6 && picked() == QStringLiteral("t9 t7 t6 t5 t4 t2"));
	CHECK(await([&] { return visualChild(window->contentItem(), QStringLiteral("tableSortedBy"))->isVisible(); }));
	auto* layout = child(pane, "tableColumnLayout");
	bool done = false;
	CHECK(layout && QMetaObject::invokeMethod(layout, "move", Q_RETURN_ARG(bool, done),
	                                          Q_ARG(QString, QStringLiteral("column 3")), Q_ARG(int, 1)));
	CHECK(done && await([&] { return rows->heading(1) == QStringLiteral("column 3"); }));
	CHECK(rows->pickedCount() == 6);
	CHECK(QMetaObject::invokeMethod(layout, "reset", Q_RETURN_ARG(bool, done)));
	CHECK(await([&] { return rows->heading(1) == QStringLiteral("column 1"); }));
	rows->clearSort();
	// A filter: of the selected rows those still shown.
	rows->setFilter(QStringLiteral("even"));
	CHECK(picked() == QStringLiteral("t2 t4 t6") && words() == QStringLiteral("3 rows selected"));
	rows->setFilter(QString());
	CHECK(picked() == QStringLiteral("t2 t4 t6"));
	// The keys: Esc none, Ctrl+A all shown, Shift+arrows a range, Ctrl+Space.
	CHECK(QMetaObject::invokeMethod(pane, "focusContent"));
	key(Qt::Key_Escape);
	CHECK(rows->pickedCount() == 0);
	key(Qt::Key_A, Qt::ControlModifier);
	CHECK(rows->pickedCount() == 60 && words() == QStringLiteral("60 rows selected"));
	key(Qt::Key_Home, Qt::ControlModifier);
	CHECK(rows->pickedCount() == 0);
	key(Qt::Key_Down, Qt::ShiftModifier);
	key(Qt::Key_Down, Qt::ShiftModifier);
	CHECK(picked() == QStringLiteral("t0 t1 t2"));
	key(Qt::Key_Space, Qt::ControlModifier);
	CHECK(picked() == QStringLiteral("t0 t1"));
	key(Qt::Key_End, Qt::ControlModifier);
	CHECK(await([&] { return cell(59, 0) && cell(59, 0)->property("current").toBool(); }));
	CHECK(rows->pickedCount() == 0);
	key(Qt::Key_Home, Qt::ControlModifier);
	// A right click on a selected row keeps the selection; elsewhere it ends.
	click(1, 0);
	click(4, 0, Qt::ShiftModifier);
	const auto menuClick = [&](int row) {
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 10);
		QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, point(row, 0));
		auto* menu = child(pane, "tableMenu");
		CHECK(menu && await([&] { return menu->property("opened").toBool(); }));
		const auto text = child(pane, "tableCopy")->property("text").toString();
		QMetaObject::invokeMethod(menu, "close");
		CHECK(await([&] { return !menu->property("visible").toBool(); }));
		return text;
	};
	CHECK(menuClick(2) == QStringLiteral("&Copy 4 rows\tCtrl+C") && rows->pickedCount() == 4);
	CHECK(menuClick(8) == QStringLiteral("&Copy cell\tCtrl+C") && rows->pickedCount() == 0);
	// A drag past the bottom edge scrolls on and selects on.
	table->setProperty("contentY", 0.0);
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 10);
	const auto from = point(1, 0);
	const auto below = QPoint(from.x(), int(table->mapToScene(QPointF(0, table->height())).y()) + 20);
	QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
	QTest::mouseMove(window, from + QPoint(0, 30), 10);
	QTest::mouseMove(window, below, 10);
	CHECK(await([&] { return rows->pickedCount() > 30; }));
	QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, below, 10);
	CHECK(table->property("contentY").toReal() > 100);

	// 5,000 rows: filter, find, sort and Ctrl+A each within 100 ms.
	{
		const auto big = folder + QStringLiteral("/big.csv");
		QFile file(big);
		CHECK(file.open(QIODevice::WriteOnly));
		QByteArray text = "time";
		for (int c = 1; c < 16; ++c)
			text += ",column " + QByteArray::number(c);
		text += '\n';
		for (int r = 0; r < 5000; ++r) {
			text += "t" + QByteArray::number(r);
			for (int c = 1; c < 16; ++c)
				text += ',' + QByteArray::number((r * 7919 + c) % 5003);
			text += '\n';
		}
		file.write(text);
		file.close();
		content.setLocalFile(big);
		CHECK(await([&] { return table->property("rows").toInt() == 5000; }));
		QTest::qWait(200);
		QElapsedTimer timer;
		const auto took = [&](const std::function<void()>& step) {
			timer.start();
			step();
			QCoreApplication::processEvents();
			return timer.nsecsElapsed() / 1e6;
		};
		const auto find = took([&] { rows->find(QStringLiteral("t4999"), true, 0, 0); });
		const auto filter = took([&] { rows->setFilter(QStringLiteral("1")); });
		rows->setFilter(QString());
		const auto sort = took([&] { rows->sortColumn(3, false); });
		CHECK(QMetaObject::invokeMethod(pane, "focusContent"));
		const auto all = took([&] { key(Qt::Key_A, Qt::ControlModifier); });
		CHECK(rows->pickedCount() == 5000);
		const auto sortAll = took([&] { rows->sortColumn(4, true); });
		std::printf("5000 rows x 16: find %.1f ms, filter %.1f ms, sort %.1f ms, Ctrl+A %.1f ms, sort all selected %.1f ms\n",
		            find, filter, sort, all, sortAll);
		CHECK(find < 100 && filter < 100 && sort < 100 && all < 100 && sortAll < 100);
	}
}

// A table at every width: its bars take room, and a bar that comes or goes may
// change what is laid out. That has to end: once it did not, and the window
// stood still for good. Qt tells of some such rounds ("polish() loop") and not
// of others, so a frame that takes ten seconds counts as one too.
void tableWidths(const QString& folder)
{
	struct Shape {
		int columns, rows, widest;
		bool first = false;
	};
	// The widest value in a row which the bar below may hide, of the column
	// that stays as well; and in none.
	const Shape shapes[] = {{3, 9, 8}, {4, 7, 6}, {4, 9, 5}, {3, 8, 7, true}, {3, 12, -1}};
	std::vector<std::unique_ptr<telemetry::ux::FileContent>> contents;
	QVariantList shown;
	for (const auto& shape : shapes) {
		const auto path = folder + QStringLiteral("/widths-%1.csv").arg(contents.size());
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly));
		QByteArray text = "time";
		for (int c = 1; c < shape.columns; ++c)
			text += ",v" + QByteArray::number(c);
		text += '\n';
		for (int r = 0; r < shape.rows; ++r) {
			text += shape.first && r == shape.widest ? "a time wider than its heading" : "t" + QByteArray::number(r);
			for (int c = 1; c < shape.columns; ++c)
				text += r == shape.widest ? ",a value wider than its heading" : ",word";
			text += '\n';
		}
		file.write(text);
		file.close();
		contents.push_back(std::make_unique<telemetry::ux::FileContent>());
		contents.back()->setDevicePath(QStringLiteral("/logs/widths.csv"));
		contents.back()->setLocalFile(path);
		shown << QVariant::fromValue<QObject*>(contents.back().get());
	}
	QQmlEngine engine;
	QQmlComponent component(&engine);
	// Every table at five heights in one window, so that one frame tries all.
	component.setData("import QtQuick\nimport QtQuick.Controls\nimport Telemetry.UX\n"
	                  "ApplicationWindow { id: w; width: 720; height: 400; visible: true\n"
	                  "  required property var shown; property int wide: 700; property int more: 0\n"
	                  "  Repeater { model: w.shown.length * 5\n"
	                  "    TablePane { required property int index; objectName: \"pane\" + index\n"
	                  "      width: w.wide; height: 170 + (index % 5) * 30 + w.more\n"
	                  "      content: w.shown[Math.floor(index / 5)] } } }",
	                  QUrl());
	std::unique_ptr<QObject> made(component.createWithInitialProperties({{QStringLiteral("shown"), shown}}));
	if (!made)
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	auto* window = qobject_cast<QQuickWindow*>(made.get());
	CHECK(window);
	struct Bars {
		QQuickItem *down, *across;
	};
	std::vector<Bars> bars;
	for (int i = 0; i < int(shown.size()) * 5; ++i) {
		auto* pane = visualChild(window->contentItem(), QStringLiteral("pane%1").arg(i));
		CHECK(pane);
		CHECK(await([&] {
			auto* table = visualChild(pane, QStringLiteral("fileViewerTable"));
			return table && table->property("rows").toInt() == shapes[i / 5].rows;
		}));
		bars.push_back({visualChild(pane, QStringLiteral("fileViewerTableVerticalBar")),
		                visualChild(pane, QStringLiteral("fileViewerTableHorizontalBar"))});
		CHECK(bars.back().down && bars.back().across);
	}
	int frames = 0;
	QObject::connect(window, &QQuickWindow::afterAnimating, window, [&] { ++frames; });
	std::atomic<int> width = 700;
	std::atomic<bool> finished = false;
	endless = [&] {
		std::fprintf(stderr, "a table goes round for good at a width of %d\n", width.load());
		std::fflush(stderr);
		std::_Exit(1);
	};
	std::jthread guard([&, was = 0, since = 0]() mutable {
		for (; !finished; std::this_thread::sleep_for(std::chrono::milliseconds(100))) {
			since = was == width ? since + 1 : 0;
			was = width;
			if (since > 100)
				endless();
		}
	});
	unsigned both = 0, onlyDown = 0, onlyAcross = 0, none = 0;
	for (width = 700; width >= 200; width -= 4) {
		window->setProperty("more", width % 8 ? 14 : 0);
		window->setProperty("wide", width.load());
		frames = 0;
		window->update();
		CHECK(await([&] { return frames >= 2; }));
		for (const auto& bar : bars) {
			const bool down = bar.down->isVisible(), across = bar.across->isVisible();
			++(down ? across ? both : onlyDown : across ? onlyAcross : none);
		}
	}
	finished = true;
	guard.join();
	endless = nullptr;
	std::printf("tables at every width: both bars %u, down %u, across %u, none %u\n", both, onlyDown, onlyAcross, none);
	// The sizes had something to say.
	CHECK(both && onlyDown && onlyAcross && none);
}
// A tab with a table closed while the table is still being laid out: so many events after it opened, or
// after its file came. A delegate that goes has no context any more some time before it is gone itself,
// and nothing of its own may be run in between.
void tablesThatGo(const QString& folder)
{
	const auto path = folder + QStringLiteral("/goes.csv");
	QFile file(path);
	CHECK(file.open(QIODevice::WriteOnly) && file.write("time,level,state\n1,20.5,Idle\n2,21.5,Run\n3,22.5,Idle\n") > 0);
	file.close();
	QQmlEngine engine;
	QQmlComponent component(&engine);
	component.setData("import QtQuick\nimport QtQuick.Controls\nimport Telemetry.UX\n"
	                  "ApplicationWindow { id: w; width: 720; height: 400; visible: true\n"
	                  "  property QtObject file\n"
	                  "  function show(content) { file = content; tabs.append({}) }\n"
	                  "  function leave() { tabs.clear() }\n"
	                  "  ListModel { id: tabs }\n"
	                  "  Repeater { model: tabs; TablePane { width: w.width; height: w.height; content: w.file } } }",
	                  QUrl());
	std::unique_ptr<QObject> made(component.create());
	if (!made)
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
	auto* window = qobject_cast<QQuickWindow*>(made.get());
	CHECK(window && QTest::qWaitForWindowExposed(window));
	const auto before = warnings.size();
	int bad = 0, laid = 0, gone = 0;
	const std::function<void(int)> after = [&](int events) {
		if (events > 0) {
			QMetaObject::invokeMethod(window, [&after, events] { after(events - 1); }, Qt::QueuedConnection);
			return;
		}
		const auto* table = visualChild(window->contentItem(), QStringLiteral("fileViewerTable"));
		laid += table && table->property("rows").toInt() == 3;
		gone += QMetaObject::invokeMethod(window, "leave");
	};
	for (const bool opened : {false, true})
		for (int events = 0; events < 20; ++events) {
			telemetry::ux::FileContent content;
			content.setDevicePath(QStringLiteral("/logs/goes.csv"));
			if (!opened)
				content.setLocalFile(path);
			const auto had = warnings.size();
			CHECK(QMetaObject::invokeMethod(window, "show", Q_ARG(QVariant, QVariant::fromValue<QObject*>(&content))));
			if (opened) {
				QTest::qWait(30);
				content.setLocalFile(path);
			}
			const int were = gone;
			after(events);
			CHECK(await([&] { return gone > were; }));
			QTest::qWait(20);
			if (warnings.size() > had)
				std::printf("  closed %d events after %s: %d messages\n", events, opened ? "its file came" : "it opened", int(warnings.size() - had));
			bad += warnings.size() > had;
		}
	std::printf("a table that goes while it is laid out, 40 times: %d said something, %d had their rows\n", bad, laid);
	CHECK(warnings.size() == before && laid > 0);
}
} // namespace

int main(int argc, char** argv)
{
	qputenv("QT_QPA_PLATFORM", "offscreen");
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
		// The offscreen platform has no fonts of its own; that is the machine, not the panel.
		if (type != QtDebugMsg && type != QtInfoMsg && !message.startsWith(QStringLiteral("QFontDatabase:")))
			warnings << message;
		if (endless && message.contains(QStringLiteral("polish() loop")))
			endless();
	});
	for (std::size_t i = 0; i < largeBytes.size(); ++i)
		largeBytes[i] = std::byte(i * 3);
	QTemporaryDir folder;
	CHECK(folder.isValid());
	telemetry::ux::registerQmlTypes();
	hexView();
	asyncMatchLifetime();
	hexEditing(folder.path());
	hexDifferences(folder.path());
	hexReplacing(folder.path());
	toolIcons();
	toolReasons();
	textSelection(folder.path());
	tableSelection(folder.path());
	tableWidths(folder.path());
	tablesThatGo(folder.path());

	Peer peer;
	qt::ConnectionSession session;
	DeviceFilesModel files(&session);
	DeviceFileTransfers transfers(&session);
	telemetry::ux::FileContent viewerContent;
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("filesModel"), QVariant::fromValue<QObject*>(&files)},
	                             {QStringLiteral("transfersModel"), QVariant::fromValue<QObject*>(&transfers)},
	                             {QStringLiteral("viewerContent"), QVariant::fromValue<QObject*>(&viewerContent)}});
	engine.load(QUrl(QStringLiteral("qrc:/Panel.qml")));
	CHECK(engine.rootObjects().size() == 1);
	auto* root = engine.rootObjects().first();

	// The viewer's own row edits and saves. It offers no write to the device, for
	// nobody could hear it there; a host's toolbar, which hears it, has the button.
	{
		auto* own = qobject_cast<QQuickItem*>(child(root, "viewer"));
		QQmlComponent host(&engine);
		host.setData("import Telemetry.UX\nFileEditTools { onWriteRequested: {} }", QUrl());
		std::unique_ptr<QQuickItem> toolbar(qobject_cast<QQuickItem*>(host.create()));
		CHECK(own && toolbar);
		const auto offers = [](QQuickItem* tools, const char* button) {
			auto* found = visualChild(tools, QLatin1String(button));
			return found && found->property("visible").toBool();
		};
		CHECK(visualChild(own, QStringLiteral("hexEdit")) && !offers(own, "writeToDevice") && offers(toolbar.get(), "writeToDevice"));
	}

	// Its window is a plain one: in the desktop's colours every text is readable all the same.
	const auto readable = [root](const char* panel) {
		auto* window = qobject_cast<QQuickWindow*>(root);
		const auto found = plain_contrast::settled(window, qobject_cast<QQuickItem*>(child(root, panel)));
		for (const auto& each : found.unreadable)
			std::fprintf(stderr, "%s, in a plain window: %s\n", panel, qPrintable(each));
		return found.looked > 0 && found.unreadable.isEmpty();
	};

	// Not connected: the words, no tree, no actions.
	CHECK(child(root, "deviceFilesNotConnected")->property("visible").toBool());
	CHECK(!child(root, "deviceFilesTree")->property("visible").toBool());

	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
	CHECK(await([&] {
		return files.available() && !files.loading() && files.fileCount() == 3;
	}));
	CHECK(await([&] {
		return child(root, "deviceFilesTree")->property("visible").toBool();
	}));
	CHECK(!child(root, "deviceFilesNotConnected")->property("visible").toBool());
	auto* download = child(root, "deviceFilesDownload");
	CHECK(download->property("text").toString() == QStringLiteral("Download…") &&
	      !download->property("enabled").toBool());

	// The selection drives the button and the summary line.
	const auto logs = files.index(1, 0);
	CHECK(await([&] { return readable("panel"); }));
	files.select(logs, true);
	CHECK(await([&] {
		return download->property("text").toString() == QStringLiteral("Download 2 files…");
	}));
	CHECK(download->property("enabled").toBool());
	CHECK(child(root, "deviceFilesSummary")->property("text").toString().startsWith(QStringLiteral("2 files selected")));
	CHECK(QMetaObject::invokeMethod(download, "clicked"));
	CHECK(await([&] {
		return root->property("lastSelection").toList().size() == 2;
	}));
	files.clearSelection();
	CHECK(await([&] {
		return !download->property("enabled").toBool();
	}));

	// A transfer row appears with Cancel while it runs, then shows its result.
	const auto large = files.indexOfPath(QStringLiteral("/logs/large.bin"));
	const auto row = transfers.download(QStringLiteral("/logs/large.bin"),
	                                    files.data(large, DeviceFilesModel::FileIndexRole).toInt(),
	                                    largeBytes.size(), folder.filePath(QStringLiteral("large.bin")));
	CHECK(row == 0);
	CHECK(await([&] {
		return child(root, "deviceFilesTransfers")->property("visible").toBool();
	}));
	// While it runs, under its title alone, the row is whole: its foot, where
	// the progress runs, inside the list.
	if (transfers.data(transfers.index(row), DeviceFileTransfers::ActiveRole).toBool()) {
		auto* list = qobject_cast<QQuickItem*>(child(root, "deviceFilesTransfers"));
		auto* running = delegateWhere(root, "deviceFileTransfer", "index", row);
		if (list && running) {
			const auto inList = running->mapRectToItem(list, QRectF{0, 0, running->width(), running->height()});
			CHECK(inList.top() >= -0.5 && inList.bottom() <= list->height() + 0.5);
		}
	}
	CHECK(await([&] {
		return !transfers.data(transfers.index(row), DeviceFileTransfers::ActiveRole).toBool();
	}));
	QString shown;
	const bool saved = await([&] {
		auto* figures = delegate(root, "deviceFileTransferFigures");
		shown = figures ? figures->property("text").toString() : QStringLiteral("(no row)");
		return shown == QStringLiteral("Saved");
	});
	if (!saved)
		warnings << QStringLiteral("transfer row shows: ") + shown + QStringLiteral(" / model result: ") +
		                transfers.data(transfers.index(row), DeviceFileTransfers::ResultRole).toString();
	CHECK(saved);

	// The columns have titles, and the device has more than system files.
	CHECK(child(root, "deviceFilesHeading")->property("visible").toBool());
	CHECK(!child(root, "deviceFilesSystemOnly")->property("visible").toBool());

	// Columns the user arranges (CO-1c): Kind moved before Size, the access
	// letters hidden, Name narrowed, Size never under its widest number -
	// every row's cells under the heading's titles, a row inside a folder too -
	// and Reset puts the panel's own layout back.
	{
		auto* panelItem = child(root, "panel");
		auto* layout = child(root, "deviceFilesColumnLayout");
		auto* tree = qobject_cast<QQuickItem*>(child(root, "deviceFilesTree"));
		auto* header = child(root, "deviceFilesColumnHeader");
		CHECK(layout && tree && header && header->property("activeFocusOnTab").toBool());
		CHECK(layout->property("key").toString() == QStringLiteral("files"));
		CHECK(column_sizing::passes(qobject_cast<QQuickWindow*>(root), qobject_cast<QQuickItem*>(header), QStringLiteral("files")));
		const QStringList defaults{QStringLiteral("name"), QStringLiteral("size"), QStringLiteral("kind"),
		                           QStringLiteral("access")};
		CHECK(layout->property("order").toStringList() == defaults);
		const auto title = [&](const char* name) { return qobject_cast<QQuickItem*>(child(root, name)); };
		const auto xIn = [tree](QQuickItem* item) { return item->mapToItem(tree, QPointF{0, 0}).x(); };
		// Every shown row's `cell` starts where the heading's `heading` does,
		// and is shown when it is.
		const auto lined = [&](const char* cell, const char* heading) {
			QList<QQuickItem*> cells;
			visualChildren(tree, QString::fromLatin1(cell), cells);
			auto* top = title(heading);
			int rows = 0;
			for (auto* item : cells) {
				auto* row = item->parentItem();
				while (row && row->objectName() != QStringLiteral("deviceFileRow"))
					row = row->parentItem();
				if (!row || !row->isVisible())
					continue;
				++rows;
				if (item->isVisible() != top->isVisible() || (top->isVisible() && std::abs(xIn(item) - xIn(top)) > 0.5))
					return false;
			}
			return rows >= 3;
		};
		const auto allLined = [&] {
			return lined("deviceFileSize", "deviceFilesSizeHeading") && lined("deviceFileKind", "deviceFilesKindHeading") &&
			       lined("deviceFileAccess", "deviceFilesAccessHeading");
		};
		CHECK(await(allLined));
		CHECK(await([&] {
			return midway(tree, "deviceFileRow", {"deviceFileIcon", "deviceFileSize", "deviceFileKind", "deviceFileAccess"}) >= 12;
		}));
		auto* size = title("deviceFilesSizeHeading");
		auto* kind = title("deviceFilesKindHeading");
		auto* access = title("deviceFilesAccessHeading");
		auto* name = title("deviceFilesNameHeading");
		CHECK(xIn(size) < xIn(kind) && xIn(kind) < xIn(access) && kind->isVisible());
		// The numbers end at the right edge, the letters last.
		CHECK(tree->width() - (xIn(access) + access->width()) < 12);
		const auto sizeWidth = panelItem->property("sizeWidth").toReal();
		const auto nameWidth = panelItem->property("nameWidth").toReal();

		// Moved: Kind before Size, in the heading and in every row.
		bool moved = false;
		CHECK(QMetaObject::invokeMethod(layout, "move", Q_RETURN_ARG(bool, moved), Q_ARG(QString, QStringLiteral("kind")),
		                                Q_ARG(int, 1)));
		CHECK(moved && layout->property("order").toStringList() ==
		                   QStringList({QStringLiteral("name"), QStringLiteral("kind"), QStringLiteral("size"),
		                                QStringLiteral("access")}));
		CHECK(await([&] { return xIn(kind) < xIn(size) && allLined(); }));

		// Hidden: the letters go from the heading and the rows; Name takes their room.
		bool changed = false;
		CHECK(QMetaObject::invokeMethod(layout, "setShown", Q_RETURN_ARG(bool, changed),
		                                Q_ARG(QString, QStringLiteral("access")), Q_ARG(bool, false)));
		CHECK(changed && await([&] { return !access->isVisible() && allLined(); }));
		CHECK(panelItem->property("nameWidth").toReal() > nameWidth);

		// Narrowed: Name ends sooner and the columns follow it; the room left
		// stays at the right end.
		CHECK(QMetaObject::invokeMethod(layout, "setWidthEms", Q_RETURN_ARG(bool, changed),
		                                Q_ARG(QString, QStringLiteral("name")), Q_ARG(double, 6.0)));
		CHECK(changed && await([&] { return panelItem->property("nameWidth").toReal() < nameWidth && allLined(); }));
		CHECK(std::abs(name->width() - panelItem->property("nameWidth").toReal()) < 0.5);
		const auto nameRight = panelItem->property("nameRight").toReal();
		CHECK(xIn(kind) > nameRight && xIn(kind) - nameRight < 12);
		CHECK(xIn(size) + size->width() < tree->width() - 40);

		// Size keeps its widest number: a narrower width changes nothing shown.
		CHECK(QMetaObject::invokeMethod(layout, "setWidthEms", Q_RETURN_ARG(bool, changed),
		                                Q_ARG(QString, QStringLiteral("size")), Q_ARG(double, 1.0)));
		CHECK(await([&] { return std::abs(panelItem->property("sizeWidth").toReal() - sizeWidth) < 0.5 && allLined(); }));

		// Reset: the panel's own order, widths and columns again.
		bool reset = false;
		CHECK(QMetaObject::invokeMethod(layout, "reset", Q_RETURN_ARG(bool, reset)));
		CHECK(reset && layout->property("order").toStringList() == defaults);
		CHECK(await([&] {
			return access->isVisible() && xIn(size) < xIn(kind) && allLined() &&
			       std::abs(panelItem->property("nameWidth").toReal() - nameWidth) < 0.5;
		}));
	}

	// A saved row offers its folder: the host gets the local file.
	auto* savedRow = delegateWhere(root, "deviceFileTransfer", "index", row);
	CHECK(savedRow);
	auto* show = visualChild(savedRow, QStringLiteral("deviceFileTransferShow"));
	CHECK(show && show->isVisible());
	CHECK(QMetaObject::invokeMethod(show, "clicked"));
	CHECK(await([&] {
		return root->property("lastShown").toString() ==
		       QDir::toNativeSeparators(folder.filePath(QStringLiteral("large.bin")));
	}));

	// A download that cannot be written fails in the error colour with Try again;
	// once the obstacle is gone, that saves it in the same row.
	const auto blocker = folder.filePath(QStringLiteral("blocked"));
	{
		QFile file(blocker);
		CHECK(file.open(QIODevice::WriteOnly));
	}
	const auto events = files.indexOfPath(QStringLiteral("/logs/events.csv"));
	const auto failing = transfers.download(QStringLiteral("/logs/events.csv"),
	                                        files.data(events, DeviceFilesModel::FileIndexRole).toInt(),
	                                        eventsBytes.size(), blocker + QStringLiteral("/events.csv"));
	CHECK(failing == 1);
	QQuickItem* failedRow = nullptr;
	CHECK(await([&] {
		failedRow = delegateWhere(root, "deviceFileTransfer", "index", failing);
		auto* retry = failedRow ? visualChild(failedRow, QStringLiteral("deviceFileTransferRetry")) : nullptr;
		return retry && retry->isVisible();
	}));
	// Too long to stand beside the name: a line of its own, and whole.
	auto* failedText = visualChild(failedRow, QStringLiteral("deviceFileTransferReason"));
	CHECK(failedText && failedText->isVisible() && !visualChild(failedRow, QStringLiteral("deviceFileTransferFigures"))->isVisible());
	CHECK(failedText->property("text").toString().startsWith(QStringLiteral("Could not write")) && !failedText->property("truncated").toBool());
	CHECK(failedRow->height() >= failedText->y() + failedText->height() && failedText->y() >= 20);
	CHECK(QFile::remove(blocker));
	CHECK(QMetaObject::invokeMethod(visualChild(failedRow, QStringLiteral("deviceFileTransferRetry")), "clicked"));
	CHECK(await([&] {
		return transfers.data(transfers.index(failing), DeviceFileTransfers::StateRole).toInt() ==
		       static_cast<int>(DeviceFileTransfers::State::Saved);
	}));
	CHECK(QFile(blocker + QStringLiteral("/events.csv")).size() == static_cast<qint64>(eventsBytes.size()));
	// One that a person cancelled has Try again too, and it saves the file in the same row (FI-1).
	{
		const auto local = folder.filePath(QStringLiteral("cancelled.bin"));
		const auto stopped = transfers.download(QStringLiteral("/logs/large.bin"), files.data(large, DeviceFilesModel::FileIndexRole).toInt(), largeBytes.size(), local);
		CHECK(stopped >= 0);
		transfers.cancel(stopped);
		CHECK(await([&] { return transfers.stateAt(stopped) == static_cast<int>(DeviceFileTransfers::State::Cancelled); }) && !QFile::exists(local));
		QQuickItem* again = nullptr;
		CHECK(await([&] {
			auto* row = delegateWhere(root, "deviceFileTransfer", "index", stopped);
			again = row ? visualChild(row, QStringLiteral("deviceFileTransferRetry")) : nullptr;
			return again && again->isVisible();
		}, 3000));
		CHECK(QMetaObject::invokeMethod(again, "clicked"));
		CHECK(await([&] { return transfers.stateAt(stopped) == static_cast<int>(DeviceFileTransfers::State::Saved); }));
		CHECK(QFile(local).size() == qint64(largeBytes.size()) && !again->isVisible());
	}
	// A write that was refused can be made anyway, from its row, at one press; not while the program's changes are locked.
	{
		QTemporaryDir copies;
		const auto copy = copies.filePath(QStringLiteral("events.csv"));
		QFile file(copy);
		CHECK(file.open(QIODevice::WriteOnly) && file.write(QByteArray(qsizetype(eventsBytes.size()), 'x')) > 0);
		file.close();
		const auto refused = transfers.upload(QStringLiteral("/logs/events.csv"), files.data(events, DeviceFilesModel::FileIndexRole).toInt(), copy, copies.path());
		QQuickItem* again = nullptr;
		CHECK(refused >= 0 && await([&] {
			auto* row = delegateWhere(root, "deviceFileTransfer", "index", refused);
			again = row ? visualChild(row, QStringLiteral("deviceFileTransferWriteAnyway")) : nullptr;
			return again && again->isVisible();
		}));
		CHECK(again->isEnabled());
		transfers.setAllowChanges(false);
		CHECK(!again->isEnabled());
		transfers.setAllowChanges(true);
		CHECK(again->isEnabled());
	}

	// Clear finished removes both ended rows.
	auto* clear = delegate(root, "deviceFilesClearFinished");
	CHECK(clear && clear->isVisible());
	CHECK(QMetaObject::invokeMethod(clear, "clicked"));
	CHECK(await([&] {
		return transfers.rowCount() == 0 && !child(root, "deviceFilesTransfers")->property("visible").toBool();
	}));

	// Actions are in a context menu, as in a file explorer: no Open button.
	// The menu on a file: Open in bold first, Open with, Download, Copy path,
	// Properties; Copy path reaches the clipboard; Properties shows the path,
	// the exact size and the access; Open with hands the host the view.
	CHECK(!child(root, "deviceFilesOpen"));
	auto* pane = child(root, "panel");
	auto* treeItem = qobject_cast<QQuickItem*>(child(root, "deviceFilesTree"));
	const auto eventsIndex = files.indexOfPath(QStringLiteral("/logs/events.csv"));
	CHECK(QMetaObject::invokeMethod(pane, "openMenu", Q_ARG(QVariant, QVariant::fromValue(eventsIndex)),
	                                Q_ARG(QVariant, QVariant::fromValue<QObject*>(treeItem)), Q_ARG(QVariant, 10),
	                                Q_ARG(QVariant, 10)));
	auto* fileMenu = child(root, "deviceFileMenu");
	CHECK(await([&] {
		return fileMenu->property("visible").toBool();
	}));
	CHECK(fileMenu->property("kind").toString() == QStringLiteral("file"));
	auto* openItem = child(root, "deviceFileMenuOpen");
	CHECK(openItem->property("text").toString().startsWith(QStringLiteral("&Open\t")) &&
	      openItem->property("enabled").toBool());
	CHECK(child(root, "deviceFileMenuDownload")->property("enabled").toBool());
	// The items for other kinds are hidden and off: the arrow keys reach a
	// hidden item, and Enter would run it.
	for (const char* hidden : {"deviceFileMenuDownloadAll", "deviceFileMenuSelectAll", "deviceFileMenuSelectNone",
	                           "deviceFileMenuRefresh", "deviceFileMenuExpand", "deviceFileMenuSelectFolder",
	                           "deviceFileMenuDownloadSelected"})
		CHECK(!child(root, hidden)->property("enabled").toBool());
	CHECK(QMetaObject::invokeMethod(child(root, "deviceFileMenuCopyPath"), "triggered"));
	CHECK(QGuiApplication::clipboard()->text() == QStringLiteral("/logs/events.csv"));
	CHECK(QMetaObject::invokeMethod(child(root, "deviceFileMenuOpenHex"), "triggered"));
	CHECK(root->property("lastOpenWith").toMap().value(QStringLiteral("view")).toString() == QStringLiteral("hex") &&
	      root->property("lastOpenWith").toMap().value(QStringLiteral("path")).toString() == QStringLiteral("/logs/events.csv"));
	fileMenu->setProperty("visible", false);
	CHECK(QMetaObject::invokeMethod(pane, "showProperties", Q_ARG(QVariant, QVariant::fromValue(eventsIndex))));
	CHECK(await([&] {
		auto* properties = child(root, "deviceFileProperties");
		return properties && properties->property("visible").toBool();
	}));
	CHECK(child(root, "deviceFilePropertiesPath")->property("text").toString() == QStringLiteral("/logs/events.csv"));
	{
		// Beside its row, never over it, once it has laid out the file.
		auto* properties = child(root, "deviceFileProperties");
		auto* popupParent = properties->property("parent").value<QQuickItem*>();
		QQuickItem* described = nullptr;
		CHECK(popupParent && await([&] {
			described = delegateWhere(root, "deviceFileRow", "name", QStringLiteral("events.csv"));
			return described && properties->property("height").toReal() > 0;
		}));
		const auto rowRect = described->mapRectToItem(popupParent, QRectF(0, 0, described->width(), described->height()));
		const QRectF popupRect(properties->property("x").toReal(), properties->property("y").toReal(),
		                       properties->property("width").toReal(), properties->property("height").toReal());
		CHECK(!popupRect.intersects(rowRect.adjusted(0, 1, 0, -1)));
	}
	CHECK(child(root, "deviceFilePropertiesSize")->property("text").toString() ==
	      QStringLiteral("%1 bytes").arg(eventsBytes.size()));
	CHECK(child(root, "deviceFilePropertiesAccessMark")->property("text").toString() == QStringLiteral("r--") &&
	      child(root, "deviceFilePropertiesAccess")->property("text").toString() == QStringLiteral("read only"));
	child(root, "deviceFileProperties")->setProperty("visible", false);
	// A program of one's own from the device's descriptor.bin, and from no other file, where a host makes programs.
	if (const auto descriptor = files.indexOfPath(QStringLiteral("/telemetry/descriptor.bin")); descriptor.isValid()) {
		const auto openAt = [&](const QModelIndex& index) {
			fileMenu->setProperty("visible", false);
			CHECK(QMetaObject::invokeMethod(pane, "openMenu", Q_ARG(QVariant, QVariant::fromValue(index)), Q_ARG(QVariant, QVariant::fromValue<QObject*>(treeItem)),
			                                Q_ARG(QVariant, 10), Q_ARG(QVariant, 10)));
			CHECK(await([&] { return fileMenu->property("visible").toBool(); }));
			return child(root, "deviceFileMenuProgram")->property("enabled").toBool();
		};
		CHECK(!openAt(descriptor));
		QSignalSpy asked(pane, SIGNAL(programRequested(QVariant)));
		CHECK(asked.isValid() && !openAt(eventsIndex) && openAt(descriptor));
		CHECK(child(root, "deviceFileMenuProgram")->property("text").toString() == QStringLiteral("Your own &Qt program\u2026"));
		CHECK(QMetaObject::invokeMethod(child(root, "deviceFileMenuProgram"), "triggered") && asked.size() == 1);
		fileMenu->setProperty("visible", false);
	} else {
		CHECK(!"the device of this check has a descriptor.bin");
	}
	// A folder's menu, and the menu for empty space.
	const auto logsFolder = files.index(1, 0);
	CHECK(QMetaObject::invokeMethod(pane, "openMenu", Q_ARG(QVariant, QVariant::fromValue(logsFolder)),
	                                Q_ARG(QVariant, QVariant::fromValue<QObject*>(treeItem)), Q_ARG(QVariant, 10),
	                                Q_ARG(QVariant, 10)));
	CHECK(fileMenu->property("kind").toString() == QStringLiteral("folder"));
	CHECK(child(root, "deviceFileMenuDownloadFolder")->property("enabled").toBool());
	fileMenu->setProperty("visible", false);
	CHECK(QMetaObject::invokeMethod(pane, "openMenu", Q_ARG(QVariant, QVariant()),
	                                Q_ARG(QVariant, QVariant::fromValue<QObject*>(treeItem)), Q_ARG(QVariant, 10),
	                                Q_ARG(QVariant, 10)));
	CHECK(fileMenu->property("kind").toString() == QStringLiteral("empty") &&
	      child(root, "deviceFileMenuRefresh")->property("enabled").toBool());
	fileMenu->setProperty("visible", false);
	// Keys on the tree: Ctrl+A selects every readable file, Ctrl+Shift+A none.
	treeItem->forceActiveFocus();
	press(treeItem, Qt::Key_A, Qt::ControlModifier);
	CHECK(files.selectedCount() == files.fileCount());
	press(treeItem, Qt::Key_A, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(files.selectedCount() == 0);
	// Ctrl+S on the tree is Download even beside a window's own Ctrl+S (a
	// host's Save): typed through the window, the list claims it first.
	files.select(files.index(0, 0), true);
	root->setProperty("lastSelection", QVariantList{});
	treeItem->forceActiveFocus();
	QTest::keyClick(qobject_cast<QWindow*>(root), Qt::Key_S, Qt::ControlModifier);
	CHECK(await([&] { return !root->property("lastSelection").toList().isEmpty(); }));
	CHECK(root->property("windowSaves").toInt() == 0);
	files.clearSelection();

	// The current row is framed while the tree has the keyboard; a row is
	// highlighted because it is selected, not because it is current. Enter on
	// a folder folds and unfolds it.
	auto* tree = qobject_cast<QQuickItem*>(child(root, "deviceFilesTree"));
	auto* selection = qvariant_cast<QItemSelectionModel*>(tree->property("selectionModel"));
	CHECK(selection);
	const auto logs2 = files.index(1, 0);
	selection->setCurrentIndex(logs2, QItemSelectionModel::NoUpdate);
	tree->forceActiveFocus();
	QQuickItem* currentRow = nullptr;
	CHECK(await([&] {
		currentRow = delegateWhere(root, "deviceFileRow", "current", true);
		return currentRow != nullptr;
	}));
	CHECK(currentRow->property("name").toString() == QStringLiteral("logs"));
	CHECK(!currentRow->property("highlighted").toBool());
	// Keyboard Copy path follows the current folder, even after a menu on a
	// different file; it must not reuse that menu's retained index.
	QGuiApplication::clipboard()->setText(QStringLiteral("unchanged"));
	QTest::keyClick(qobject_cast<QWindow*>(root), Qt::Key_C, Qt::AltModifier | Qt::ShiftModifier);
	CHECK(await([&] { return QGuiApplication::clipboard()->text() == QStringLiteral("/logs"); }));
	if (tree->hasActiveFocus())
		CHECK(visualChild(currentRow, QStringLiteral("deviceFileFocusFrame"))->isVisible());
	// A folder is never highlighted: it says how many of its files are
	// selected. A selected file is, current or not.
	files.select(logs2, true);
	auto* eventsRow = delegateWhere(root, "deviceFileRow", "name", QStringLiteral("events.csv"));
	CHECK(eventsRow && await([&] { return eventsRow->property("highlighted").toBool(); }));
	CHECK(!currentRow->property("highlighted").toBool());
	auto* pill = visualChild(currentRow, QStringLiteral("deviceFileSelectedInside"));
	CHECK(pill && pill->isVisible() && pill->property("text").toString() == QStringLiteral("2"));
	CHECK(currentRow->property("insideText").toString() == QStringLiteral("2 of 2 files selected"));
	// What each row is: a folder's icon and no access letters; a CSV's table
	// and its three letters; the descriptor's own icon, in the program's hue.
	CHECK(visualChild(currentRow, QStringLiteral("deviceFileIcon"))->property("name").toString() == QStringLiteral("folder"));
	CHECK(visualChild(eventsRow, QStringLiteral("deviceFileIcon"))->property("name").toString() == QStringLiteral("fileTable") &&
	      eventsRow->property("accessMark").toString() == QStringLiteral("r--") &&
	      eventsRow->property("accessTip").toString().startsWith(QStringLiteral("Read only.")));
	if (auto* descriptorRow = delegateWhere(root, "deviceFileRow", "name", QStringLiteral("descriptor.bin")))
		CHECK(visualChild(descriptorRow, QStringLiteral("deviceFileIcon"))->property("name").toString() ==
		          QStringLiteral("fileDescriptor") &&
		      descriptorRow->property("programFile").toBool());
	files.clearSelection();
	CHECK(await([&] { return !pill->isVisible(); }));

	// Selection as in a file explorer: a click selects that row alone, Ctrl+
	// click adds and removes, Shift+click takes the rows from the anchor, the
	// arrows move it, Shift+arrows extend it, Esc selects nothing. A folder
	// row stands for its files.
	{
		auto* window = qobject_cast<QQuickWindow*>(root);
		// The row a path is shown at now, -1 inside a folded folder.
		const auto rowOf = [&](const QString& path) {
			int row = -1;
			CHECK(QMetaObject::invokeMethod(tree, "rowAtIndex", Q_RETURN_ARG(int, row),
			                                Q_ARG(QModelIndex, files.indexOfPath(path))));
			return row;
		};
		// Clicked where a person would: the row scrolled into view first.
		const auto clickRow = [&](const QString& path, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
			const int at = rowOf(path);
			if (at < 0)
				warnings << QStringLiteral("not shown: %1 (rows %2)").arg(path).arg(tree->property("rows").toInt());
			CHECK(at >= 0);
			QQmlExpression bringIn(qmlContext(tree), tree,
			                       QStringLiteral("positionViewAtRow(%1, TableView.Contain); forceLayout()").arg(at));
			bringIn.evaluate();
			CHECK(!bringIn.hasError());
			const auto name = path.section(QLatin1Char('/'), -1);
			QQuickItem* row = nullptr;
			CHECK(await([&] { return (row = delegateWhere(root, "deviceFileRow", "name", name)) != nullptr; }));
			const auto point = row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint();
			QTest::mouseClick(window, Qt::LeftButton, modifiers, point);
			QCoreApplication::processEvents();
		};
		const auto selected = [&](const QString& path) {
			return files.isSelected(files.indexOfPath(path));
		};
		const auto paths = [&] { return files.selectedPaths(); };
		// Every folder unfolded: the ranges below are counted in rows shown -
		// telemetry, descriptor.bin, logs, events.csv, large.bin.
		QQmlExpression unfold(qmlContext(tree), tree, QStringLiteral("expandRecursively()"));
		unfold.evaluate();
		CHECK(!unfold.hasError() && await([&] { return tree->property("rows").toInt() == 5; }));
		const QString events = QStringLiteral("/logs/events.csv"), large = QStringLiteral("/logs/large.bin"),
		              descriptor = QStringLiteral("/telemetry/descriptor.bin"), logsPath = QStringLiteral("/logs"),
		              telemetryPath = QStringLiteral("/telemetry");
		clickRow(events);
		CHECK(files.selectedCount() == 1 && selected(events));
		clickRow(large);
		CHECK(files.selectedCount() == 1 && selected(large));
		clickRow(events, Qt::ControlModifier);
		CHECK(files.selectedCount() == 2 && selected(events));
		clickRow(events, Qt::ControlModifier);
		CHECK(files.selectedCount() == 1 && !selected(events));
		press(tree, Qt::Key_Escape);
		CHECK(files.selectedCount() == 0);
		// The folder row: all its readable files.
		clickRow(logsPath);
		CHECK(files.selectedCount() == 2 && selected(events) && selected(large));
		// Down moves the selection to the next row alone; Shift+Down extends it.
		const int logsAt = tree->property("currentRow").toInt();
		press(tree, Qt::Key_Down);
		CHECK(tree->property("currentRow").toInt() == logsAt + 1 && files.selectedCount() == 1);
		press(tree, Qt::Key_Down, Qt::ShiftModifier);
		CHECK(tree->property("currentRow").toInt() == logsAt + 2 && files.selectedCount() == 2);
		press(tree, Qt::Key_Escape);
		CHECK(files.selectedCount() == 0);

		// Shift+click: the rows shown from the anchor. An unfolded folder in
		// the range adds nothing - its rows below speak for it, so a range that
		// ends on logs leaves large.bin out.
		clickRow(events);
		clickRow(logsPath, Qt::ShiftModifier);
		CHECK(paths() == QStringList{events});
		clickRow(descriptor, Qt::ShiftModifier);
		CHECK(paths() == (QStringList{descriptor, events}));
		// The anchor stays where the range started.
		clickRow(large, Qt::ShiftModifier);
		CHECK(paths() == (QStringList{events, large}));
		// Ctrl+Shift+click adds a range to what is selected.
		clickRow(descriptor);
		clickRow(large, Qt::ControlModifier);
		clickRow(events, Qt::ControlModifier | Qt::ShiftModifier);
		CHECK(paths() == (QStringList{descriptor, events, large}));
		clickRow(large);
		clickRow(events, Qt::ShiftModifier);
		CHECK(paths() == (QStringList{events, large}));
		// The anchor is the file, not its row: folding a folder above it moves
		// the rows, and a Shift+click still ranges from that file (a row
		// number would have reached large.bin too).
		clickRow(events);
		const int telemetryRow = rowOf(telemetryPath);
		CHECK(telemetryRow >= 0 && QMetaObject::invokeMethod(tree, "collapse", Q_ARG(int, telemetryRow)));
		CHECK(await([&] { return rowOf(descriptor) < 0; }));
		clickRow(logsPath, Qt::ShiftModifier);
		CHECK(paths() == QStringList{events});
		CHECK(QMetaObject::invokeMethod(tree, "expand", Q_ARG(int, telemetryRow)));
		CHECK(await([&] { return rowOf(descriptor) >= 0; }));
		// An anchor folded away: Shift+arrows grow the range from where they
		// started, never slide it along with the current row.
		clickRow(descriptor);
		CHECK(QMetaObject::invokeMethod(tree, "collapse", Q_ARG(int, telemetryRow)));
		CHECK(await([&] { return rowOf(descriptor) < 0; }));
		selection->setCurrentIndex(files.indexOfPath(telemetryPath), QItemSelectionModel::NoUpdate);
		press(tree, Qt::Key_Down, Qt::ShiftModifier);
		CHECK(paths() == QStringList{descriptor});
		press(tree, Qt::Key_Down, Qt::ShiftModifier);
		CHECK(paths() == (QStringList{descriptor, events}));
		press(tree, Qt::Key_Down, Qt::ShiftModifier);
		CHECK(paths() == (QStringList{descriptor, events, large}));
		CHECK(QMetaObject::invokeMethod(tree, "expand", Q_ARG(int, telemetryRow)));
		CHECK(await([&] { return rowOf(descriptor) >= 0; }));
		// Ctrl+arrows move the current row alone; Space and Ctrl+Space add it
		// or take it away.
		clickRow(events);
		const int eventsAt = tree->property("currentRow").toInt();
		press(tree, Qt::Key_Down, Qt::ControlModifier);
		CHECK(tree->property("currentRow").toInt() == eventsAt + 1 && paths() == QStringList{events});
		press(tree, Qt::Key_Space);
		CHECK(paths() == (QStringList{events, large}));
		press(tree, Qt::Key_Space, Qt::ControlModifier);
		CHECK(paths() == QStringList{events});
		// Home and End move it, as the arrows do.
		press(tree, Qt::Key_End);
		CHECK(tree->property("currentRow").toInt() == tree->property("rows").toInt() - 1 && paths() == QStringList{large});
		press(tree, Qt::Key_Home, Qt::ShiftModifier);
		CHECK(tree->property("currentRow").toInt() == 0 && files.selectedCount() == files.fileCount());
		press(tree, Qt::Key_Escape);
		// A right click outside the selection selects that file; inside a
		// selection of two or more the menu acts on all of them.
		clickRow(events);
		const auto openMenuOn = [&](const QString& path) {
			CHECK(QMetaObject::invokeMethod(pane, "openMenu", Q_ARG(QVariant, QVariant::fromValue(files.indexOfPath(path))),
			                                Q_ARG(QVariant, QVariant::fromValue<QObject*>(treeItem)), Q_ARG(QVariant, 10),
			                                Q_ARG(QVariant, 10)));
			const auto kind = fileMenu->property("kind").toString();
			fileMenu->setProperty("visible", false);
			return kind;
		};
		CHECK(openMenuOn(large) == QStringLiteral("file") && paths() == QStringList{large});
		clickRow(events, Qt::ControlModifier);
		CHECK(openMenuOn(events) == QStringLiteral("selection") && paths() == (QStringList{events, large}));
		// A folder has its own menu and leaves the selection as it is.
		CHECK(openMenuOn(telemetryPath) == QStringLiteral("folder") && paths() == (QStringList{events, large}));
		press(tree, Qt::Key_Escape);
		CHECK(files.selectedCount() == 0);
		selection->setCurrentIndex(logs2, QItemSelectionModel::NoUpdate);
	}
	const int logsRow = tree->property("currentRow").toInt();
	bool expanded = false;
	CHECK(QMetaObject::invokeMethod(tree, "isExpanded", Q_RETURN_ARG(bool, expanded), Q_ARG(int, logsRow)));
	CHECK(expanded);
	press(tree, Qt::Key_Return);
	CHECK(await([&] {
		bool now = true;
		QMetaObject::invokeMethod(tree, "isExpanded", Q_RETURN_ARG(bool, now), Q_ARG(int, logsRow));
		return !now;
	}));
	press(tree, Qt::Key_Return);
	CHECK(await([&] {
		bool now = false;
		QMetaObject::invokeMethod(tree, "isExpanded", Q_RETURN_ARG(bool, now), Q_ARG(int, logsRow));
		return now;
	}));

	// The viewer: a binary download opens as hex, a CSV as a table with its
	// columns, and the switch moves to text; not one QML warning on the way.
	auto* viewer = child(root, "viewer");
	CHECK(viewer && viewer->property("shownMode").toString().isEmpty());
	viewerContent.setLocalFile(folder.filePath(QStringLiteral("large.bin")));
	CHECK(viewer->property("shownMode").toString() == QStringLiteral("hex"));
	CHECK(await([&] {
		auto* hex = child(root, "fileViewerHex");
		return hex && hex->property("size").toLongLong() == static_cast<qint64>(largeBytes.size()) &&
		       hex->property("rowCount").toLongLong() ==
		           (static_cast<qint64>(largeBytes.size()) + hex->property("bytesPerRow").toInt() - 1) /
		               hex->property("bytesPerRow").toInt();
	}));
	CHECK(!child(root, "hexStatus")->property("text").toString().isEmpty());
	const auto csvPath = folder.filePath(QStringLiteral("viewer.csv"));
	{
		QFile file(csvPath);
		CHECK(file.open(QIODevice::WriteOnly) && file.write("name,value\nGain,2.5\nPeriod,5\n") > 0);
	}
	viewerContent.setDevicePath(QStringLiteral("/config/viewer.csv"));
	viewerContent.setLocalFile(csvPath);
	CHECK(viewer->property("shownMode").toString() == QStringLiteral("table"));
	CHECK(await([&] {
		auto* table = child(root, "fileViewerTable");
		return table && table->property("rows").toInt() == 2 && table->property("columns").toInt() == 2;
	}));
	// Sorted by a heading, filtered, the count of rows shown.
	auto* rows = qobject_cast<telemetry::ux::TableRowsModel*>(viewerContent.rows());
	CHECK(rows);
	rows->sortBy(1);
	CHECK(rows->cellText(0, 1) == QStringLiteral("2.5"));
	rows->sortBy(1);
	CHECK(rows->cellText(0, 1) == QStringLiteral("5") && rows->descending());
	rows->sortBy(1);
	child(root, "tableFilter")->setProperty("text", QStringLiteral("period"));
	CHECK(await([&] { return child(root, "tableShown")->property("text").toString() == QStringLiteral("1 of 2 rows"); }));
	child(root, "tableFilter")->setProperty("text", QString());
	CHECK(await([&] { return child(root, "tableShown")->property("text").toString() == QStringLiteral("2 rows"); }));
	// The table's columns the user arranges (CO-1c): one arrangement per set
	// of headings - moved, sized, sorted from a title's Enter, hidden - kept
	// for the next file with the same headings and not for another.
	{
		auto* layout = child(root, "tableColumnLayout");
		auto* header = child(root, "tableColumnHeader");
		auto* table = child(root, "fileViewerTable");
		CHECK(layout && header && table);
		const auto key = layout->property("key").toString();
		CHECK(key.startsWith(QStringLiteral("viewer.table.")));
		const auto cells = [&] { return header->property("cells").toList(); };
		const auto ids = [&] {
			QStringList out;
			for (const auto& cell : cells())
				out << cell.toMap().value(QStringLiteral("id")).toString();
			return out.join(QLatin1Char('|'));
		};
		const auto widthOf = [&](const QString& id) {
			for (const auto& cell : cells())
				if (cell.toMap().value(QStringLiteral("id")).toString() == id)
					return cell.toMap().value(QStringLiteral("width")).toReal();
			return -1.0;
		};
		CHECK(await([&] { return ids() == QStringLiteral("name|value"); }));
		CHECK(column_sizing::passes(qobject_cast<QQuickWindow*>(root), qobject_cast<QQuickItem*>(header), QStringLiteral("table"), true));
		rows->clearSort();
		bool done = false;
		CHECK(QMetaObject::invokeMethod(layout, "move", Q_RETURN_ARG(bool, done), Q_ARG(QString, QStringLiteral("value")),
		                                Q_ARG(int, 0)));
		CHECK(done && await([&] { return rows->heading(0) == QStringLiteral("value") && ids() == QStringLiteral("value|name"); }));
		CHECK(rows->cellText(0, 1) == QStringLiteral("Gain") && rows->numeric(0) && !rows->numeric(1));
		const auto nameBefore = widthOf(QStringLiteral("name"));
		CHECK(QMetaObject::invokeMethod(layout, "setWidthEms", Q_RETURN_ARG(bool, done),
		                                Q_ARG(QString, QStringLiteral("name")), Q_ARG(double, 14.0)));
		CHECK(done && await([&] { return widthOf(QStringLiteral("name")) > nameBefore + 20; }));
		// Enter on a title sorts by its column, as a click does.
		CHECK(QMetaObject::invokeMethod(header, "activated", Q_ARG(QString, QStringLiteral("value"))));
		CHECK(rows->sortedColumn() == 0 && rows->cellText(0, 0) == QStringLiteral("2.5"));
		rows->clearSort();
		// Hidden: Value leaves the view and every action on it.
		CHECK(QMetaObject::invokeMethod(layout, "setShown", Q_RETURN_ARG(bool, done),
		                                Q_ARG(QString, QStringLiteral("value")), Q_ARG(bool, false)));
		CHECK(done && await([&] { return table->property("columns").toInt() == 1 && rows->heading(0) == QStringLiteral("name"); }));
		CHECK(rows->rowText(0, QStringLiteral("tsv")) == QStringLiteral("Gain"));
		CHECK(QMetaObject::invokeMethod(layout, "setShown", Q_RETURN_ARG(bool, done),
		                                Q_ARG(QString, QStringLiteral("value")), Q_ARG(bool, true)));
		CHECK(done && await([&] { return table->property("columns").toInt() == 2 && rows->heading(0) == QStringLiteral("value"); }));
		// The next file with these headings: the same arrangement.
		const auto write = [&](const char* name, const char* bytes) {
			const auto path = folder.filePath(QString::fromLatin1(name));
			QFile file(path);
			CHECK(file.open(QIODevice::WriteOnly) && file.write(bytes) > 0);
			return path;
		};
		viewerContent.setLocalFile(write("viewer-2.csv", "name,value\nOffset,1\n"));
		CHECK(await([&] {
			return rows->rowCount() == 1 && layout->property("key").toString() == key && rows->heading(0) == QStringLiteral("value");
		}));
		// Another set of headings: its own arrangement, the file's order.
		viewerContent.setLocalFile(write("other.csv", "time,level\n1,2\n"));
		CHECK(await([&] {
			return layout->property("key").toString() != key && rows->heading(0) == QStringLiteral("time") &&
			       ids() == QStringLiteral("time|level");
		}));
		viewerContent.setLocalFile(csvPath);
		CHECK(await([&] { return rows->rowCount() == 2 && rows->heading(0) == QStringLiteral("value"); }));
		// A Viewer tab closed: its content goes first and the pane's columns
		// change as it goes; the pane's deferred arrangement must go with the
		// pane, not run on a pane that is gone (the client's run_all saw
		// TablePane TypeErrors from Qt.callLater there).
		{
			auto content = std::make_unique<telemetry::ux::FileContent>();
			content->setDevicePath(QStringLiteral("/config/closed.csv"));
			content->setLocalFile(csvPath);
			QQmlComponent component(&engine);
			component.setData(QByteArrayLiteral("import QtQuick\nimport Telemetry.UX\nTablePane { width: 400; height: 300 }"),
			                  QUrl());
			std::unique_ptr<QObject> closed(component.createWithInitialProperties(
			    {{QStringLiteral("content"), QVariant::fromValue<QObject*>(content.get())}}));
			CHECK(closed);
			auto* shown = qobject_cast<QQuickWindow*>(root);
			if (auto* item = qobject_cast<QQuickItem*>(closed.get()); item && shown)
				item->setParentItem(shown->contentItem());
			CHECK(await([&] { return closed->property("columnIds").toList().size() == 2; }));
			QTest::qWait(50);
			const auto before = warnings.size();
			content.reset();
			closed.reset();
			QTest::qWait(100);
			for (int i = before; i < warnings.size(); ++i)
				std::printf("after the tab closed: %s\n", qPrintable(warnings[i]));
			CHECK(warnings.size() == before);
		}
		bool reset = false;
		CHECK(QMetaObject::invokeMethod(layout, "reset", Q_RETURN_ARG(bool, reset)));
		CHECK(reset && await([&] { return rows->heading(0) == QStringLiteral("name") && ids() == QStringLiteral("name|value"); }));
	}
	CHECK(child(root, "fileViewerFooter")->property("text").toString().endsWith(QStringLiteral("/config/viewer.csv")));
	CHECK(QMetaObject::invokeMethod(delegate(root, "fileViewerMode_text"), "clicked"));
	CHECK(viewer->property("shownMode").toString() == QStringLiteral("text"));
	// The text: numbered lines, Find with its count, Go to line.
	CHECK(await([&] {
		auto* list = child(root, "textLines");
		return list && list->property("count").toInt() == 3;
	}));
	auto* textPane = child(root, "textPane");
	CHECK(QMetaObject::invokeMethod(child(root, "textFind"), "open"));
	child(root, "textFindField")->setProperty("text", QStringLiteral("gain"));
	CHECK(await([&] { return child(root, "textFindCount")->property("text").toString() == QStringLiteral("1 of 1"); }));
	CHECK(child(root, "textLines")->property("currentIndex").toInt() == 1);
	CHECK(QMetaObject::invokeMethod(child(root, "textFind"), "close"));
	CHECK(QMetaObject::invokeMethod(textPane, "openGoto"));
	child(root, "textGotoField")->setProperty("text", QStringLiteral("3"));
	CHECK(QMetaObject::invokeMethod(child(root, "textGotoField"), "accepted"));
	CHECK(child(root, "textLines")->property("currentIndex").toInt() == 2);
	child(root, "textGotoField")->setProperty("text", QStringLiteral("9"));
	CHECK(QMetaObject::invokeMethod(textPane, "openGoto"));
	child(root, "textGotoField")->setProperty("text", QStringLiteral("9"));
	CHECK(QMetaObject::invokeMethod(child(root, "textGotoField"), "accepted"));
	CHECK(child(root, "textGotoProblem")->property("text").toString() == QStringLiteral("No line 9: the text has 3 lines"));
	CHECK(QMetaObject::invokeMethod(textPane, "closeGoto"));
	// Editing's pictograms on the viewer's row, each named with the file:
	// Edit shows the bytes and starts editing, pressed again it stops; Save
	// waits for an edit.
	auto* editTool = child(root, "hexEdit");
	CHECK(editTool && editTool->property("visible").toBool() &&
	      editTool->property("text").toString().contains(QStringLiteral("viewer.csv")));
	CHECK(!child(root, "hexSave")->property("enabled").toBool());
	CHECK(QMetaObject::invokeMethod(editTool, "clicked"));
	CHECK(viewer->property("shownMode").toString() == QStringLiteral("hex") && viewerContent.editing() &&
	      editTool->property("switchedOn").toBool());
	CHECK(QMetaObject::invokeMethod(editTool, "clicked"));
	CHECK(!viewerContent.editing() && !viewerContent.modified());
	// A file the host keeps read-only (FL-1c): Edit off with the reason in its
	// tooltip, editing refused however asked, the state line saying Read-only.
	const auto readOnlyText = QStringLiteral("Read-only: viewer.csv is one of the connection's own files.");
	const telemetry::ux::FileContent::ReadOnlyLookup readOnly = [&](const QString& path) {
		return path == QStringLiteral("/config/viewer.csv") ? readOnlyText : QString{};
	};
	viewerContent.setReadOnlyLookup(&readOnly);
	CHECK(viewerContent.reload());
	CHECK(await([&] { return !editTool->property("enabled").toBool(); }));
	CHECK(editTool->property("disabledReason").toString() == readOnlyText);
	{
		QQmlExpression tip(qmlContext(editTool), editTool, QStringLiteral("ToolTip.text"));
		CHECK(tip.evaluate().toString().endsWith(QStringLiteral("(%1)").arg(readOnlyText)));
	}
	CHECK(QMetaObject::invokeMethod(viewer, "startEditing"));
	CHECK(!viewerContent.editing());
	CHECK(child(root, "hexEditState")->property("text").toString() == QStringLiteral("Read-only"));
	viewerContent.setReadOnlyLookup(nullptr);
	CHECK(viewerContent.reload());
	CHECK(await([&] { return editTool->property("enabled").toBool(); }));
	// A copy its codec cannot read: the reason, then the ways back - Restore
	// the device's version (the device's bytes known and different) and Read
	// again from the device (the host can).
	const std::vector<telemetry::ux::FileCodec> failingCodecs{telemetry::ux::FileCodec{
	    QStringLiteral("Demo"),
	    [](const telemetry::ux::FileIdentity& identity) {
		    return identity.devicePath == QStringLiteral("/config/viewer.csv") ? telemetry::ux::FileMatch::Path
		                                                                        : telemetry::ux::FileMatch::No;
	    },
	    [](const QByteArray&, const telemetry::ux::FileCodecContext&, QString& error) -> std::unique_ptr<QObject> {
		    error = QStringLiteral("not a demo");
		    return nullptr;
	    },
	    {}}};
	const telemetry::ux::FileCodecContext noContext;
	QByteArray deviceCsv;
	{
		QFile file(csvPath);
		CHECK(file.open(QIODevice::ReadOnly));
		deviceCsv = file.readAll();
		deviceCsv[0] = deviceCsv[0] == 'x' ? 'y' : 'x';
	}
	const telemetry::ux::FileContent::ReferenceLookup reference =
	    [&](const QString&, const QString&) -> std::optional<telemetry::ux::FileContent::Reference> {
		return telemetry::ux::FileContent::Reference{deviceCsv, QStringLiteral("the device's bytes as read at 12:04"),
		                                             false, QDateTime::currentDateTime()};
	};
	viewerContent.setCodecs(&failingCodecs, &noContext);
	viewerContent.setReferenceLookup(&reference);
	viewer->setProperty("reloadable", true);
	CHECK(viewerContent.reload());
	CHECK(await([&] { return child(root, "fileViewerCodecProblem")->property("visible").toBool(); }));
	CHECK(child(root, "fileViewerCodecProblem")->property("text").toString() ==
	      QStringLiteral("Not a valid Demo file: not a demo"));
	auto* restoreLink = child(root, "fileViewerCodecRestore");
	auto* readAgainLink = child(root, "fileViewerCodecReadAgain");
	CHECK(restoreLink && restoreLink->property("visible").toBool() && readAgainLink &&
	      readAgainLink->property("visible").toBool());
	CHECK(QMetaObject::invokeMethod(restoreLink, "clicked"));
	CHECK(await([&] { return child(root, "restoreDeviceDialog")->property("visible").toBool(); }));
	CHECK(QMetaObject::invokeMethod(child(root, "restoreDeviceDialog"), "reject"));
	CHECK(await([&] { return !child(root, "restoreDeviceDialog")->property("visible").toBool(); }));
	viewer->setProperty("reloadable", false);
	CHECK(!readAgainLink->property("visible").toBool());
	// Next difference from a host's menu: the first byte, other than the
	// device's, selected in Hex, where Go to is offered too.
	{
		const auto before = viewer->property("mode");
		CHECK(viewer->property("differences").toBool());
		QVariant words;
		CHECK(QMetaObject::invokeMethod(viewer, "nextDifference", Q_RETURN_ARG(QVariant, words), Q_ARG(QVariant, true)));
		CHECK(words.toString().isEmpty() && viewer->property("shownMode").toString() == QStringLiteral("hex"));
		CHECK(viewer->property("findable").toBool() && viewer->property("goable").toBool());
		viewer->setProperty("mode", before);
	}
	viewerContent.setCodecs(nullptr, nullptr);
	viewerContent.setReferenceLookup(nullptr);
	CHECK(viewerContent.reload());
	CHECK(await([&] { return !child(root, "fileViewerCodecProblem")->property("visible").toBool(); }));
	// Find from a host's menu opens the table's own; a table has no Go to.
	CHECK(!viewer->property("differences").toBool());
	{
		const auto before = viewer->property("mode");
		viewer->setProperty("mode", QStringLiteral("table"));
		CHECK(viewer->property("shownMode").toString() == QStringLiteral("table") &&
		      viewer->property("findable").toBool() && !viewer->property("goable").toBool());
		CHECK(QMetaObject::invokeMethod(viewer, "openFind"));
		CHECK(child(root, "tableFind")->property("visible").toBool());
		CHECK(QMetaObject::invokeMethod(child(root, "tableFind"), "close"));
		viewer->setProperty("mode", before);
		// Closed before its queued focus came: the hidden field takes none.
		QTest::qWait(20);
		CHECK(!child(root, "tableFindField")->property("activeFocus").toBool());
	}
	// The file's actions are in its ⋯ menu, in the two places' words (FL-1e):
	// Read again from the device, for a device's file; Save a copy as…, which
	// writes what the tab shows itself (its dialog is not opened here) - the
	// separate "Save the edited bytes as…" is gone; Copy path the device's path.
	CHECK(child(root, "fileViewerMore") && !child(root, "fileViewerMore")->property("text").toString().isEmpty());
	CHECK(QMetaObject::invokeMethod(viewer, "openMenu"));
	CHECK(await([&] {
		return child(root, "fileViewerMenu")->property("visible").toBool();
	}));
	CHECK(child(root, "fileViewerReload")->property("visible").toBool() &&
	      child(root, "fileViewerReload")->property("text").toString() ==
	          QStringLiteral("&Read again from the device (not connected)\tCtrl+R") &&
	      !child(root, "fileViewerReload")->property("enabled").toBool());
	CHECK(child(root, "fileViewerSaveAs")->property("text").toString() == QStringLiteral("Save a cop&y as…\tCtrl+Shift+S") &&
	      child(root, "fileViewerSaveAs")->property("enabled").toBool() && !child(root, "hexSaveCopy"));
	CHECK(QMetaObject::invokeMethod(child(root, "fileViewerCopyPath"), "triggered"));
	CHECK(QGuiApplication::clipboard()->text() == QStringLiteral("/config/viewer.csv"));
	child(root, "fileViewerMenu")->setProperty("visible", false);

	// FL-1e: the state line - how the copy stands with the device's file
	// first, then its size, format and path; the times on hover; a change
	// announced to a screen reader, the first state of a file not.
	static QStringList announced;
	const auto previousHandler = QAccessible::installUpdateHandler([](QAccessibleEvent* event) {
		if (event->type() == QAccessible::Announcement)
			announced << static_cast<QAccessibleAnnouncementEvent*>(event)->message();
	});
	QAccessible::setActive(true);
	auto* footer = child(root, "fileViewerFooter");
	auto* stateLine = child(root, "fileViewerState");
	const auto stateText = [&] { return viewer->property("stateText").toString(); };
	const auto stateKind = [&] { return viewer->property("stateKind").toString(); };
	const auto shortTime = [](const QDateTime& when) { return QLocale().toString(when.time(), QLocale::ShortFormat); };
	QByteArray deviceView;
	{
		QFile file(csvPath);
		CHECK(file.open(QIODevice::ReadOnly));
		deviceView = file.readAll();
	}
	// A time a minute before or after now, kept on today's date: across
	// midnight the viewer writes the date too, which these words do not
	// expect (a run at 00:00:08 failed so).
	const auto todayShifted = [](int seconds) {
		const auto now = QDateTime::currentDateTime();
		const auto shifted = now.addSecs(seconds);
		return shifted.date() == now.date() ? shifted : now;
	};
	auto readAt = todayShifted(-60);
	bool written = false;
	std::optional<QByteArray> deviceSide = deviceView;
	const telemetry::ux::FileContent::ReferenceLookup layer =
	    [&](const QString&, const QString&) -> std::optional<telemetry::ux::FileContent::Reference> {
		if (!deviceSide)
			return std::nullopt;
		return telemetry::ux::FileContent::Reference{*deviceSide, QStringLiteral("the device's bytes as read"), written,
		                                             readAt};
	};
	viewerContent.setReferenceLookup(&layer);
	viewer->setProperty("deviceConnected", true);
	CHECK(viewerContent.reload());
	CHECK(stateKind() == QStringLiteral("same") &&
	      stateText() == QStringLiteral("Same as the device's · read %1").arg(shortTime(readAt)));
	CHECK(footer->property("text").toString() ==
	      QStringLiteral("%1 · %2 · %3 · /config/viewer.csv").arg(stateText(), viewerContent.sizeText(), viewerContent.format()));
	CHECK(stateLine && stateLine->property("visible").toBool());
	{
		const auto details = footer->property("details").toString();
		CHECK(details.contains(QStringLiteral("On this computer: %1").arg(csvPath)) &&
		      details.contains(QStringLiteral("On the device: /config/viewer.csv")) &&
		      details.contains(QStringLiteral("Read from the device: %1").arg(shortTime(readAt))) &&
		      details.contains(QStringLiteral("Saved on this computer: ")));
		QQmlExpression name(qmlContext(footer), footer, QStringLiteral("Accessible.name"));
		CHECK(name.evaluate().toString() == footer->property("text").toString());
	}
	// Its device not connected: said after the state.
	viewer->setProperty("deviceConnected", false);
	CHECK(stateText().endsWith(QStringLiteral(" · not connected")));
	viewer->setProperty("deviceConnected", true);
	announced.clear();
	// Saved in the project with a byte the device's is not: the info colour.
	viewerContent.setEditing(true);
	CHECK(viewerContent.overwrite(0, QByteArray(1, deviceView[0] == 'q' ? 'r' : 'q')));
	// An edit not saved leaves the line as it is: it is about the saved copy.
	CHECK(stateKind() == QStringLiteral("same"));
	CHECK(viewerContent.save().isEmpty());
	viewerContent.setEditing(false);
	CHECK(stateKind() == QStringLiteral("saved") &&
	      stateText() == QStringLiteral("Changed on this computer · 1 byte differs from the device's"));
	CHECK(stateLine->property("color").value<QColor>() ==
	      QQmlExpression(qmlContext(stateLine), stateLine, QStringLiteral("Theme.info")).evaluate().value<QColor>());
	CHECK(await([&] { return announced.contains(stateText()); }));
	// The device's file known to have changed since: a warning.
	viewerContent.setDeviceChanged(true);
	CHECK(stateKind() == QStringLiteral("changed") &&
	      stateText() == QStringLiteral("! The device's file changed after %1").arg(shortTime(readAt)));
	CHECK(stateLine->property("color").value<QColor>() ==
	      QQmlExpression(qmlContext(stateLine), stateLine, QStringLiteral("Theme.warning")).evaluate().value<QColor>());
	viewerContent.setDeviceChanged(false);
	// Written to the device and read back after the copy was saved.
	{
		QFile file(csvPath);
		CHECK(file.open(QIODevice::ReadOnly));
		deviceSide = file.readAll();
	}
	written = true;
	readAt = todayShifted(60);
	viewerContent.refreshReference();
	CHECK(stateKind() == QStringLiteral("written") &&
	      stateText() == QStringLiteral("Written %1 · read back the same").arg(shortTime(readAt)));
	(*deviceSide)[1] = (*deviceSide)[1] == 'q' ? 'r' : 'q';
	viewerContent.refreshReference();
	CHECK(stateKind() == QStringLiteral("writtenDiffers") &&
	      stateText() == QStringLiteral("Written %1 · 1 byte reads back different").arg(shortTime(readAt)));
	// Saved again after that write: the saved copy's difference.
	readAt = todayShifted(-60);
	viewerContent.refreshReference();
	CHECK(stateKind() == QStringLiteral("saved"));
	written = false;
	// Not known.
	deviceSide.reset();
	viewerContent.refreshReference();
	CHECK(stateKind() == QStringLiteral("unknown") && stateText() == QStringLiteral("The device's bytes are not known"));
	// Read-only, with the host's few words.
	{
		QFile file(csvPath);
		CHECK(file.open(QIODevice::ReadOnly));
		deviceSide = file.readAll();
	}
	viewerContent.setReadOnlyLookup(&readOnly);
	viewer->setProperty("readOnlyNote", QStringLiteral("one of the connection's own files"));
	CHECK(viewerContent.reload());
	CHECK(stateKind() == QStringLiteral("readOnly") &&
	      stateText() == QStringLiteral("Read-only · one of the connection's own files"));
	viewerContent.setReadOnlyLookup(nullptr);
	viewer->setProperty("readOnlyNote", QString());
	// A file from disk has no state: its size, format and path only.
	viewerContent.setDevicePath({});
	CHECK(viewerContent.reload());
	CHECK(stateText().isEmpty() && !stateLine->property("visible").toBool() &&
	      footer->property("text").toString().endsWith(csvPath));
	viewerContent.setDevicePath(QStringLiteral("/config/viewer.csv"));
	CHECK(viewerContent.reload());

	// FL-1f: a descriptor that is not the connected device's says so over
	// its view; with the device's bytes of it as read, its state line says
	// the device's file changed after that read.
	const auto descriptorCopy = folder.filePath(QStringLiteral("descriptor.bin"));
	QByteArray earlier("TDS3");
	earlier.append(QByteArray(12, '\0'));
	for (const auto byte : {0x11, 0x0D, 0xE4, 0x7B, 0xC0, 0x91, 0x2A, 0x3F})
		earlier.append(static_cast<char>(byte));
	earlier.append(QByteArray(40, 'd'));
	{
		QFile file(descriptorCopy);
		CHECK(file.open(QIODevice::WriteOnly) && file.write(earlier) == earlier.size());
	}
	const std::vector<telemetry::ux::FileCodec> descriptorCodecs{telemetry::ux::FileCodec{
	    QStringLiteral("Descriptor"),
	    [](const telemetry::ux::FileIdentity& identity) {
		    return identity.devicePath == QStringLiteral("/telemetry/descriptor.bin") ? telemetry::ux::FileMatch::Path
		                                                                               : telemetry::ux::FileMatch::No;
	    },
	    [](const QByteArray&, const telemetry::ux::FileCodecContext&, QString&) -> std::unique_ptr<QObject> {
		    return std::make_unique<QObject>();
	    },
	    {}}};
	quint64 connectedPrint = 0x9B1000000000002AULL;
	telemetry::ux::FileCodecContext connectedContext;
	connectedContext.connectedFingerprint = [&](quint64& fingerprint) {
		fingerprint = connectedPrint;
		return true;
	};
	deviceSide = earlier;
	written = false;
	readAt = todayShifted(-60);
	viewerContent.setCodecs(&descriptorCodecs, &connectedContext);
	viewerContent.setDevicePath(QStringLiteral("/telemetry/descriptor.bin"));
	viewerContent.setLocalFile(descriptorCopy);
	viewer->setProperty("reloadable", true);
	viewer->setProperty("deviceConnected", true);
	auto* otherBar = child(root, "fileViewerOtherDescriptorBar");
	auto* otherText = child(root, "fileViewerOtherDescriptor");
	CHECK(await([&] { return viewerContent.decoded() && otherBar->property("visible").toBool(); }));
	CHECK(otherText->property("text").toString() ==
	      QStringLiteral("This descriptor is not the connected device's (3f2a… against 9b10…)"));
	CHECK(child(root, "fileViewerOtherDescriptorReadAgain")->property("visible").toBool());
	CHECK(stateKind() == QStringLiteral("changed") &&
	      stateText() == QStringLiteral("! The device's file changed after %1").arg(shortTime(readAt)));
	{
		QQmlExpression role(qmlContext(otherText), otherText, QStringLiteral("Accessible.role"));
		CHECK(role.evaluate().toInt() == QAccessible::AlertMessage);
	}
	// A program of one's own from it: over the view while the host makes programs and the row has room.
	{
		const auto offered = [&](const char* name) {
			auto* button = qobject_cast<QQuickItem*>(child(child(root, name), "fileViewerProgram"));
			CHECK(button);
			return button->property("visible").toBool();
		};
		auto* window = qobject_cast<QQuickWindow*>(root);
		const auto wide = window->width();
		window->setWidth(640);
		CHECK(await([&] { return offered("viewer"); }));
		auto* plain = child(root, "plainViewer");
		plain->setProperty("content", viewer->property("content"));
		CHECK(offered("viewer") && plain->property("ready").toBool() && !offered("plainViewer"));
		plain->setProperty("content", QVariant::fromValue<QObject*>(nullptr));
		CHECK(QMetaObject::invokeMethod(child(child(root, "viewer"), "fileViewerProgram"), "clicked"));
		CHECK(root->property("lastProgram").toString() == descriptorCopy);
		// Never in the place of the others: wherever it stands, the last of the row ends inside the viewer.
		int shownAt = 0;
		for (int width = 280; width <= 640; width += 20) {
			window->setWidth(width);
			QTest::qWait(20);
			auto* view = qobject_cast<QQuickItem*>(child(root, "viewer"));
			auto* last = qobject_cast<QQuickItem*>(child(view, "fileViewerMore"));
			if (!offered("viewer") || !last->isVisible())
				continue;
			shownAt = shownAt ? shownAt : width;
			CHECK(last->mapToItem(view, QPointF(last->width(), 0)).x() <= view->width() + 0.5);
		}
		std::printf("  Your own Qt program stands from %d px\n", shownAt);
		CHECK(shownAt > 280);
		window->setWidth(280);
		CHECK(await([&] { return !offered("viewer"); }));
		CHECK(child(child(root, "viewer"), "fileViewerProgramItem")->property("text").toString() == QStringLiteral("Your own &Qt program\u2026"));
		window->setWidth(wide);
	}
	// Its device not the one connected: the banner stays, the line does not
	// call it a change of this device's file.
	viewer->setProperty("deviceConnected", false);
	CHECK(otherBar->property("visible").toBool() && stateKind() != QStringLiteral("changed"));
	viewer->setProperty("deviceConnected", true);
	// The connected device gives this descriptor after all: nothing to say.
	connectedPrint = 0x3F2A91C07BE40D11ULL;
	CHECK(QMetaObject::invokeMethod(&viewerContent, "contextChanged"));
	CHECK(await([&] { return !otherBar->property("visible").toBool(); }) && stateKind() == QStringLiteral("same"));
	viewerContent.setCodecs(nullptr, nullptr);
	viewerContent.setReferenceLookup(nullptr);
	viewer->setProperty("reloadable", false);
	viewerContent.setDevicePath(QStringLiteral("/config/viewer.csv"));
	viewerContent.setLocalFile(csvPath);
	CHECK(await([&] { return viewerContent.loaded() && !child(viewer, "fileViewerProgram")->property("visible").toBool(); }));

	// FL-1e: the Device tree marks a file whose copy in the project is saved
	// differently from the device's bytes as read: a ≠ after its name in the
	// info colour, its words on hover and in the row's spoken name.
	const auto deviceFolder = folder.filePath(QStringLiteral("devices/Bench"));
	const auto eventsCopy = DeviceFileTransfers::localPathFor(deviceFolder, QStringLiteral("/logs/events.csv"));
	const QByteArray eventsDevice(reinterpret_cast<const char*>(eventsBytes.data()),
	                              static_cast<qsizetype>(eventsBytes.size()));
	auto eventsSaved = eventsDevice;
	eventsSaved[0] = 'Z';
	CHECK(QDir().mkpath(QFileInfo(eventsCopy).absolutePath()));
	{
		QFile file(eventsCopy);
		CHECK(file.open(QIODevice::WriteOnly) && file.write(eventsSaved) == eventsSaved.size());
	}
	const auto eventsRead = todayShifted(-30);
	CHECK(telemetry::ux::DeviceBytes::keepBytes(deviceFolder, eventsCopy, QStringLiteral("/logs/events.csv"),
	                                            eventsDevice, eventsRead)
	          .isEmpty());
	files.setCopyFolder(deviceFolder);
	QQuickItem* eventsMarked = nullptr;
	CHECK(await([&] {
		eventsMarked = delegateWhere(root, "deviceFileRow", "name", QStringLiteral("events.csv"));
		return eventsMarked && eventsMarked->property("copyDiffers").toInt() == 1;
	}));
	auto* mark = visualChild(eventsMarked, QStringLiteral("deviceFileCopyDiffers"));
	CHECK(mark && mark->isVisible() && mark->property("text").toString() == QStringLiteral("≠"));
	CHECK(eventsMarked->property("copyTip").toString() ==
	      QStringLiteral("Your copy on this computer has 1 changed byte. Opening the file leaves it as it is."));
	{
		QQmlExpression name(qmlContext(eventsMarked), eventsMarked, QStringLiteral("Accessible.name"));
		CHECK(name.evaluate().toString().endsWith(QStringLiteral(", your copy on this computer is changed")));
	}
	auto* descriptorRow = delegateWhere(root, "deviceFileRow", "name", QStringLiteral("descriptor.bin"));
	CHECK(descriptorRow && !visualChild(descriptorRow, QStringLiteral("deviceFileCopyDiffers"))->isVisible());
	// Saved back to the device's bytes: told, and the mark goes.
	{
		QFile file(eventsCopy);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(eventsDevice) == eventsDevice.size());
	}
	telemetry::ux::DeviceBytes::changed();
	files.refreshCopies();
	CHECK(await([&] { return eventsMarked->property("copyDiffers").toInt() == 0 && !mark->isVisible(); }));
	files.setCopyFolder({});
	QAccessible::setActive(false);
	QAccessible::installUpdateHandler(previousHandler);

	// DV-1: the Viewer's Descriptor and Values views draw the Device tree's
	// rows - a group at the top with no family level above it, its kind's icon
	// before its name, its count in its family's word.
	{
		telemetry::ux::OpenFiles open;
		telemetry::ux::installTelemetryCodecs(open);
		CHECK(QDir(folder.path()).mkpath(QStringLiteral("dv1/telemetry")));
		const auto descriptorPath = folder.filePath(QStringLiteral("dv1/telemetry/descriptor.bin"));
		const auto valuesPath = folder.filePath(QStringLiteral("dv1/telemetry/values.bin"));
		const auto save = [](const QString& path, const QByteArray& bytes) {
			QFile file(path);
			return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
		};
		CHECK(save(descriptorPath,
		           QByteArray(reinterpret_cast<const char*>(packed.data()), static_cast<qsizetype>(packed.size()))));
		const auto values = valuesBytes();
		CHECK(values.startsWith("TVL3") && save(valuesPath, values));
		open.open(descriptorPath, QStringLiteral("/telemetry/descriptor.bin"));
		open.open(valuesPath, QStringLiteral("/telemetry/values.bin"));
		const auto modeBefore = viewer->property("mode");
		viewer->setProperty("mode", QStringLiteral("decoded"));

		auto* shownDescriptor = open.contentFor(descriptorPath);
		CHECK(shownDescriptor && shownDescriptor->decoded());
		viewer->setProperty("content", QVariant::fromValue<QObject*>(shownDescriptor));
		QQuickItem* group = nullptr;
		CHECK(await([&] { return (group = delegateWhere(root, "descriptorRow", "name", QStringLiteral("test"))) != nullptr; }));
		auto* kind = visualChild(group, QStringLiteral("descriptorRowKind"));
		CHECK(kind && kind->isVisible() && kind->property("name").toString() == QStringLiteral("group"));
		CHECK(visualChild(group, QStringLiteral("descriptorRowCount"))->property("text").toString() == QStringLiteral("1 Field"));
		{
			auto* sizing = qobject_cast<QQuickItem*>(child(root, "descriptorColumnHeader"));
			CHECK(sizing);
			if (sizing)
				CHECK(column_sizing::passes(qobject_cast<QQuickWindow*>(root), sizing, QStringLiteral("descriptor")));
		}
		// NT-1, one key map: "*" opens everything under the row, its rows not
		// made yet included, "-" folds it, Enter opens the row alone.
		{
			auto* tree = qobject_cast<QQuickItem*>(child(root, "descriptorTree"));
			CHECK(tree);
			tree->forceActiveFocus();
			auto* window = qobject_cast<QWindow*>(root);
			const auto rows = [&] { return tree->property("rows").toInt(); };
			const auto current = [&] { return tree->property("currentRow").toInt(); };
			QTest::keyClick(window, Qt::Key_Home);
			CHECK(await([&] { return current() == 0; }));
			QTest::keyClick(window, Qt::Key_Minus);
			CHECK(await([&] { return rows() == 1; }));
			QTest::keyClick(window, Qt::Key_Asterisk);
			CHECK(await([&] { return rows() > 1 && current() == 0; }));
			// CO-2: the rows' cells stand under the headings' titles, also
			// after a column was sized.
			{
				const auto scene = [](QQuickItem* item) { return item->mapToScene(QPointF{}).x(); };
				const auto lined = [&] {
					QList<QQuickItem*> types, access;
					visualChildren(tree, QStringLiteral("descriptorRowType"), types);
					visualChildren(tree, QStringLiteral("descriptorRowAccess"), access);
					auto* headings = qobject_cast<QQuickItem*>(child(root, "descriptorHeadings"));
					auto* typeTitle = visualChild(headings, QStringLiteral("descriptorTypeHeading"));
					auto* accessTitle = visualChild(headings, QStringLiteral("descriptorAccessHeading"));
					int seen = 0;
					for (auto* item : types)
						if (item->isVisible() && ++seen && std::abs(scene(item) - scene(typeTitle)) > 0.5)
							return false;
					for (auto* item : access)
						if (item->isVisible() && std::abs(scene(item) - scene(accessTitle)) > 0.5)
							return false;
					return seen > 0;
				};
				CHECK(await(lined));
				auto* layout = child(root, "descriptorColumnLayout");
				bool done = false;
				CHECK(QMetaObject::invokeMethod(layout, "setWidthEms", Q_RETURN_ARG(bool, done),
				                                Q_ARG(QString, QStringLiteral("type")), Q_ARG(double, 9.0)));
				CHECK(done && await(lined));
				CHECK(QMetaObject::invokeMethod(layout, "reset", Q_RETURN_ARG(bool, done)) && await(lined));
			}
			QTest::keyClick(window, Qt::Key_End);
			CHECK(await([&] { return current() == rows() - 1; }));
			QTest::keyClick(window, Qt::Key_Home);
			QTest::keyClick(window, Qt::Key_Return);
			CHECK(await([&] { return rows() == 1 && current() == 0; }));
			// Find: the group is the one match, and Escape clears it.
			auto* field = qobject_cast<QQuickItem*>(child(root, "descriptorFind"));
			auto* matches = child(root, "descriptorMatches");
			CHECK(field && matches);
			field->forceActiveFocus();
			field->setProperty("text", QStringLiteral("test"));
			CHECK(await([&] { return matches->property("text").toString() == QStringLiteral("1 match"); }));
			QTest::keyClick(window, Qt::Key_Escape);
			CHECK(await([&] { return field->property("text").toString().isEmpty() && matches->property("text").toString().isEmpty(); }));
		}

		auto* shownValues = open.contentFor(valuesPath);
		CHECK(shownValues && shownValues->decoded());
		viewer->setProperty("content", QVariant::fromValue<QObject*>(shownValues));
		CHECK(await([&] { return (group = delegateWhere(root, "valuesRow", "name", QStringLiteral("test"))) != nullptr; }));
		kind = visualChild(group, QStringLiteral("valuesRowKind"));
		CHECK(kind && kind->isVisible() && kind->property("name").toString() == QStringLiteral("group"));
		// CO-1c: the Values view's columns the user arranges, hung from the
		// right edge - Type moved before Value, Type hidden, Reset - a Field's
		// cells under the titles each time, a group's count to the right edge.
		{
			auto* valuesTree = qobject_cast<QQuickItem*>(child(root, "valuesTree"));
			auto* layout = child(root, "valuesColumnLayout");
			CHECK(valuesTree && layout && child(root, "valuesColumnHeader") &&
			      layout->property("key").toString() == QStringLiteral("viewer.values"));
			CHECK(QMetaObject::invokeMethod(valuesTree, "expand", Q_ARG(int, 0)));
			QQuickItem* field = nullptr;
			CHECK(await([&] { return (field = delegateWhere(root, "valuesRow", "kind", QStringLiteral("field"))) != nullptr; }));
			const auto xIn = [valuesTree](QQuickItem* item) { return item->mapToItem(valuesTree, QPointF{}).x(); };
			const auto title = [&](const char* name) { return qobject_cast<QQuickItem*>(child(root, name)); };
			// The Field's value cell and type under their titles, or both hidden.
			const auto lined = [&] {
				auto* value = visualChild(field, QStringLiteral("valuesRowValue"));
				auto* type = visualChild(field, QStringLiteral("valuesRowType"));
				auto* typeTitle = title("valuesTypeHeading");
				return value && type && std::abs(xIn(value->parentItem()) - xIn(title("valuesValueHeading"))) < 0.5 &&
				       type->isVisible() == typeTitle->isVisible() &&
				       (!type->isVisible() || std::abs(xIn(type) - xIn(typeTitle)) < 0.5);
			};
			CHECK(await(lined) && xIn(title("valuesValueHeading")) < xIn(title("valuesTypeHeading")));
			CHECK(column_sizing::passes(qobject_cast<QQuickWindow*>(root),
			                            qobject_cast<QQuickItem*>(child(root, "valuesColumnHeader")), QStringLiteral("values")));
			CHECK(await([&] { return midway(valuesTree, "valuesRow", {"valuesRowKind", "valuesRowValue", "valuesRowType"}) >= 4; }));
			// NT-1: a row starts as every tree's does - the glyph as large as
			// its slot in the type scale, at the chevron's slot's end - and has
			// an indent guide for each level above it.
			auto* glyph = visualChild(field, QStringLiteral("valuesRowKind"));
			const auto indent = field->property("indentation").toReal(), margin = field->property("leftMargin").toReal();
			CHECK(glyph && indent > 0 && std::abs(glyph->width() - indent) < 0.5);
			CHECK(std::abs(glyph->mapToItem(field, QPointF{}).x() - (margin + 2 * indent)) <= 1);
			QList<QQuickItem*> guides;
			visualChildren(field, QStringLiteral("indentGuide"), guides);
			CHECK(guides.size() == 1 && guides.first()->isVisible() && guides.first()->height() == field->height());
			auto* count = visualChild(group, QStringLiteral("valuesRowValue"));
			CHECK(count && valuesTree->width() - (xIn(count) + count->width()) < 12);
			bool done = false;
			CHECK(QMetaObject::invokeMethod(layout, "move", Q_RETURN_ARG(bool, done), Q_ARG(QString, QStringLiteral("type")),
			                                Q_ARG(int, 1)));
			CHECK(done && await([&] { return xIn(title("valuesTypeHeading")) < xIn(title("valuesValueHeading")) && lined(); }));
			CHECK(QMetaObject::invokeMethod(layout, "setShown", Q_RETURN_ARG(bool, done),
			                                Q_ARG(QString, QStringLiteral("type")), Q_ARG(bool, false)));
			CHECK(done && await([&] { return !title("valuesTypeHeading")->isVisible() && lined(); }));
			bool reset = false;
			CHECK(QMetaObject::invokeMethod(layout, "reset", Q_RETURN_ARG(bool, reset)));
			CHECK(reset && await([&] {
				return title("valuesTypeHeading")->isVisible() &&
				       xIn(title("valuesValueHeading")) < xIn(title("valuesTypeHeading")) && lined();
			}));
		}
		// NT-1, one key map: the Viewer's tree takes the Device tree's keys -
		// Home and End, Left folds then steps out, Right opens then steps in,
		// "-" and "*" fold and open everything under the row.
		{
			auto* valuesTree = qobject_cast<QQuickItem*>(child(root, "valuesTree"));
			CHECK(valuesTree);
			valuesTree->forceActiveFocus();
			auto* window = qobject_cast<QWindow*>(root);
			const auto press = [&](Qt::Key key) { QTest::keyClick(window, key); };
			const auto rows = [&] { return valuesTree->property("rows").toInt(); };
			const auto current = [&] { return valuesTree->property("currentRow").toInt(); };
			press(Qt::Key_Home);
			CHECK(await([&] { return current() == 0 && rows() == 2; }));
			press(Qt::Key_End);
			CHECK(await([&] { return current() == 1; }));
			press(Qt::Key_Left);
			CHECK(await([&] { return current() == 0 && rows() == 2; }));
			press(Qt::Key_Left);
			CHECK(await([&] { return rows() == 1; }));
			press(Qt::Key_Right);
			CHECK(await([&] { return rows() == 2 && current() == 0; }));
			press(Qt::Key_Right);
			CHECK(await([&] { return current() == 1; }));
			press(Qt::Key_Home);
			press(Qt::Key_Minus);
			CHECK(await([&] { return rows() == 1; }));
			press(Qt::Key_Asterisk);
			CHECK(await([&] { return rows() == 2; }));
			// Find: the group is the one match, and Escape clears it.
			auto* field = qobject_cast<QQuickItem*>(child(root, "valuesFind"));
			auto* matches = child(root, "valuesMatches");
			CHECK(field && matches);
			field->forceActiveFocus();
			field->setProperty("text", QStringLiteral("test"));
			CHECK(await([&] { return matches->property("text").toString() == QStringLiteral("1 match"); }));
			press(Qt::Key_Escape);
			CHECK(await([&] { return field->property("text").toString().isEmpty() && matches->property("text").toString().isEmpty(); }));
		}
		// The JSON tree takes the same keys. Its rows are made when a branch is
		// opened: "*" opens the array inside the object all the same, and "-"
		// folds it with the object.
		{
			const auto jsonPath = folder.filePath(QStringLiteral("dv1/settings.json"));
			CHECK(save(jsonPath, R"({"zeta": 1, "alpha": {"b": [1, 2.50, "x"], "a": null}, "flag": true})"));
			open.open(jsonPath, QStringLiteral("/cfg/settings.json"));
			auto* shownJson = open.contentFor(jsonPath);
			CHECK(shownJson && shownJson->decoded());
			viewer->setProperty("content", QVariant::fromValue<QObject*>(shownJson));
			QQuickItem* tree = nullptr;
			CHECK(await([&] { return (tree = qobject_cast<QQuickItem*>(child(root, "jsonTree"))) != nullptr; }));
			const auto rows = [&] { return tree->property("rows").toInt(); };
			const auto current = [&] { return tree->property("currentRow").toInt(); };
			CHECK(await([&] { return rows() == 3; }));
			tree->forceActiveFocus();
			auto* window = qobject_cast<QWindow*>(root);
			const auto press = [&](Qt::Key key, Qt::KeyboardModifiers with = Qt::NoModifier) {
				QTest::keyClick(window, key, with);
			};
			press(Qt::Key_Home);
			press(Qt::Key_Down);
			CHECK(await([&] { return current() == 1; }));
			press(Qt::Key_Asterisk);
			CHECK(await([&] { return rows() == 8 && current() == 1; }));
			// Its cells stand midway up their rows, and the values under their
			// title, with Type given way in this width too.
			auto* heading = qobject_cast<QQuickItem*>(child(root, "jsonValueHeading"));
			CHECK(heading);
			CHECK(await([&] {
				auto* value = visualChild(tree, QStringLiteral("valuesRowValue"));
				const auto xIn = [tree](QQuickItem* item) { return item->mapToItem(tree, QPointF{}).x(); };
				return midway(tree, "valuesRow", {"valuesRowValue"}) >= 8 && value &&
				       std::abs(xIn(value->parentItem()) - xIn(heading)) <= 1; // A layout rounds to whole pixels.
			}));
			press(Qt::Key_Minus);
			CHECK(await([&] { return rows() == 3; }));
			press(Qt::Key_Right);
			CHECK(await([&] { return rows() == 5 && current() == 1; }));
			press(Qt::Key_Right);
			CHECK(await([&] { return current() == 2; }));
			press(Qt::Key_Left);
			CHECK(await([&] { return current() == 1 && rows() == 5; }));
			press(Qt::Key_Return);
			CHECK(await([&] { return rows() == 3; }));
			press(Qt::Key_End);
			CHECK(await([&] { return current() == 2; }));
			press(Qt::Key_C, Qt::ControlModifier);
			CHECK(QGuiApplication::clipboard()->text() == QStringLiteral("true"));
			press(Qt::Key_C, Qt::AltModifier | Qt::ShiftModifier);
			CHECK(QGuiApplication::clipboard()->text() == QStringLiteral("flag"));
			// Find, as the three decoded views share it: the matches counted,
			// the tree narrowed to them, and Escape clears it again.
			auto* field = qobject_cast<QQuickItem*>(child(root, "jsonFind"));
			auto* matches = child(root, "jsonMatches");
			CHECK(field && matches);
			field->forceActiveFocus();
			field->setProperty("text", QStringLiteral("flag"));
			CHECK(await([&] { return matches->property("text").toString() == QStringLiteral("1 match") && rows() == 1; }));
			press(Qt::Key_Escape);
			CHECK(await([&] {
				return field->property("text").toString().isEmpty() && matches->property("text").toString().isEmpty() &&
				       rows() == 3;
			}));

			// Find with matches under every group opens every group, not the
			// first only: three groups folded, each holding "x".
			const auto groupsPath = folder.filePath(QStringLiteral("dv1/groups.json"));
			CHECK(save(groupsPath, R"({"g1": {"x": 1, "y": 2}, "g2": {"x": 3, "y": 4}, "g3": {"x": 5, "y": 6}})"));
			open.open(groupsPath, QStringLiteral("/cfg/groups.json"));
			auto* groups = open.contentFor(groupsPath);
			CHECK(groups && groups->decoded());
			viewer->setProperty("content", QVariant::fromValue<QObject*>(groups));
			const auto shown = [&](const char* name) -> QQuickItem* {
				for (auto* item : root->findChildren<QQuickItem*>(QString::fromLatin1(name)))
					if (item->isVisible())
						return item;
				return nullptr;
			};
			CHECK(await([&] {
				tree = shown("jsonTree");
				return tree && rows() == 3;
			}));
			field = shown("jsonFind");
			matches = shown("jsonMatches");
			CHECK(field && matches);
			field->forceActiveFocus();
			field->setProperty("text", QStringLiteral("x"));
			if (const auto shots = qEnvironmentVariable("TELEMETRY_UX_SHOTS"); !shots.isEmpty()) {
				QTest::qWait(1500);
				const auto grab = tree->grabToImage();
				CHECK(grab && await([&] { return !grab->image().isNull(); }));
				CHECK(grab->saveToFile(QDir(shots).filePath(QStringLiteral("find-across-groups.png"))));
			}
			CHECK(await([&] { return matches->property("text").toString() == QStringLiteral("3 matches") && rows() == 6; }));
			press(Qt::Key_Escape);
			CHECK(await([&] { return rows() == 3; }));
		}

		viewer->setProperty("content", QVariant::fromValue<QObject*>(&viewerContent));
		viewer->setProperty("mode", modeBefore);
		CHECK(await([&] { return !delegateWhere(root, "valuesRow", "name", QStringLiteral("test")); }));
	}

	descriptorColumns(root, folder.path());

	// Disconnected: back to the words.
	session.disconnect();
	CHECK(await([&] {
		return child(root, "deviceFilesNotConnected")->property("visible").toBool();
	}));
	CHECK(warnings.isEmpty());
	std::printf("Device files panel: %u checks, warnings=0\n", checks);
	return 0;
}
