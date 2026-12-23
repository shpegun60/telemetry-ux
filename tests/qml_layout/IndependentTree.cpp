// UX-4b: the Device tree over a backend that is none of the library's - a
// plain QStandardItemModel and facets that derive from the contract alone
// (tests/support/PanelFakes.hpp), no provider, no session, no protocol. Only
// what DeviceTree.hpp writes down is relied on: the required roles name,
// detail and isEndpoint, a few optional ones, and the facets' own defaults for
// the rest. The first window is handed every facet, the second only the tree:
// previews, drops and declarations are then absent. MIT.
#include "../support/PanelFakes.hpp"
#include "../support/PressUnderChecks.hpp"
#include <Telemetry/UX/QmlTypes.hpp>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QStandardItemModel>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace {
int checks = 0, warnings = 0;
void check(bool condition, const char* expression)
{
	++checks;
	if (!condition)
		throw std::runtime_error(expression);
}
#define CHECK(x) check(bool(x), #x)

namespace fakes = telemetry::ux::fakes;
enum Role { Name = Qt::UserRole + 1, Detail, IsEndpoint, Path, Kind, Category, TypeText, PreviewEligible, PreviewValue, PreviewState };

// A model of the program's own: a plain item model with named roles.
class OwnModel final : public QStandardItemModel {
public:
	OwnModel()
	{
		setItemRoleNames({{Name, "name"}, {Detail, "detail"}, {IsEndpoint, "isEndpoint"}, {Path, "path"}, {Kind, "kind"},
		                  {Category, "category"}, {TypeText, "typeText"}, {PreviewEligible, "previewEligible"},
		                  {PreviewValue, "previewValue"}, {PreviewState, "previewState"}});
		// measure {Voltage, Current, Reset()}; device {config {Gain, Offset}, Name}
		auto* measure = node(QStringLiteral("measure"), QString{}, false, QStringLiteral("group"), 0, QString{});
		measure->appendRow(node(QStringLiteral("Voltage"), QStringLiteral("measure/Voltage"), true, QStringLiteral("value"), 1, QStringLiteral("f32")));
		measure->appendRow(node(QStringLiteral("Current"), QStringLiteral("measure/Current"), true, QStringLiteral("value"), 1, QStringLiteral("f32")));
		measure->appendRow(node(QStringLiteral("Reset"), QStringLiteral("measure/Reset"), true, QStringLiteral("command"), 2, QString{}));
		auto* device = node(QStringLiteral("device"), QString{}, false, QStringLiteral("group"), 0, QString{});
		auto* config = node(QStringLiteral("config"), QString{}, false, QStringLiteral("group"), 0, QString{});
		config->appendRow(node(QStringLiteral("Gain"), QStringLiteral("device/config/Gain"), true, QStringLiteral("value"), 1, QStringLiteral("f32")));
		config->appendRow(node(QStringLiteral("Offset"), QStringLiteral("device/config/Offset"), true, QStringLiteral("value"), 1, QStringLiteral("i16")));
		device->appendRow(config);
		device->appendRow(node(QStringLiteral("Name"), QStringLiteral("device/Name"), true, QStringLiteral("value"), 1, QStringLiteral("string")));
		appendRow(measure);
		appendRow(device);
	}
	static QStandardItem* node(const QString& name, const QString& path, bool endpoint, const QString& kind, int category,
	                           const QString& type)
	{
		auto* row = new QStandardItem;
		row->setData(name, Name);
		row->setData(QString{}, Detail);
		row->setData(endpoint, IsEndpoint);
		if (!path.isEmpty())
			row->setData(path, Path);
		row->setData(kind, Kind);
		row->setData(category, Category);
		row->setData(type, TypeText);
		row->setData(endpoint && category == 1, PreviewEligible);
		row->setData(QString{}, PreviewValue);
		row->setData(QString{}, PreviewState);
		return row;
	}
	// A reading arriving for the row at path.
	void setReading(const QString& path, const QString& text)
	{
		for (int top = 0; top < rowCount(); ++top)
			setReadingUnder(invisibleRootItem()->child(top), path, text);
	}

private:
	void setReadingUnder(QStandardItem* item, const QString& path, const QString& text)
	{
		if (item->data(Path).toString() == path) {
			item->setData(text, PreviewValue);
			item->setData(QStringLiteral("Ok"), PreviewState);
		}
		for (int row = 0; row < item->rowCount(); ++row)
			setReadingUnder(item->child(row), path, text);
	}
};

