// Real local TCP, installed providers and the shipped QML editors. MIT.
#include <Telemetry/UX/QtConnectionBinding.hpp>
#include <Telemetry/UX/EndpointPreviews.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include "TcpDemoServer.hpp"
#include <QtCore/QRegularExpression>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QPersistentModelIndex>
#include <QtCore/QPointer>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <functional>

namespace ux = telemetry::ux;
namespace host = telemetry::integration::qt;
namespace {
unsigned checks = 0, warnings = 0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
    std::fprintf(stderr, "Endpoint preview UI check %u line %d: %s\n", checks, __LINE__, #__VA_ARGS__); \
    std::abort(); } } while (false)

bool await(const std::function<bool()>& ready, int limit = 10000) {
	QElapsedTimer timer; timer.start();
	do {
		QCoreApplication::processEvents();
		if (ready()) return true;
		QTest::qWait(1);
	} while (timer.elapsed() < limit);
	return ready();
}
void settle(int milliseconds = 80) { QTest::qWait(milliseconds); }

QQuickItem* visual(QQuickItem* root, const QString& objectName,
                   const QString& property = {}, const QString& expected = {}, bool shown = true) {
	if ((!shown || root->isVisible()) && root->objectName() == objectName &&
	    (property.isEmpty() || root->property(property.toUtf8()).toString() == expected)) return root;
	for (auto* child : root->childItems())
		if (auto* found = visual(child, objectName, property, expected, shown)) return found;
	return nullptr;
}
QQuickItem* control(QQuickItem* root, const char* name,
                    const char* property = nullptr, const QString& expected = {}) {
	const QPointer<QQuickItem> alive(root);
	QQuickItem* found = nullptr;
	const bool available = await([&] {
		if (!alive) return false;
		found = visual(alive, QString::fromLatin1(name), property ? QString::fromLatin1(property) : QString{}, expected);
		return found && found->width() > 0 && found->height() > 0;
	});
	if (!available) std::fprintf(stderr, "Missing visible control %s (%s=%s) under %s\n", name,
	    property ? property : "", qPrintable(expected), alive ? qPrintable(alive->objectName()) : "destroyed delegate");
	CHECK(available);
	return found;
}
void click(QQuickWindow& window, QQuickItem* item) {
	CHECK(item);
	QList<QQuickItem*> ancestors;
	for (auto* p = item; p; p = p->parentItem()) ancestors.prepend(p);
	for (auto* p : ancestors) p->ensurePolished();
	auto visible = item->mapRectToScene(item->boundingRect());
	for (auto* p = item->parentItem(); p; p = p->parentItem())
		if (p->clip()) visible = visible.intersected(p->mapRectToScene(p->boundingRect()));
	visible = visible.intersected(QRectF(QPointF{}, window.size()));
	CHECK(!visible.isEmpty());
	const auto point = visible.center().toPoint();
	CHECK(item->isVisible() && item->isEnabled());
	CHECK(point.x() >= 0 && point.x() < window.width());
	CHECK(point.y() >= 0 && point.y() < window.height());
	QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
	settle();
}
void type(QQuickWindow& window, QQuickItem* field, const QString& text) {
	click(window, field);
	QTest::keyClick(&window, Qt::Key_A, Qt::ControlModifier);
	QTest::keyClick(&window, Qt::Key_Backspace);
	for (const auto letter : text.toLatin1()) QTest::keyClick(&window, letter);
	settle();
}
QModelIndex endpoint(QAbstractItemModel* model, const QString& name, const QModelIndex& parent = {}) {
	for (int row = 0; row < model->rowCount(parent); ++row) {
		const auto index = model->index(row, 0, parent);
		if (model->data(index, ux::EndpointModel::IsEndpointRole).toBool() &&
		    model->data(index, ux::EndpointModel::NameRole).toString() == name) return index;
		if (auto found = endpoint(model, name, index); found.isValid()) return found;
	}
	return {};
}
QModelIndex member(QAbstractItemModel* model, const QString& name) {
	const auto root = model->index(0, 0);
	if (model->canFetchMore(root)) model->fetchMore(root);
	for (int row = 0; row < model->rowCount(root); ++row) {
		const auto index = model->index(row, 0, root);
		if (model->data(index, ux::ValueModel::NameRole).toString() == name) return index;
	}
	return {};
}
QString value(ux::DynamicConfiguratorProvider& provider, const char* name, int role = ux::ValueModel::EditorTextRole) {
	const auto index = member(provider.values(), QString::fromLatin1(name)); CHECK(index.isValid());
	return provider.values()->data(index, role).toString();
}
void geometry(QQuickWindow& window, QQuickItem* item, int minimumHeight = 1) {
	CHECK(item && item->isVisible());
	CHECK(std::isfinite(item->width()) && item->width() > 0);
	CHECK(std::isfinite(item->height()) && item->height() >= minimumHeight);
	const auto area = item->mapRectToScene(item->boundingRect());
	CHECK(area.left() >= -1 && area.right() <= window.width() + 1);
	CHECK(area.top() >= -1 && area.bottom() <= window.height() + 1);
}

