// UX-4c: Details over backends that are none of the library's - plain
// QStandardItemModels for the tables and facets that derive from the contract
// alone (tests/support/PanelFakes.hpp), no provider, no session, no protocol.
// Only what EndpointDetails.hpp writes down is relied on: the roles it lists,
// the facets' own defaults for the rest. Five panels: a Field (read, edit,
// apply, an outcome sentence, a failure shown as one), a Command (execute, its
// outcome), a Service (call, its response and outcome), a panel with no
// actions (nothing to press, nothing sent) and one handed no details at all. MIT.
#include "../support/PanelFakes.hpp"
#include <Telemetry/UX/QmlTypes.hpp>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QStandardItemModel>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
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
enum Role { Name = Qt::UserRole + 1, Detail, Value, IsAggregate, ChildCount, LoadedCount, Editable, EditorText, TypeText };

// A table of the program's own: a flat model with the required roles of the
// value delegate and a type.
class Table final : public QStandardItemModel {
public:
	Table()
	{
		setItemRoleNames({{Name, "name"}, {Detail, "detail"}, {Value, "value"}, {IsAggregate, "isAggregate"},
		                  {ChildCount, "childCount"}, {LoadedCount, "loadedCount"}, {Editable, "editable"},
		                  {EditorText, "editorText"}, {TypeText, "typeText"}});
	}
	void add(const QString& name, const QString& type, const QString& value, bool editable)
	{
		auto* row = new QStandardItem;
		row->setData(name, Name);
		row->setData(type, Detail);
		row->setData(value, Value);
		row->setData(false, IsAggregate);
		row->setData(0, ChildCount);
		row->setData(0, LoadedCount);
		row->setData(editable, Editable);
		row->setData(value, EditorText);
		row->setData(type, TypeText);
		appendRow(row);
	}
	void set(int row, const QString& value)
	{
		item(row)->setData(value, Value);
		item(row)->setData(value, EditorText);
	}
};

// Declarations wider than a pane: a path of 49 characters and a Modbus line.
class WideDeclarations final : public telemetry::ux::ValueDeclarations {
public:
	QVariantMap properties(const QString&) const override
	{
		return {{QStringLiteral("path"), QStringLiteral("power/metrology/harmonics/phaseA/voltage/Order12s")},
		        {QStringLiteral("range"), QStringLiteral("0 to 400")},
		        {QStringLiteral("modbus"), QStringLiteral("Input registers 40 122 to 40 123, 32-bit float, the high word first")}};
	}
};