QQuickItem* named(QQuickItem* root, const char* name)
{
	if (root->objectName() == QLatin1String(name))
		return root;
	for (auto* child : root->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}
QQuickItem* rowNamed(QQuickItem* root, const QString& name)
{
	if (root->objectName() == QLatin1String("endpointRow") && root->property("name").toString() == name && root->isVisible())
		return root;
	for (auto* child : root->childItems())
		if (auto* found = rowNamed(child, name))
			return found;
	return nullptr;
}
bool anyRowShown(QQuickItem* root)
{
	if (root->objectName() == QLatin1String("endpointRow") && root->isVisible())
		return true;
	const auto children = root->childItems();
	return std::any_of(children.cbegin(), children.cend(), [](QQuickItem* child) { return anyRowShown(child); });
}
void settle(int ms = 100)
{
	QCoreApplication::processEvents();
	QTest::qWait(ms);
}
QVariant evaluate(QObject* object, const QString& expression)
{
	QQmlExpression e(qmlContext(object), object, expression);
	const auto value = e.evaluate();
	if (e.hasError())
		throw std::runtime_error(e.error().toString().toStdString());
	return value;
}
QPoint centre(QQuickItem* target)
{
	return target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
}
void click(QQuickWindow* window, QQuickItem* target)
{
	CHECK(target && target->isVisible());
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(target));
	settle();
}
// The index of the row at path in the model (a source index).
QModelIndex indexAt(const OwnModel& model, const QStringList& names)
{
	QModelIndex at;
	for (const auto& name : names) {
		QModelIndex next;
		for (int row = 0; row < model.rowCount(at); ++row)
			if (model.index(row, 0, at).data(Name).toString() == name)
				next = model.index(row, 0, at);
		CHECK(next.isValid());
		at = next;
	}
	return at;
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	telemetry::ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(message));
	});
	try {
		OwnModel model;
		fakes::FakeTreePreviews previews;
		fakes::FakeDeviceTree full(&model), bare(&model);
		full.setPreviews(&previews);
		fakes::FakeTreeDrops drops;
		fakes::FakeValueDeclarations declarations({QStringLiteral("measure/Voltage")});
		fakes::FakeModbusMap map({QStringLiteral("measure/Voltage"), QStringLiteral("measure/Current")});
		QQmlApplicationEngine engine;
		engine.rootContext()->setContextProperty(QStringLiteral("ownFull"), &full);
		engine.rootContext()->setContextProperty(QStringLiteral("ownBare"), &bare);
		engine.rootContext()->setContextProperty(QStringLiteral("ownDrops"), &drops);
		engine.rootContext()->setContextProperty(QStringLiteral("ownDeclarations"), &declarations);
		engine.rootContext()->setContextProperty(QStringLiteral("ownMap"), &map);
		engine.load(QUrl(QStringLiteral("qrc:/IndependentTree.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().last());
		CHECK(window);
		settle(300);
		auto* panel = named(window->contentItem(), "ownTree");
		auto* tree = named(panel, "endpointTree");
		CHECK(panel && tree);
		// No provider anywhere: the facets are all the panel has.
		CHECK(panel->property("provider").isNull() || !panel->property("provider").isValid() ||
		      panel->property("provider").value<QObject*>() == nullptr);

		// 1. Groups and Fields shown: two groups, opened as a new descriptor
		// opens (one level), their Fields and Command below.
		CHECK(rowNamed(panel, QStringLiteral("measure")) && rowNamed(panel, QStringLiteral("device")));
		auto* voltage = rowNamed(panel, QStringLiteral("Voltage"));
		CHECK(voltage && rowNamed(panel, QStringLiteral("Current")) && rowNamed(panel, QStringLiteral("Reset")));
		CHECK(rowNamed(panel, QStringLiteral("Name")) && !rowNamed(panel, QStringLiteral("Gain")));
		// A group is a group and a Field is not (the facet's default from isEndpoint).
		CHECK(evaluate(panel, QStringLiteral("isGroup(searchSource.index(0, 0))")).toBool());
		CHECK(!evaluate(panel, QStringLiteral("isGroup(searchSource.index(0, 0, searchSource.index(0, 0)))")).toBool());
		// The row's path comes from the `path` role; a row without one from its names.
		CHECK(evaluate(panel, QStringLiteral("rowPath(searchSource.index(0, 0, searchSource.index(0, 0)))")).toString() ==
		      QStringLiteral("measure/Voltage"));
		CHECK(evaluate(panel, QStringLiteral("rowPath(searchSource.index(1, 0))")).toString() == QStringLiteral("device"));

		// 2. Expand: folded, then a group opened; a breadcrumb's reveal asked of
		// the tree facet shows the nested group and makes it current.
		evaluate(panel, QStringLiteral("collapseAll()"));
		settle();
		CHECK(tree->property("rows").toInt() == 2);
		full.revealGroup(QStringLiteral("device/config"));
		settle(200);
		// device is open, so config and Name show; config itself stays folded.
		CHECK(tree->property("rows").toInt() == 4 && rowNamed(panel, QStringLiteral("config")));
		CHECK(full.revealed() == QStringList{QStringLiteral("device/config")});
		// A path of names finds the row again, as a reconnect does.
		CHECK(full.indexOfPath(QStringLiteral("device/config/Gain")) == indexAt(model, {QStringLiteral("device"), QStringLiteral("config"), QStringLiteral("Gain")}));
		CHECK(!full.indexOfPath(QStringLiteral("device/nothing")).isValid());
		CHECK(full.indexOfGroupPath(QStringLiteral("device/config")).isValid() && !full.indexOfGroupPath(QStringLiteral("device/Name")).isValid());
		CHECK(QMetaObject::invokeMethod(tree, "expandRecursively"));
		settle();
		CHECK(tree->property("rows").toInt() > 2);
		voltage = rowNamed(panel, QStringLiteral("Voltage"));
		CHECK(voltage);

		// 3. Selection: a click asks the tree, which takes it; the row shows
		// it. A refusal leaves the row as it was.
		click(window, voltage);
		CHECK(full.selections() == 1 && full.selectedEndpointIndex() == indexAt(model, {QStringLiteral("measure"), QStringLiteral("Voltage")}));
		CHECK(voltage->property("highlighted").toBool());
		full.setProperty("refuse", true);
		auto* current = rowNamed(panel, QStringLiteral("Current"));
		click(window, current);
		CHECK(full.selections() == 1 && !current->property("highlighted").toBool() && voltage->property("highlighted").toBool());
		full.setProperty("refuse", false);

		// 4. Previews offered: the Values button is there, a demand reaches the
		// facet with the model's own indexes, a reading shows in its row, the
		// interval and Read now go to the facet.
		auto* values = named(panel, "endpointPreviewValues");
		CHECK(values && values->isVisible() && evaluate(panel, QStringLiteral("previewsSupported")).toBool());
		CHECK(panel->setProperty("previewInterval", 5000) && panel->setProperty("previewValues", true));
		settle(700);
		CHECK(previews.interval() == 5000 && previews.demands() > 0 && !previews.demand().isEmpty());
		CHECK(previews.viewer() == panel);
		for (const auto& demanded : previews.demand())
			CHECK(demanded.value<QModelIndex>().model() == &model);
		model.setReading(QStringLiteral("measure/Voltage"), QStringLiteral("229.4"));
		settle(200);
		CHECK(rowNamed(panel, QStringLiteral("Voltage"))->property("previewValue").toString() == QStringLiteral("229.4"));
		auto* readNow = panel->findChild<QObject*>(QStringLiteral("endpointPreviewReadNow"));
		CHECK(readNow && QMetaObject::invokeMethod(readNow, "triggered"));
		CHECK(previews.reads() == 1);
		CHECK(panel->setProperty("previewValues", false));
		settle(300);
		CHECK(previews.viewer() == nullptr && previews.clears() > 0);

		// 5. Drops: the plan is the facet's, a drop reaches it with the rows'
		// paths and kinds, and its refusal is said.
		const auto voltageIndex = indexAt(model, {QStringLiteral("measure"), QStringLiteral("Voltage")});
		QVariant plan;
		CHECK(QMetaObject::invokeMethod(panel, "dropPlanFor", Q_RETURN_ARG(QVariant, plan),
		                                Q_ARG(QVariant, QVariant::fromValue(voltageIndex)), Q_ARG(QVariant, QStringLiteral("watchlist"))));
		CHECK(plan.toMap().value(QStringLiteral("count")).toInt() == 1);
		CHECK(evaluate(panel, QStringLiteral("dropActions")).toBool());
		QVariant took;
		CHECK(QMetaObject::invokeMethod(panel, "batchPicked", Q_RETURN_ARG(QVariant, took),
		                                Q_ARG(QVariant, QVariant::fromValue(voltageIndex))));
		CHECK(drops.dropped().size() == 1 && drops.dropped().first().first == QStringLiteral("batch"));
		const auto item = drops.dropped().first().second.value(0).toMap();
		CHECK(item.value(QStringLiteral("path")).toString() == QStringLiteral("measure/Voltage") &&
		      item.value(QStringLiteral("kind")).toString() == QStringLiteral("field"));

		// 5b. A plan that says everything is watched already, with no provider
		// behind the tree: Space has nothing to take rows out of, so the drop
		// goes to the facet like any other and nothing raises a TypeError.
		drops.setHeld(true);
		QVariant heldPlan, heldTook;
		CHECK(QMetaObject::invokeMethod(panel, "dropPlanFor", Q_RETURN_ARG(QVariant, heldPlan),
		                                Q_ARG(QVariant, QVariant::fromValue(voltageIndex)), Q_ARG(QVariant, QStringLiteral("watchlist"))));
		CHECK(heldPlan.toMap().value(QStringLiteral("status")).toString() == QStringLiteral("held"));
		CHECK(QMetaObject::invokeMethod(panel, "watchPicked", Q_RETURN_ARG(QVariant, heldTook),
		                                Q_ARG(QVariant, QVariant::fromValue(voltageIndex))));
		CHECK(heldTook.toBool() && drops.dropped().size() == 2 && drops.dropped().last().first == QStringLiteral("watchlist"));
		CHECK(warnings == 0);
		drops.setHeld(false);
		// 5c. The drop kept an Undo step in the facet's own history; the tree's
		// status line offers it, with no provider to take the history from.
		CHECK(evaluate(panel, QStringLiteral("history")).value<QObject*>() == drops.history());
		auto* notice = named(panel, "endpointWatchSelectionStatus");
		CHECK(notice && notice->property("offersUndo").toBool());
		CHECK(drops.history()->canUndo() && drops.history()->undoSerial() == notice->property("serial").toInt());

		// 6. Declarations: a value's properties open with the facet's facts.
		window->resize(180, 520);
		settle(150);
		QVariant shownVoltage;
		int voltageRow = -1;
		CHECK(QMetaObject::invokeMethod(panel, "shownOf", Q_RETURN_ARG(QVariant, shownVoltage),
		                                Q_ARG(QVariant, QVariant::fromValue(voltageIndex))));
		CHECK(QMetaObject::invokeMethod(tree, "rowAtIndex", Q_RETURN_ARG(int, voltageRow), Q_ARG(QModelIndex, shownVoltage.value<QModelIndex>())));
		CHECK(voltageRow >= 0 && evaluate(panel, QStringLiteral("showProperties(%1)").arg(voltageRow)).toBool());
		settle();
		CHECK(declarations.asked() == QStringList{QStringLiteral("measure/Voltage")});
		auto* popup = panel->findChild<QObject*>(QStringLiteral("valueProperties"));
		CHECK(popup && popup->property("visible").toBool());
		// Placed from its own size, the first time it opens too: inside the panel.
		CHECK(popup->property("x").toDouble() >= -0.5 && popup->property("y").toDouble() >= -0.5 &&
		      popup->property("x").toDouble() + popup->property("width").toDouble() <= panel->width() + 0.5 &&
		      popup->property("y").toDouble() + popup->property("height").toDouble() <= panel->height() + 0.5);
		CHECK(QMetaObject::invokeMethod(popup, "close"));
		window->resize(460, 520);
		settle(150);

		// 7. The Modbus map facet reaches the panel's export count the same way.
		CHECK(evaluate(panel, QStringLiteral("modbusMapKnown")).toBool());

		// 8. The tree alone: no Values button, no drops, no properties.
		auto* bareWindow = qobject_cast<QQuickWindow*>(engine.rootObjects().last());
		const auto bareWindows = window->findChildren<QQuickWindow*>();
		QQuickWindow* second = nullptr;
		for (auto* candidate : bareWindows)
			if (named(candidate->contentItem(), "bareTree"))
				second = candidate;
		(void)bareWindow;
		CHECK(second);
		auto* bareTree = named(second->contentItem(), "bareTree");
		CHECK(bareTree && rowNamed(bareTree, QStringLiteral("Voltage")) && rowNamed(bareTree, QStringLiteral("Name")));
		CHECK(!named(bareTree, "endpointPreviewValues")->isVisible());
		CHECK(!evaluate(bareTree, QStringLiteral("previewsSupported")).toBool() && !evaluate(bareTree, QStringLiteral("dropActions")).toBool());
		CHECK(!evaluate(bareTree, QStringLiteral("showProperties(0)")).toBool());
		CHECK(!evaluate(bareTree, QStringLiteral("modbusMapKnown")).toBool());
		CHECK(evaluate(bareTree, QStringLiteral("dropPlanFor(searchSource.index(0, 0), 'watchlist')")).isNull());
		// 9. A panel with no facets, or a provider that offers none: empty, and
		// every action that would read a facet says no instead of dereferencing it.
		for (const char* name : {"noFacets", "plainProvider"}) {
			QQuickItem* lone = nullptr;
			for (auto* candidate : window->findChildren<QQuickWindow*>())
				if (auto* found = named(candidate->contentItem(), name))
					lone = found;
			CHECK(lone && named(lone, "endpointTree")->property("rows").toInt() == 0);
			for (const char* expression :
			     {"watchPicked(searchSource ? searchSource.index(0, 0) : null)", "plotPicked(null)", "batchPicked(null)",
			      "requestSelection(null)", "showProperties(0)", "revealGroupPath('a/b')", "revealKey('a/b', true)",
			      "isGroup(null)", "copyPath(null)", "copyId(null)", "copyRequest(null)", "copyCode(null, 'device')"})
				CHECK(!evaluate(lone, QString::fromLatin1(expression)).toBool());
			CHECK(evaluate(lone, QStringLiteral("dropPlanFor(null, 'watchlist')")).isNull());
			CHECK(evaluate(lone, QStringLiteral("kindTotal(1)")).toInt() == -1);
			CHECK(!evaluate(lone, QStringLiteral("previewsSupported")).toBool());
		}

		// 9b. A window's button over a row or the titles gets its click, and no
		// row is carried off under it.
		CHECK(press_under::clicked(window, rowNamed(panel, QStringLiteral("Voltage"))));
		CHECK(press_under::clicked(window, named(panel, "endpointColumnHeader")));

		// 10. Disconnected: the message says how the tree fills, and no frame
		// draws it over the rows it replaces - the view lets go of them in one
		// frame and they are deleted after it.
		auto* message = named(panel, "endpointTreeEmpty");
		CHECK(message && !message->isVisible() && anyRowShown(panel));
		int frames = 0, both = 0;
		const auto drawn = QObject::connect(window, &QQuickWindow::beforeSynchronizing, window, [&] {
			++frames;
			if (message->isVisible() && anyRowShown(panel))
				++both;
		}, Qt::DirectConnection);
		full.setConnected(false);
		model.clear();
		window->grabWindow();
		settle(200);
		QObject::disconnect(drawn);
		CHECK(frames > 0 && message->isVisible());
		CHECK(both == 0);
		// Connected again, the rows are back.
		full.setConnected(true);
		model.appendRow(OwnModel::node(QStringLiteral("again"), QStringLiteral("again"), true, QStringLiteral("value"), 1, QStringLiteral("f32")));
		settle(200);
		CHECK(!message->isVisible() && rowNamed(panel, QStringLiteral("again")));
		CHECK(warnings == 0);
		std::printf("Independent tree checks=%d warnings=%d\n", checks, warnings);
		return warnings == 0 ? 0 : 1;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "FAILED after %d checks: %s\n", checks, error.what());
		return 1;
	}
}