class Window {
public:
	QQmlApplicationEngine engine;
	QQuickWindow* window = nullptr;
	QQuickItem *treePanel = nullptr, *details = nullptr;
	QString screenshots;
	explicit Window(ux::DynamicConfiguratorProvider& provider, QString captures)
	    : screenshots(std::move(captures)) {
		engine.rootContext()->setContextProperty(QStringLiteral("previewProvider"), &provider);
		engine.loadData(R"QML(
import QtQuick
import QtQuick.Controls
import Telemetry.UX
ApplicationWindow {
    id: hostWindow
    width: 880; height: 820; visible: true
    title: "Telemetry endpoint preview acceptance"
    property string page: "tree"
    EndpointTreePanel {
        id: navigation; objectName: "previewNavigation"
        anchors.fill: parent; visible: hostWindow.page === "tree"
        provider: previewProvider; previewValues: false
    }
    EndpointPanel {
        objectName: "previewDetails"
        anchors.fill: parent; visible: hostWindow.page === "details"
        provider: previewProvider
    }
}
)QML", QUrl(QStringLiteral("qrc:/endpoint-preview-ui.qml")));
		CHECK(engine.rootObjects().size() == 1);
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		CHECK(window && QTest::qWaitForWindowExposed(window));
		treePanel = control(window->contentItem(), "previewNavigation");
		details = visual(window->contentItem(), QStringLiteral("previewDetails"), {}, {}, false);
		CHECK(details);
	}
	void page(const char* name, int width = 880, int height = 820) {
		CHECK(window->setProperty("page", QString::fromLatin1(name)));
		window->resize(width, height); settle();
		CHECK((QString::fromLatin1(name) == "tree") == treePanel->isVisible());
		CHECK((QString::fromLatin1(name) == "details") == details->isVisible());
	}
	void capture(const char* name) {
		if (screenshots.isEmpty()) return;
		CHECK(QDir().mkpath(screenshots));
		settle(120);
		const auto image = window->grabWindow(); CHECK(!image.isNull());
		const auto path = QDir(screenshots).filePath(QString::fromLatin1(name) + QStringLiteral(".png"));
		CHECK(image.save(path));
		std::printf("Endpoint preview capture: %s\n", qPrintable(path));
	}
	QQuickItem* valueRow(const char* name) {
		// Selection/reset queues the view's forceLayout; old delegates with the
		// same member names can remain visible until that turn has completed.
		// Real input arrives after that turn too. Never retain those old rows.
		settle();
		auto* tree = control(details, "valueTree");
		auto* row = control(details, "valueRow", "name", QString::fromLatin1(name));
		const auto animate = tree->property("animate").toBool();
		CHECK(tree->setProperty("animate", false));
		// Service requests deliberately have a bounded viewport. A materialized
		// row can still be clipped below it; reveal it as a user would before
		// hitting its input, then reacquire any delegate reused by scrolling.
		QQmlExpression reveal(qmlContext(tree), tree,
		    QStringLiteral("forceLayout(); positionViewAtRow(%1, TableView.AlignVCenter)")
		        .arg(row->property("row").toInt()));
		reveal.evaluate();
		CHECK(!reveal.hasError());
		const bool exposed = await([&] {
			row = visual(tree, QStringLiteral("valueRow"), QStringLiteral("name"), QString::fromLatin1(name));
			if (!row) return false;
			const auto area = row->mapRectToItem(tree, row->boundingRect());
			return area.top() >= -.75 && area.bottom() <= tree->height() + .75;
		}); // positionViewAtRow animates by default: wait for actual geometry.
		if (!exposed) {
			const auto area = row ? row->mapRectToItem(tree, row->boundingRect()) : QRectF{};
			std::fprintf(stderr, "Endpoint reveal failed: name=%s row=%d rowRect=%.1f,%.1f %.1fx%.1f viewport=%.1fx%.1f contentHeight=%.1f contentY=%.1f atEnd=%d moving=%d\n",
			    name, row ? row->property("row").toInt() : -1, area.x(), area.y(), area.width(), area.height(),
			    tree->width(), tree->height(), tree->property("contentHeight").toDouble(),
			    tree->property("contentY").toDouble(), tree->property("atYEnd").toBool(), tree->property("moving").toBool());
		}
		CHECK(exposed);
		CHECK(tree->setProperty("animate", animate));
		return row;
	}
	// A cell is a value until it is opened (BA-4): a click on a choice's value
	// opens its list at once.
	void choose(const char* name, int index, const char* expectedLabel) {
		auto* tree = control(details, "valueTree");
		const auto viewport = tree->mapRectToScene(tree->boundingRect());
		const auto beforeClick = window->grabWindow();
		click(*window, control(valueRow(name), "valueText"));
		const QPointer<QQuickItem> choice = control(valueRow(name), "valueChoice");
		const auto choiceRect = choice->mapRectToScene(choice->boundingRect());
		const QPointer<QObject> popup = choice ? choice->property("popup").value<QObject*>() : nullptr;
		const bool opened = popup && await([&] { return popup && popup->property("visible").toBool(); });
		if (!opened) {
			std::fprintf(stderr, "Endpoint choice failed to open: name=%s expected=%s alive=%d choiceRect=%.1f,%.1f %.1fx%.1f viewport=%.1f,%.1f %.1fx%.1f contentY=%.1f focus=%s\n",
			    name, expectedLabel, bool(choice), choiceRect.x(), choiceRect.y(), choiceRect.width(), choiceRect.height(),
			    viewport.x(), viewport.y(), viewport.width(), viewport.height(), tree->property("contentY").toDouble(),
			    window->activeFocusItem() ? qPrintable(window->activeFocusItem()->objectName()) : "(none)");
			if (!screenshots.isEmpty()) {
				beforeClick.save(QDir(screenshots).filePath(QStringLiteral("choice-before-failure.png")));
				window->grabWindow().save(QDir(screenshots).filePath(QStringLiteral("choice-after-failure.png")));
			}
		}
		CHECK(opened);
		QTest::keyClick(window, Qt::Key_Home);
		for (int n = 0; n < index; ++n) QTest::keyClick(window, Qt::Key_Down);
		QTest::keyClick(window, Qt::Key_Return); settle();
		CHECK(await([&] { return choice && choice->property("currentText").toString() == QString::fromLatin1(expectedLabel); }));
	}
	// Opens the cell and types, leaving it open: the text is in the draft live.
	void enter(const char* name, const char* text) {
		auto* row = valueRow(name);
		// A cell left open by the last entry takes the text as it is.
		if (!visual(row, QStringLiteral("scalarEditor")))
			click(*window, control(row, "valueText"));
		auto* editor = control(row, "scalarEditor");
		CHECK(await([&] { return editor->hasActiveFocus(); }));
		QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
		QTest::keyClick(window, Qt::Key_Backspace);
		for (const auto letter : QString::fromLatin1(text).toLatin1()) QTest::keyClick(window, letter);
		settle();
	}
};