QQuickItem* named(QQuickItem* root, const char* name, bool visibleOnly = true)
{
	if (!root || (visibleOnly && !root->isVisible()))
		return nullptr;
	if (root->objectName() == QLatin1String(name))
		return root;
	for (auto* child : root->childItems())
		if (auto* found = named(child, name, visibleOnly))
			return found;
	return nullptr;
}
// The table row whose name is `name` in the table called `table`.
QQuickItem* rowOf(QQuickItem* panel, const char* table, const char* rowName, const QString& name)
{
	auto* tree = named(panel, table);
	if (!tree)
		return nullptr;
	std::function<QQuickItem*(QQuickItem*)> walk = [&](QQuickItem* at) -> QQuickItem* {
		if (at->objectName() == QLatin1String(rowName) && at->isVisible() && at->property("cellName").toString() == name)
			return at;
		for (auto* child : at->childItems())
			if (auto* found = walk(child))
				return found;
		return nullptr;
	};
	return walk(tree);
}
void settle(int ms = 120)
{
	QCoreApplication::processEvents();
	QTest::qWait(ms);
}
QPoint centre(QQuickItem* target)
{
	return target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
}
void press(QQuickWindow* window, QQuickItem* target)
{
	CHECK(target && target->isVisible() && target->isEnabled());
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(target));
	settle();
}
QString statusText(QQuickItem* panel)
{
	auto* line = named(panel, "endpointStatusLine");
	return line ? line->property("text").toString() : QString{};
}
QVariantMap info(const QString& detail, const QString& type, int bytes, bool readable, bool writable)
{
	return {{QStringLiteral("detail"), detail}, {QStringLiteral("typeText"), type}, {QStringLiteral("wireBytes"), bytes},
	        {QStringLiteral("readable"), readable}, {QStringLiteral("writable"), writable}};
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
		// The Field: one value, read and applied by the program's own device.
		Table fieldTable, commandTable, serviceRequest, serviceResponse, readOnlyTable;
		fieldTable.add(QStringLiteral("Gain"), QStringLiteral("f32"), QStringLiteral("1.5"), true);
		commandTable.add(QStringLiteral("level"), QStringLiteral("u8"), QStringLiteral("3"), true);
		serviceRequest.add(QStringLiteral("value"), QStringLiteral("f32"), QStringLiteral("2"), true);
		readOnlyTable.add(QStringLiteral("Voltage"), QStringLiteral("f32"), QStringLiteral("229.4"), false);

		fakes::FakeFieldActions fieldActions;
		fakes::FakeEndpointDetails field;
		field.path = QStringLiteral("device/Gain");
		field.valueModel = &fieldTable;
		field.responseModel = &serviceResponse;
		field.info = info(QStringLiteral("Field · f32 · 4 bytes · read and write"), QStringLiteral("f32"), 4, true, true);
		field.field = &fieldActions;
		field.onText = [&](const QModelIndex& index, const QString& text) {
			fieldTable.set(index.row(), text);
			field.statusLine = {};
			field.drafting = true;
			fieldActions.applicable = true;
			field.touch();
			return true;
		};
		fieldActions.onRefresh = [&] { field.statusLine = {{QStringLiteral("text"), QStringLiteral("Read 12:00:00")}}; field.touch(); };
		fieldActions.onApply = [&] {
			field.drafting = false;
			fieldActions.applicable = false;
			fieldActions.outcome = QStringLiteral("Applied 12:00:05 · read back");
			field.touch();
		};
		fieldActions.onCancel = [&] {
			field.drafting = false;
			fieldActions.applicable = false;
			fieldTable.set(0, QStringLiteral("1.5"));
			field.touch();
		};

		fakes::FakeCallActions commandCalls;
		fakes::FakeEndpointDetails command;
		command.path = QStringLiteral("control/SetLevel");
		command.command = true;
		command.valueModel = &commandTable;
		command.responseModel = &serviceResponse;
		command.info = info(QStringLiteral("Command · (u8) · 1-byte argument"), QStringLiteral("(u8)"), 1, false, false);
		command.callActions = &commandCalls;
		commandCalls.onExecute = [&] {
			commandCalls.commandOutcome = QStringLiteral("Executed 12:01:00 · accepted");
			command.touch();
		};

		fakes::FakeCallActions serviceCalls;
		fakes::FakeEndpointDetails service;
		service.path = QStringLiteral("control/Scale");
		service.service = true;
		service.valueModel = &serviceRequest;
		service.responseModel = &serviceResponse;
		service.info = info(QStringLiteral("Service · (f32) -> (f32)"), QStringLiteral("(f32) -> (f32)"), 4, false, false);
		service.info.insert(QStringLiteral("responseTypeText"), QStringLiteral("(f32)"));
		service.info.insert(QStringLiteral("responseWireBytes"), 4);
		service.callActions = &serviceCalls;
		serviceCalls.onCall = [&] {
			serviceResponse.add(QStringLiteral("result"), QStringLiteral("f32"), QStringLiteral("4"), false);
			serviceCalls.serviceOutcome = QStringLiteral("Called 12:02:00 · took 3 ms");
			service.touch();
		};

		fakes::FakeEndpointDetails readOnly;
		readOnly.path = QStringLiteral("measure/Voltage");
		readOnly.valueModel = &readOnlyTable;
		readOnly.responseModel = &serviceResponse;
		readOnly.info = info(QStringLiteral("Field · f32 · 4 bytes · read only"), QStringLiteral("f32"), 4, true, false);
		readOnly.statusLine = {{QStringLiteral("text"), QStringLiteral("Read 12:03:00")}};

		fakes::FakeValueDeclarations declarations({QStringLiteral("device/Gain")});
		QQmlApplicationEngine engine;
		auto* context = engine.rootContext();
		context->setContextProperty(QStringLiteral("ownDeclarations"), &declarations);
		context->setContextProperty(QStringLiteral("ownFieldDetails"), &field);
		context->setContextProperty(QStringLiteral("ownCommandDetails"), &command);
		context->setContextProperty(QStringLiteral("ownServiceDetails"), &service);
		context->setContextProperty(QStringLiteral("ownReadOnlyDetails"), &readOnly);
		engine.load(QUrl(QStringLiteral("qrc:/IndependentDetails.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().last());
		CHECK(window);
		settle(400);
		auto* fieldPanel = named(window->contentItem(), "ownField");
		auto* commandPanel = named(window->contentItem(), "ownCommand");
		auto* servicePanel = named(window->contentItem(), "ownService");
		auto* readOnlyPanel = named(window->contentItem(), "ownReadOnly");
		auto* nothingPanel = named(window->contentItem(), "ownNothing");
		CHECK(fieldPanel && commandPanel && servicePanel && readOnlyPanel && nothingPanel);
		// No provider anywhere: the facets are all the panels have.
		for (auto* panel : {fieldPanel, commandPanel, servicePanel, readOnlyPanel, nothingPanel})
			CHECK(!panel->property("provider").isValid() || panel->property("provider").value<QObject*>() == nullptr);

		// 1. The Field: its path, its row, the Read button the facet offers.
		CHECK(named(fieldPanel, "endpointSelectionTitle")->property("path").toString() == QStringLiteral("device/Gain"));
		auto* gain = rowOf(fieldPanel, "valueTree", "valueRow", QStringLiteral("Gain"));
		CHECK(gain && gain->property("cellValue").toString() == QStringLiteral("1.5"));
		CHECK(statusText(fieldPanel) == QStringLiteral("Read"));
		auto* refresh = named(fieldPanel, "refreshButton");
		CHECK(refresh && refresh->isEnabled() && !named(fieldPanel, "applyButton") && !named(fieldPanel, "executeButton"));
		press(window, refresh);
		CHECK(fieldActions.refreshes == 1 && statusText(fieldPanel) == QStringLiteral("Read 12:00:00"));
		// A refusal of Read: the button stays and is disabled, not gone.
		fieldActions.refreshable = false;
		field.touch();
		settle();
		CHECK(named(fieldPanel, "refreshButton") && !named(fieldPanel, "refreshButton")->isEnabled());
		fieldActions.refreshable = true;
		field.touch();

		// A value's properties open inside a panel narrower than the popup, the
		// first time too: placed from the popup's own size.
		{
			window->resize(400, 560);
			settle(200);
			auto* tree = named(fieldPanel, "valueTree");
			QVariant opened;
			CHECK(tree && QMetaObject::invokeMethod(fieldPanel, "showProperties", Q_RETURN_ARG(QVariant, opened),
			                                        Q_ARG(QVariant, QVariant::fromValue(tree)), Q_ARG(QVariant, 0)) && opened.toBool());
			settle();
			auto* popup = fieldPanel->findChild<QObject*>(QStringLiteral("valueProperties"));
			CHECK(popup && popup->property("visible").toBool());
			CHECK(popup->property("x").toDouble() >= -0.5 && popup->property("y").toDouble() >= -0.5 &&
			      popup->property("x").toDouble() + popup->property("width").toDouble() <= fieldPanel->width() + 0.5 &&
			      popup->property("y").toDouble() + popup->property("height").toDouble() <= fieldPanel->height() + 0.5);
			CHECK(QMetaObject::invokeMethod(popup, "close"));
			window->resize(1700, 560);
			settle(200);
		}
		// In a pane at the window's right edge that is narrower than the popup
		// they stay whole inside the window, over the pane beside; and in a
		// window narrower than the popup too, Copy at hand.
		{
			WideDeclarations wide;
			context->setContextProperty(QStringLiteral("wideDeclarations"), &wide);
			engine.loadData(R"(import QtQuick
import Telemetry.UX
Window {
    width: 900; height: 500; visible: true; color: Theme.surfaceWindow
    EndpointPanel { objectName: "distant"; details: ownReadOnlyDetails; declarations: wideDeclarations
                    anchors { top: parent.top; bottom: parent.bottom; right: parent.right } width: 300 }
})");
			auto* edge = qobject_cast<QQuickWindow*>(engine.rootObjects().last());
			CHECK(edge && edge != window);
			settle(300);
			auto* pane = named(edge->contentItem(), "distant");
			auto* tree = named(pane, "valueTree");
			CHECK(pane && tree && pane->mapToScene(QPointF(pane->width(), 0)).x() == edge->width());
			for (const int width : {900, 340}) {
				edge->resize(width, 500);
				settle(200);
				QVariant opened;
				CHECK(QMetaObject::invokeMethod(pane, "showProperties", Q_RETURN_ARG(QVariant, opened),
				                                Q_ARG(QVariant, QVariant::fromValue(tree)), Q_ARG(QVariant, 0)) && opened.toBool());
				settle();
				auto* popup = pane->findChild<QObject*>(QStringLiteral("valueProperties"));
				auto* contents = popup ? popup->property("contentItem").value<QQuickItem*>() : nullptr;
				auto* frame = contents ? contents->parentItem() : nullptr;
				auto* copy = named(frame, "valuePropertiesCopy");
				CHECK(popup && popup->property("visible").toBool() && frame && copy);
				const auto box = frame->mapRectToScene(QRectF(0, 0, frame->width(), frame->height()));
				const auto button = copy->mapRectToScene(QRectF(0, 0, copy->width(), copy->height()));
				std::printf("properties in a window %d wide: %.0f to %.0f, Copy to %.0f\n", width, box.left(), box.right(), button.right());
				CHECK(box.width() > 0 && box.left() >= 0 && box.right() <= edge->width() && box.top() >= 0 && box.bottom() <= edge->height());
				CHECK(button.right() < box.right() && button.left() > box.left());
				CHECK(width < 900 || box.width() > pane->width());
				CHECK(QMetaObject::invokeMethod(popup, "close"));
				settle();
			}
			edge->close();
			delete edge;
			context->setContextProperty(QStringLiteral("wideDeclarations"), nullptr);
			settle();
		}
		// 2. Edit: the cell's text reaches the facet, which opens a draft and
		// says so; Apply and Cancel appear, Apply runs the facet's apply and
		// the outcome sentence it gives is the status line.
		CHECK(QMetaObject::invokeMethod(window, "typeInto", Q_ARG(QVariant, QStringLiteral("ownField")), Q_ARG(QVariant, 0),
		                                Q_ARG(QVariant, QStringLiteral("2.5"))));
		settle();
		CHECK(field.typed == QStringList{QStringLiteral("2.5")});
		CHECK(statusText(fieldPanel) == QStringLiteral("Edited, not applied"));
		auto* apply = named(fieldPanel, "applyButton");
		auto* cancel = named(fieldPanel, "cancelEditButton");
		CHECK(apply && apply->isEnabled() && cancel);
		// Read is grey while a change waits, or away where the three do not fit.
		CHECK(!named(fieldPanel, "refreshButton") || !named(fieldPanel, "refreshButton")->isEnabled());
		press(window, cancel);
		CHECK(fieldActions.cancels == 1 && !named(fieldPanel, "applyButton") && named(fieldPanel, "refreshButton"));
		CHECK(QMetaObject::invokeMethod(window, "typeInto", Q_ARG(QVariant, QStringLiteral("ownField")), Q_ARG(QVariant, 0),
		                                Q_ARG(QVariant, QStringLiteral("2.5"))));
		settle();
		press(window, named(fieldPanel, "applyButton"));
		CHECK(fieldActions.applies == 1);
		CHECK(statusText(fieldPanel) == QStringLiteral("Applied 12:00:05 · read back"));
		CHECK(!named(fieldPanel, "endpointStatusGlyph"));
		// A failure the facet flags is shown as one.
		fieldActions.outcome = QStringLiteral("Apply refused 12:00:09");
		fieldActions.attention = true;
		field.touch();
		settle();
		CHECK(statusText(fieldPanel) == QStringLiteral("Apply refused 12:00:09") && named(fieldPanel, "endpointStatusGlyph"));
		// Changes off: the panel says so and offers the switch, which the facet takes.
		field.allowed = false;
		field.touch();
		settle();
		CHECK(named(fieldPanel, "endpointRefusalText") && named(fieldPanel, "endpointAllowChanges"));
		press(window, named(fieldPanel, "endpointAllowChanges"));
		CHECK(field.allowed && !named(fieldPanel, "endpointRefusalText"));

		// 3. The Command: Execute, and the sentence it ends with.
		CHECK(rowOf(commandPanel, "valueTree", "valueRow", QStringLiteral("level")));
		CHECK(statusText(commandPanel) == QStringLiteral("Not executed yet"));
		CHECK(!named(commandPanel, "refreshButton") && !named(commandPanel, "callServiceButton"));
		press(window, named(commandPanel, "executeButton"));
		CHECK(commandCalls.executes == 1 && statusText(commandPanel) == QStringLiteral("Executed 12:01:00 · accepted"));
		commandCalls.executable = false;
		command.touch();
		settle();
		CHECK(named(commandPanel, "executeButton") && !named(commandPanel, "executeButton")->isEnabled());

		// 4. The Service: the request is shown with the response's structure
		// before the call; Call fills the response and says how it ended.
		CHECK(rowOf(servicePanel, "valueTree", "valueRow", QStringLiteral("value")));
		CHECK(statusText(servicePanel) == QStringLiteral("Not called yet"));
		CHECK(!rowOf(servicePanel, "responseTree", "responseRow", QStringLiteral("result")));
		press(window, named(servicePanel, "callServiceButton"));
		CHECK(serviceCalls.calls == 1 && statusText(servicePanel) == QStringLiteral("Called 12:02:00 · took 3 ms"));
		auto* result = rowOf(servicePanel, "responseTree", "responseRow", QStringLiteral("result"));
		CHECK(result && result->property("cellValue").toString() == QStringLiteral("4"));

		// 5. No actions: the values are shown and the status is the facet's;
		// there is no Read, Cancel, Apply, Execute or Call, and a click on a
		// cell sends nothing. Ctrl+Enter has nothing to run.
		CHECK(named(readOnlyPanel, "endpointSelectionTitle")->property("path").toString() == QStringLiteral("measure/Voltage"));
		auto* voltage = rowOf(readOnlyPanel, "valueTree", "valueRow", QStringLiteral("Voltage"));
		CHECK(voltage && voltage->property("cellValue").toString() == QStringLiteral("229.4"));
		CHECK(statusText(readOnlyPanel) == QStringLiteral("Read 12:03:00"));
		for (const char* button : {"refreshButton", "cancelEditButton", "applyButton", "executeButton", "callServiceButton"})
			CHECK(!named(readOnlyPanel, button));
		QVariant ran;
		CHECK(QMetaObject::invokeMethod(readOnlyPanel, "primaryAction", Q_RETURN_ARG(QVariant, ran)) && !ran.toBool());
		CHECK(readOnly.typed.isEmpty());

		// 4b. Properties on a response row only where replyProperties(row) declares something.
		auto* responseTree = named(servicePanel, "responseTree");
		CHECK(responseTree);
		QVariant offered;
		CHECK(QMetaObject::invokeMethod(servicePanel, "hasProperties", Q_RETURN_ARG(QVariant, offered),
		                                Q_ARG(QVariant, QVariant::fromValue(responseTree)), Q_ARG(QVariant, 0)));
		CHECK(!offered.toBool());
		service.replies = true;
		CHECK(QMetaObject::invokeMethod(servicePanel, "hasProperties", Q_RETURN_ARG(QVariant, offered),
		                                Q_ARG(QVariant, QVariant::fromValue(responseTree)), Q_ARG(QVariant, 0)));
		CHECK(offered.toBool());
		service.replies = false;

		// 6. Handed nothing: the empty state, no warning.
		CHECK(named(nothingPanel, "endpointSelectionTitle") == nullptr || !named(nothingPanel, "endpointSelectionTitle")->isVisible());
		for (const char* button : {"refreshButton", "applyButton", "executeButton", "callServiceButton"})
			CHECK(!named(nothingPanel, button));
		CHECK(warnings == 0);
		std::printf("Independent details checks=%d warnings=%d\n", checks, warnings);
		return warnings == 0 ? 0 : 1;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Independent details check failed after %d checks: %s\n", checks, error.what());
		return 1;
	}
}