void editorBounds(Window& ui) {
	// A narrow tree-table preserves real columns. Reveal its Value column;
	// shortening the input to fit would hide exact integer/enum codes instead.
	auto* tree = control(ui.details, "valueTree");
	CHECK(tree->setProperty("contentX", std::max(0.0,
	    tree->property("contentWidth").toDouble() - tree->width())));
	settle();
	for (const auto& name : {"Gain", "Counter", "Offset", "Enabled", "OperatingMode"}) {
		auto* row = ui.valueRow(name);
		// A cell shows its value, or its editor while it is open.
		auto* input = visual(row, QStringLiteral("valueText"));
		if (!input) input = visual(row, QStringLiteral("scalarEditor"));
		if (!input) input = visual(row, QStringLiteral("valueChoice"));
		CHECK(input && input->width() > 0 && input->height() > 0);
		const auto area = input->mapRectToItem(row, input->boundingRect());
		CHECK(area.top() >= -1 && area.bottom() <= row->height() + 1);
		CHECK(area.left() >= -1 && area.right() <= row->width() + 1);
		geometry(*ui.window, input);
	}
	// Open, the editor takes the cell's place, one row tall.
	ui.enter("Counter", "7");
	auto* row = ui.valueRow("Counter");
	auto* editor = control(row, "scalarEditor");
	const auto area = editor->mapRectToItem(row, editor->boundingRect());
	CHECK(area.top() >= -1 && area.bottom() <= row->height() + 1);
	CHECK(area.left() >= -1 && area.right() <= row->width() + 1);
	geometry(*ui.window, editor);
	QTest::keyClick(ui.window, Qt::Key_Escape); settle();
}

void metadataBeforeRead(Window& ui, ux::DynamicConfiguratorProvider& provider,
                        inspector_qml::TcpDemoServer& peer) {
	CHECK(peer.fieldReads() == 0 && peer.nativeCommands() == 0 && peer.nativeServices() == 0);
	CHECK(!ui.treePanel->property("previewValues").toBool());
	// A picked Field is read once by itself, with changes off too: a read
	// changes nothing.
	provider.setAllowMutations(false);
	click(*ui.window, control(ui.treePanel, "endpointRow", "name", QStringLiteral("Config")));
	CHECK(provider.selection().endsWith(QStringLiteral("Config")));
	CHECK(await([&] { return !provider.busy() && !provider.values()->property("shape").toBool(); }));
	settle();
	CHECK(peer.fieldReads() == 1 && provider.values()->rowCount() == 1);
	// The struct by its name (descriptor v3.1): inspector_qml::demo::Config.
	CHECK(provider.selectionInfo().value(QStringLiteral("typeText")).toString() == QStringLiteral("demo::Config"));
	CHECK(provider.selectionInfo().value(QStringLiteral("wireBytes")).toUInt() > 8);
	CHECK(provider.selectionInfo().value(QStringLiteral("readable")).toBool());
	ui.page("details", 320, 820);
	// One table before and after the read: the value table, its structure.
	auto* tree = control(ui.details, "valueTree");
	// The Field's own row is the table's root, open, with its members under it (spec A).
	CHECK(await([&] { return visual(tree, QStringLiteral("valueRow"), QStringLiteral("cellName"), QStringLiteral("Gain")); }));
	CHECK(visual(tree, QStringLiteral("valueRow"), QStringLiteral("cellName"), QStringLiteral("Config")));
	CHECK(control(tree, "valueRow", "cellName", QStringLiteral("Gain"))->property("cellType").toString() == "f32");
	const auto root = provider.definitions()->index(0, 0, provider.definitionRootIndex());
	CHECK(root.isValid());
	if (provider.definitions()->canFetchMore(root)) provider.definitions()->fetchMore(root);
	CHECK(provider.definitions()->rowCount(root) >= 8);
	for (int n = 0; n < provider.definitions()->rowCount(root); ++n) {
		const auto child = provider.definitions()->index(n, 0, root);
		CHECK(child.isValid());
		CHECK(!provider.definitions()->data(child, ux::EndpointModel::NameRole).toString().isEmpty());
		CHECK(!provider.definitions()->data(child, ux::EndpointModel::TypeTextRole).toString().isEmpty());
		CHECK(!provider.definitions()->data(child, ux::EndpointModel::IsEndpointRole).toBool());
	}
	// The table is as tall as its rows (Details layout §2), not the pane.
	geometry(*ui.window, tree, tree->property("rows").toInt() * 20);
	geometry(*ui.window, control(ui.details, "endpointSelectionInfo"));
	geometry(*ui.window, control(ui.details, "endpointStatusLine"));
	CHECK(control(ui.details, "endpointStatusLine")->property("text").toString().startsWith(QStringLiteral("Read ")));
	for (const auto& name : {"Gain", "Counter"}) {
		auto* row = control(tree, "valueRow", "cellName", QString::fromLatin1(name));
		std::printf("Metadata geometry %s width=%.1f height=%.1f implicit=%.1f\n", name,
		    row->width(), row->height(), row->implicitHeight());
	}
	CHECK(peer.fieldReads() == 1 && provider.values()->rowCount() == 1);
	ui.capture("details-unread-320");
	ui.page("details", 480, 820); geometry(*ui.window, tree, tree->property("rows").toInt() * 20); ui.capture("details-unread-480");
	provider.setAllowMutations(true);
}

void previewVisibility(Window& ui, ux::DynamicConfiguratorProvider& provider,
                       host::ConnectionSession& session, inspector_qml::TcpDemoServer& peer) {
	ui.page("tree", 480, 820);
	// Values: off | Every 1 s | Every 2 s | Every 5 s | Read now (PV-2c).
	auto* values = control(ui.treePanel, "endpointPreviewValues");
	CHECK(values->property("text").toString() == QStringLiteral("Values: off"));
	click(*ui.window, values);
	// The menu is in the window's overlay, beside its content.
	auto* every = ui.window->findChild<QQuickItem*>(QStringLiteral("endpointPreviewEvery5000"));
	auto* readNow = ui.window->findChild<QQuickItem*>(QStringLiteral("endpointPreviewReadNow"));
	CHECK(every && readNow && !readNow->isEnabled());
	click(*ui.window, every);
	CHECK(ui.treePanel->property("previewValues").toBool() && ui.treePanel->property("previewInterval").toInt() == 5000 &&
	      provider.previewIntervalMs() == 5000 && values->property("text").toString() == QStringLiteral("Values: every 5 s"));
	CHECK(ui.treePanel->setProperty("previewValues", false));
	CHECK(values->property("text").toString() == QStringLiteral("Values: off"));
	CHECK(ui.treePanel->setProperty("previewInterval", 2000));
	CHECK(ui.treePanel->setProperty("previewValues", true) && provider.previewIntervalMs() == 2000);
	// The normal writable fixture contains only one aggregate Field. Folded,
	// it is read once for its one-line summary, as values.bin shows it.
	auto* config = control(ui.treePanel, "endpointRow", "name", QStringLiteral("Config"));
	CHECK(config->property("previewAggregate").toBool());
	CHECK(await([&] { return peer.fieldReads() == 1 && !session.busy(); }));
	CHECK(await([&] {
		auto* folded = control(ui.treePanel, "endpointRow", "name", QStringLiteral("Config"));
		return folded->property("shownValue").toString().startsWith(QLatin1Char('{'));
	}));
	auto* tree = control(ui.treePanel, "endpointTree");
	CHECK(QMetaObject::invokeMethod(tree, "expand", Q_ARG(int, config->property("row").toInt())));
	// Open, its members carry the values from that same read.
	const bool firstPreview = await([&] { return peer.fieldReads() >= 1 && !session.busy(); });
	if (!firstPreview) {
		auto* currentConfig = control(ui.treePanel, "endpointRow", "name", QStringLiteral("Config"));
		std::fprintf(stderr, "Preview demand: reads=%llu busy=%d active=%d supported=%d rows=%d..%d config row=%d expanded=%d eligible=%d state=%s\n",
		    static_cast<unsigned long long>(peer.fieldReads()), session.busy(), ui.treePanel->property("previewDemandActive").toBool(),
		    provider.previewsSupported(), tree->property("topRow").toInt(), tree->property("bottomRow").toInt(),
		    currentConfig->property("row").toInt(), currentConfig->property("expanded").toBool(), currentConfig->property("previewEligible").toBool(),
		    qPrintable(currentConfig->property("previewState").toString()));
	}
	CHECK(firstPreview);
	CHECK(await([&] {
		auto* counter = visual(tree, QStringLiteral("endpointRow"), QStringLiteral("name"), QStringLiteral("Counter"));
		return counter && counter->property("previewValue").toString() == "18446744073709551615";
	}));
	for (const auto& name : {"Gain", "Counter", "Offset", "Enabled", "OperatingMode"}) {
		auto* row = control(tree, "endpointRow", "name", QString::fromLatin1(name));
		CHECK(!row->property("typeText").toString().isEmpty());
		CHECK(row->property("previewChild").toBool());
		CHECK(row->property("previewState").toString() == "Current");
		CHECK(row->property("stateText").toString().isEmpty());
		CHECK(!row->property("previewValue").toString().isEmpty());
        CHECK(std::abs(row->height() - row->implicitHeight()) < 0.5);
        CHECK(row->height() > 0 && row->width() >= tree->width());
	}
	// Previews never publish a Details snapshot: what it shows is still its own read.
	CHECK(provider.detailsStatus().value(QStringLiteral("text")).toString().startsWith(QStringLiteral("Read ")));
	ui.capture("tree-preview-480");
	ui.page("tree", 320, 820);
	ui.capture("tree-preview-320");
    for (const int width : {320,600,900}) {
        ui.page("tree", width, 820);
        settle();
        auto* header = control(ui.treePanel, "endpointColumnHeaders");
        geometry(*ui.window, header);
        auto* configRow = control(tree, "endpointRow", "name", QStringLiteral("Config"));
        auto* counterRow = control(tree, "endpointRow", "name", QStringLiteral("Counter"));
        CHECK(configRow->property("accessMark").toString() == QStringLiteral("rw"));
        // A value inside a Field shows the Field's access (the owner, 20 November 2026).
        CHECK(counterRow->property("accessMark").toString() == QStringLiteral("rw"));
        CHECK(std::abs(counterRow->height() - configRow->height()) < 0.5);
        // Each shown column: the Field's cell, its member's cell and the
        // title start at one x. Access gives way first when names run short.
        const std::pair<const char*, const char*> columns[] = {
            {"endpointRowValue", "endpointColumnHeader_1"}, {"endpointRowType", "endpointColumnHeader_2"},
            {"endpointRowAccess", "endpointColumnHeader_3"}};
        for (const auto& [cell, title] : columns) {
            auto* titleItem = visual(header, QString::fromLatin1(title), {}, {}, false);
            CHECK(titleItem);
            if (!titleItem || !titleItem->isVisible())
                continue;
            auto* childCell = control(counterRow, cell);
            CHECK(std::abs(titleItem->mapToScene({0,0}).x() - childCell->mapToScene({0,0}).x()) < 0.5);
            CHECK(childCell->width() > 0 && childCell->height() <= counterRow->height());
            if (std::strcmp(cell, "endpointRowValue") != 0) {
                auto* parentCell = control(configRow, cell);
                CHECK(std::abs(parentCell->mapToScene({0,0}).x() - childCell->mapToScene({0,0}).x()) < 0.5);
            }
        }
        CHECK(control(header, "endpointColumnHeader_0") && control(header, "endpointColumnHeader_1"));
        if (width == 900)
            CHECK(control(header, "endpointColumnHeader_2") && control(header, "endpointColumnHeader_3"));
        // Never sideways: every column fits the tree's width.
        CHECK(tree->property("contentWidth").toDouble() <= tree->width() + 0.5);
        CHECK(!visual(tree, QStringLiteral("endpointHorizontalScroll"), {}, {}, false));
        CHECK(!visual(ui.treePanel, QStringLiteral("endpointColumnResize_1"), {}, {}, false));
        const auto capture = QStringLiteral("tree-table-%1").arg(width).toLatin1();
        ui.capture(capture.constData());
    }
    // Previews off: no Value column, its title gone, the names take the room,
    // and laying the table out reads nothing.
    CHECK(ui.treePanel->setProperty("previewValues", false));
    CHECK(await([&] { return !session.busy(); }));
    const auto beforeLayoutReads = peer.fieldReads();
    for (const int width : {320, 600}) {
        ui.page("tree", width, 820);
        settle();
        auto* header = control(ui.treePanel, "endpointColumnHeaders");
        auto* valueTitle = visual(header, QStringLiteral("endpointColumnHeader_1"), {}, {}, false);
        CHECK(valueTitle && !valueTitle->isVisible());
        auto* counterRow = control(tree, "endpointRow", "name", QStringLiteral("Counter"));
        auto* value = visual(counterRow, QStringLiteral("endpointRowValue"), {}, {}, false);
        CHECK(value && !value->isVisible());
        auto* name = control(counterRow, "endpointRowName");
        CHECK(name->width() >= counterRow->height() * 2);
        const auto capture = QStringLiteral("tree-metadata-only-%1").arg(width).toLatin1();
        ui.capture(capture.constData());
    }
    CHECK(peer.fieldReads() == beforeLayoutReads);
    CHECK(ui.treePanel->setProperty("previewValues", true));
	ui.page("details", 480, 820);
	CHECK(await([&] { return !session.busy(); }));
	const auto hiddenReads = peer.fieldReads(); settle(5600);
	CHECK(peer.fieldReads() == hiddenReads); // hidden panes have no lease, including TTL expiry.
	ui.page("tree", 480, 820);
	CHECK(await([&] { return peer.fieldReads() > hiddenReads && !session.busy(); }));
	// Find filters the tree in place: the matches stay in view, so their
	// values keep being read; cleared, the whole tree's rows in view are.
	auto* search = control(ui.treePanel, "endpointSearch");
	type(*ui.window, search, QStringLiteral("Config"));
	CHECK(await([&] { return ui.treePanel->property("findText").toString() == QStringLiteral("Config") && !session.busy(); }));
	const auto searchedReads = peer.fieldReads();
	CHECK(await([&] { return peer.fieldReads() > searchedReads && !session.busy(); }));
	const auto foundReads = peer.fieldReads();
	click(*ui.window, search);
	QTest::keyClick(ui.window, Qt::Key_A, Qt::ControlModifier);
	QTest::keyClick(ui.window, Qt::Key_Backspace);
	CHECK(await([&] { return ui.treePanel->property("findText").toString().isEmpty(); }));
	CHECK(await([&] { return peer.fieldReads() > foundReads && !session.busy(); }));
	CHECK(ui.treePanel->setProperty("previewValues", false));
	ui.page("details", 880, 820);
}

void editorsAndActualCalls(Window& ui, ux::DynamicConfiguratorProvider& provider,
                           host::ConnectionSession& session, inspector_qml::TcpDemoServer& peer) {
	// With changes allowed, picking a Field reads it once, so its cells can be
	// edited at once (BA-4); the same Field again reads nothing more.
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("Execute"))));
	settle();
	CHECK(await([&] { return !session.busy() && !provider.busy(); }));
	const auto readsBefore = peer.fieldReads();
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("Config"))));
	CHECK(await([&] { return peer.fieldReads() == readsBefore + 1 && !provider.busy() && provider.values()->rowCount() == 1; }));
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("Config"))));
	settle(200);
	CHECK(peer.fieldReads() == readsBefore + 1);
	// A slow device: while the read is in flight the button says "Reading…"
	// and takes no second press, and the status line says it too; then the
	// time and how long it took (the action's result seen).
	peer.setReplyDelay(300);
	auto* readButton = control(ui.details, "refreshButton");
	click(*ui.window, readButton);
	CHECK(provider.busy() && readButton->property("text").toString() == QStringLiteral("Reading\u2026") &&
	      !readButton->isEnabled());
	CHECK(control(ui.details, "endpointStatusLine")->property("text").toString() == QStringLiteral("Reading\u2026"));
	CHECK(await([&] { return !provider.busy() && provider.values()->rowCount() == 1; }));
	peer.setReplyDelay(0);
	CHECK(readButton->property("text").toString() == QStringLiteral("Read") && readButton->isEnabled());
	{
		static const QRegularExpression took(QStringLiteral("^Read \\d\\d:\\d\\d:\\d\\d \u00b7 took (\\d+) ms$"));
		const auto words = took.match(control(ui.details, "endpointStatusLine")->property("text").toString());
		CHECK(words.hasMatch() && words.captured(1).toInt() >= 250);
	}
	// No Edit button: the cells are the editor, and the draft opens with the
	// first change (BA-4).
	CHECK(!visual(ui.details, QStringLiteral("editButton")) && !provider.editing());
	ui.choose("Enabled", 0, "false (0)");
	CHECK(value(provider, "Enabled") == "false");
	ui.enter("Gain", "0.25");
	CHECK(provider.editing());
	ui.enter("Gain", "0.1");
	CHECK(control(ui.valueRow("Gain"), "scalarEditor")->property("text").toString() == "0.1");
	// 0.1 is what the type holds as it reads: nothing to say under it (NU-1).
	CHECK(value(provider, "Gain") == QStringLiteral("0.1"));
	auto* plain = visual(ui.valueRow("Gain"), QStringLiteral("valueCaption"));
	CHECK(!plain || !plain->isVisible() || !plain->property("text").toString().contains(QStringLiteral("Encoded")));
	ui.enter("Gain", "0.123456789");
	CHECK(control(ui.valueRow("Gain"), "scalarEditor")->property("text").toString() == "0.123456789");
	const auto canonicalGain = value(provider, "Gain");
	CHECK(canonicalGain == QStringLiteral("0.12345679"));
	auto* caption = control(ui.valueRow("Gain"), "valueCaption");
	CHECK(caption->property("text").toString().startsWith(QStringLiteral("Encoded: 0.12345679")));
	CHECK(caption->property("text").toString().endsWith(QStringLiteral("(f32)")));
	const auto draftSelection = provider.selectedEndpointIndex();
	const auto readBefore = peer.fieldReads();
	ui.page("tree", 480, 820); CHECK(ui.treePanel->setProperty("previewValues", true));
	CHECK(await([&] { return peer.fieldReads() > readBefore && !session.busy(); }, 8000));
	CHECK(provider.editing() && provider.selectedEndpointIndex() == draftSelection);
	CHECK(value(provider, "Gain") == canonicalGain && value(provider, "Enabled") == "false");
	CHECK(ui.treePanel->setProperty("previewValues", false)); ui.page("details", 480, 820);
	ui.capture("details-edit-480");
	ui.page("details", 320, 820);
	editorBounds(ui);
	ui.enter("Gain", "0.123456789");
	geometry(*ui.window, control(ui.valueRow("Gain"), "valueCaption"));
	ui.capture("details-edit-320");
	ui.page("details", 880, 820);
	const auto writes = peer.nativeWrites();
	std::puts("Endpoint editor journey: Apply false + f32");
	click(*ui.window, control(ui.details, "applyButton"));
	CHECK(await([&] { return !provider.busy() && peer.nativeWrites() == writes + 1; }));
	CHECK(value(provider, "Enabled", ux::ValueModel::ValueRole) == "false");
	CHECK(!provider.editing());
	// The write's outcome, with its time, on the status line (family spec C).
	CHECK(await([&] {
		const auto line = control(ui.details, "endpointStatusLine")->property("text").toString();
		return line.startsWith(QStringLiteral("Applied ")) && line.endsWith(QStringLiteral("read back"));
	}));
	std::puts("Endpoint editor journey: Apply true");
	CHECK(!visual(ui.details, QStringLiteral("applyButton")));
	ui.choose("Enabled", 1, "true (1)"); CHECK(value(provider, "Enabled") == "true");
	CHECK(provider.editing());
	click(*ui.window, control(ui.details, "applyButton"));
	CHECK(await([&] { return !provider.busy() && peer.nativeWrites() == writes + 2; }));
	CHECK(value(provider, "Enabled", ux::ValueModel::ValueRole) == "true");
	std::puts("Endpoint editor journey: Command");
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("Execute"))));
	CHECK(provider.commandSelected());
	ui.choose("Enabled", 1, "true (1)"); CHECK(value(provider, "Enabled") == "true");
	const auto commands = peer.nativeCommands();
	click(*ui.window, control(ui.details, "executeButton"));
	CHECK(await([&] { return !provider.busy() && peer.nativeCommands() == commands + 1; }));
	CHECK(peer.executedCommands() == 1 && !provider.commandOutcome().isEmpty());
	// The outcome is on the status line, with its time (family spec C).
	CHECK(control(ui.details, "endpointStatusLine")->property("text").toString().startsWith(QStringLiteral("Executed ")));
	std::puts("Endpoint editor journey: Service");
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("Transform"))));
	CHECK(provider.serviceSelected());
	ui.enter("Gain", "0.1");
	ui.choose("Enabled", 0, "false (0)");
	// A request's enum starts at its first name (BA-4b, the SDK's one
	// builder): Idle (-7), never an unnamed zero. Choose it, then explicitly
	// enter another numeric code through the real ComboBox/manual-code control.
	CHECK(value(provider, "OperatingMode") == "-7");
	ui.choose("OperatingMode", 0, "Idle (-7)");
	CHECK(value(provider, "OperatingMode") == "-7");
	click(*ui.window, control(ui.valueRow("OperatingMode"), "valueText"));
	auto* enumChoice = control(ui.valueRow("OperatingMode"), "valueChoice");
	const QPointer<QObject> enumPopup = enumChoice->property("popup").value<QObject*>();
	CHECK(await([&] { return enumPopup && enumPopup->property("visible").toBool(); }));
	QTest::keyClick(ui.window, Qt::Key_End); QTest::keyClick(ui.window, Qt::Key_Return); settle();
	auto* code = control(ui.valueRow("OperatingMode"), "scalarEditor");
	CHECK(await([&] { return code->hasActiveFocus(); }));
	for (const auto letter : QByteArrayLiteral("-123")) QTest::keyClick(ui.window, letter);
	QTest::keyClick(ui.window, Qt::Key_Return); settle();
	CHECK(value(provider, "OperatingMode") == "-123");
	const auto services = peer.nativeServices();
	// Slow again: "Calling…" on the button and the status line while the call
	// is in flight, the request and the response's structure still in view.
	peer.setReplyDelay(300);
	auto* callButton = control(ui.details, "callServiceButton");
	click(*ui.window, callButton);
	CHECK(provider.busy() && callButton->property("text").toString() == QStringLiteral("Calling\u2026") &&
	      !callButton->isEnabled());
	CHECK(control(ui.details, "endpointStatusLine")->property("text").toString() == QStringLiteral("Calling\u2026"));
	CHECK(visual(ui.details, QStringLiteral("valueTree")) && visual(ui.details, QStringLiteral("responseTree")));
	CHECK(await([&] { return !provider.busy() && peer.nativeServices() == services + 1 && provider.responses()->rowCount() == 1; }));
	peer.setReplyDelay(0);
	CHECK(callButton->property("text").toString() == QStringLiteral("Call"));
	auto* requestTree = control(ui.details, "valueTree");
	auto* responseTree = control(ui.details, "responseTree");
	geometry(*ui.window, requestTree, requestTree->property("rows").toInt() * 20);
	geometry(*ui.window, responseTree, responseTree->property("rows").toInt() * 20);
	CHECK(await([&] { return visual(responseTree, QStringLiteral("responseRow"), QStringLiteral("name"), QStringLiteral("Enabled")); }));
	CHECK(control(responseTree, "responseRow", "name", QStringLiteral("Enabled"))->property("value").toString() == "false");
	CHECK(control(responseTree, "responseRow", "name", QStringLiteral("OperatingMode"))->property("value").toString() == "-123 (unknown)");
	CHECK(control(responseTree, "responseRow", "name", QStringLiteral("Gain"))->property("value").toString() == QStringLiteral("0.1"));
	CHECK(control(ui.details, "endpointStatusLine")->property("text").toString().startsWith(QStringLiteral("Called ")));
	CHECK(control(ui.details, "endpointStatusLine")->property("text").toString().endsWith(QStringLiteral(" ms")));
	ui.capture("service-request-response-880");
	// A Service the device does not take is refused, not failed, with the
	// reason from the one table.
	{
		const auto refusedWords = [](const QString& text) {
			static const QRegularExpression words(QStringLiteral(
			    "^Call refused \\d\\d:\\d\\d:\\d\\d \u00b7 the device does not take these request values$"));
			return words.match(text).hasMatch();
		};
		CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("Reject"))));
		settle();
		CHECK(provider.callService());
		CHECK(await([&] { return !provider.busy(); }));
		CHECK(refusedWords(provider.detailsStatus().value(QStringLiteral("text")).toString()));
	}
	CHECK(provider.selectEndpoint(endpoint(provider.endpoints(), QStringLiteral("Config"))));
	settle();
	CHECK(!visual(ui.details, QStringLiteral("responseTree")));
	CHECK(!control(ui.details, "endpointStatusLine")->property("text").toString().startsWith(QStringLiteral("Called ")));
	CHECK(!provider.serviceOutcome().isEmpty() && !provider.commandOutcome().isEmpty());
	const auto finalCommands = peer.nativeCommands(), finalServices = peer.nativeServices();
	session.disconnect(); settle(200);
	CHECK(peer.nativeCommands() == finalCommands && peer.nativeServices() == finalServices);
}

// The session runs only when it has work (SDK-2b): with previews on and no
// other traffic, nothing but the previews' own timer starts the next cycle.
// The value is read again an interval after it landed, and with the demand
// gone nothing more is read.
void previewRereadsAtItsInterval()
{
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession session;
	ux::QtConnectionBinding binding(&session);
	auto* provider = binding.createProvider();
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.port()));
	CHECK(await([&] { return session.ready() && provider->connected(); }));
	provider->setPreviewIntervalMs(ux::EndpointPreviews::intervalMinimumMs);
	QObject view;
	CHECK(provider->setPreviewDemand(&view, {QVariant::fromValue(endpoint(provider->endpoints(), "Config"))}));
	CHECK(await([&] { return peer.fieldReads() == 1 && !session.busy(); }, 3000));
	QElapsedTimer landed;
	landed.start();
	// Half way to the next cycle the session has had nothing to publish.
	QSignalSpy progressed(&session, &host::ConnectionSession::progressed);
	settle(500);
	const auto between = progressed.count();
	CHECK(await([&] { return peer.fieldReads() == 2; }, 3000));
	const auto again = landed.elapsed();
	CHECK(await([&] { return peer.fieldReads() == 3; }, 3000));
	const auto third = landed.elapsed();
	std::printf("Endpoint preview re-read over TCP after %lld ms, then %lld ms; %d progress between\n",
	            static_cast<long long>(again), static_cast<long long>(third - again), int(between));
	CHECK(again >= 900 && again < 1400 && third - again >= 900 && third - again < 1400 && between == 0);
	provider->clearPreviewDemand(&view);
	CHECK(await([&] { return !session.busy(); }));
	const auto reads = peer.fieldReads();
	settle(1500);
	CHECK(peer.fieldReads() == reads);
	session.disconnect();
}

void leasesWithoutQmlObservers()
{
	// Use the real public Session/binding factory so private cache attachment is
	// exercised honestly. No window/modelReset observer releases these leases.
	inspector_qml::TcpDemoServer peer;
	peer.setWritableDemo(true);
	CHECK(peer.listen());
	host::ConnectionSession session;
	ux::QtConnectionBinding binding(&session);
	auto* first = binding.createProvider();
	auto* second = binding.createProvider();
	CHECK(first && second);
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.port()));
	CHECK(await([&] { return session.ready() && first->connected() && second->connected(); }));
	const auto storage = session.storage(); CHECK(storage);
	auto* cache = session.findChild<ux::EndpointPreviews*>(); CHECK(cache);
	const auto fields = storage->schema.endpoints(telemetry::descriptor::Category::Field);
	CHECK(fields.size() == 1 && fields[0].id == 0);
	const auto* type = storage->schema.type(fields[0].typeId); CHECK(type);
	QList<quint32> reads;
	ux::EndpointPreviewSource::Completion completion;
	ux::EndpointPreviewSource source;
	source.backing = storage;
	source.current = [storage] { return storage->schema.valid(); };
	source.schema = [storage] { return storage->schema; };
	source.session = [storage] { return storage->inspector.session(); };
	source.busy = [&completion] { return bool(completion); };
	source.read = [&reads, &completion](quint32 id, auto done) {
		CHECK(id == 0);
		CHECK(!completion);
		reads.append(id);
		completion = std::move(done);
		return telemetry::client::Submission{telemetry::client::Status::Ok, {}};
	};
	// Replace only the test seam, retaining actual parsed Session storage.
	// Invalidation drops the cycle in hand; the next comes at its interval.
	cache->setSource(std::move(source));
	const auto issue = [&](int count) {
		CHECK(await([&] { cache->poll(); return reads.size() == count && cache->pending(); }));
	};
	const auto finish = [&] {
		CHECK(completion);
		*completion = ux::EndpointPreviewResult{telemetry::client::Status::Ok, true,
		    QByteArray(int(type->wireBytes), '\0'), {}};
		completion.reset(); cache->poll(); CHECK(!cache->pending());
	};
	const auto quiet = [&](int count) {
		settle(ux::EndpointPreviews::soonMs + 30); cache->poll();
		CHECK(reads.size() == count && !cache->pending());
	};
	QObject firstView, secondView;
	CHECK(first->setPreviewDemand(&firstView, {QVariant::fromValue(endpoint(first->endpoints(), "Config"))}));
	CHECK(second->setPreviewDemand(&secondView, {QVariant::fromValue(endpoint(second->endpoints(), "Config"))}));
	issue(1);
	first->setBinding(nullptr);
	CHECK(!first->connected() && second->connected() && cache->pending());
	finish(); // accepted work drains for the surviving view.
	cache->invalidateValues(); issue(2); finish();
	CHECK(reads.size() == 2); // retiring first did not erase second's lease.
	second->setBinding(nullptr);
	CHECK(!second->connected());
	cache->invalidateValues(); quiet(2);
	CHECK(reads.size() == 2); // neither retired provider retained hidden demand.

	// A binding can retire while the native owner remains admitted. Its stale
	// sync path must release demand too; the cache source intentionally stays live.
	auto* stale = binding.createProvider(); CHECK(stale && stale->connected());
	ux::DynamicConfiguratorBinding shadow(storage->inspector, storage);
	stale->setBinding(&shadow);
	QObject staleView;
	CHECK(stale->setPreviewDemand(&staleView, {QVariant::fromValue(endpoint(stale->endpoints(), "Config"))}));
	cache->invalidateValues(); issue(3);
	shadow.retire(); shadow.poll();
	CHECK(!stale->connected() && cache->current());
	finish();
	cache->invalidateValues(); quiet(3);
	CHECK(reads.size() == 3);

	// clearDemand publishes synchronously. Rebinding remains safe when that
	// publication deletes this provider before its retirement call resumes.
	auto* doomed = binding.createProvider(); CHECK(doomed && doomed->connected());
	QObject doomedView, observer;
	CHECK(doomed->setPreviewDemand(&doomedView, {QVariant::fromValue(endpoint(doomed->endpoints(), "Config"))}));
	QPointer<ux::DynamicConfiguratorProvider> alive(doomed);
	bool destroy = true;
	QObject::connect(cache, &ux::EndpointPreviews::changed, &observer, [&] {
		if (destroy) { destroy = false; delete doomed; }
	});
	doomed->setBinding(nullptr);
	CHECK(!alive);
	cache->invalidateValues(); quiet(3);
	CHECK(reads.size() == 3 && peer.fieldReads() == 0);
	session.disconnect();
}
} // namespace

int main(int argc, char** argv) {
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	qInstallMessageHandler(+[](QtMsgType type, const QMessageLogContext&, const QString& message) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) {
			// Qt's own words about its animation timer off screen, on a busy
			// machine (tests/device_files/panel.cpp has the same case).
			if (message != QStringLiteral("QUnifiedTimer::stopAnimationDriver: driver is not running"))
				++warnings;
			std::fprintf(stderr, "Endpoint preview QML warning: %s\n", qPrintable(message));
		}
	});
	inspector_qml::TcpDemoServer peer; peer.setWritableDemo(true); CHECK(peer.listen());
	host::ConnectionSession session; ux::QtConnectionBinding binding(&session);
	binding.setMutationsAllowed(true);
	auto* provider = binding.createProvider(); CHECK(provider);
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.port()));
	CHECK(await([&] { return session.ready() && provider->connected(); }));
	provider->setAllowMutations(true);
	Window ui(*provider, argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString{});
	metadataBeforeRead(ui, *provider, peer);
	previewVisibility(ui, *provider, session, peer);
	editorsAndActualCalls(ui, *provider, session, peer);
	leasesWithoutQmlObservers();
	previewRereadsAtItsInterval();
	CHECK(warnings == 0);
	std::printf("Endpoint preview UI checks=%u warnings=%u\n", checks, warnings);
}
