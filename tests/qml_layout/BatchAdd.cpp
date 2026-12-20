// The Batch panel around its "+" row (BA-1, BA-4c): several pasted lines go
// in one call, said with their step; a refused paste in the error colour
// with the glyph; Escape and Down between the row and the list; the rows,
// their glyph and verb, the menu, the drag to reorder, the status line; the
// row off while the Batch runs; a click away adding nothing (WL-10b). What
// the row lists and says is PathCompletion's over a real provider
// (PathCompletion.cpp); this fixture provider is no completion source. MIT.
#include "../support/PanelFakes.hpp"
#include "../support/PlotBatchFakes.hpp"
#include <Telemetry/UX/TreeDrops.hpp>
#include <Telemetry/UX/QmlTypes.hpp>
#include <QtCore/QDir>
#include <QtGui/QColor>
#include <QtCore/QVariantMap>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QStandardItemModel>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>

namespace {
int checks = 0, warnings = 0;
void check(bool condition, const char* expression)
{
	++checks;
	if (!condition)
		throw std::runtime_error(expression);
}
#define CHECK(x) check(bool(x), #x)

// The Device tree's drop (section 16): one Batch item per path.
class AddingDrops final : public telemetry::ux::TreeDrops {
	Q_OBJECT
public:
	std::function<QVariantMap(const QStringList&)> add;
	QVariantMap plan(const QVariantList&, const QString&) const override { return {{QStringLiteral("status"), QStringLiteral("ok")}}; }
	QVariantMap drop(const QVariantList& items, const QString&) override
	{
		QStringList paths;
		for (const auto& item : items)
			paths << item.toMap().value(QStringLiteral("path")).toString();
		return add(paths);
	}
};

class Calls final : public QObject {
	Q_OBJECT
public:
	QList<QStringList> added;
	QList<int> removed;
	QStringList moved;
	int count = 0;
	// The Batch's items as the panel lists them, when given.
	QStandardItemModel* items = nullptr;
	Q_INVOKABLE QVariantMap check(const QString& text) const
	{
		const auto typed = text.trimmed();
		if (typed == QStringLiteral("device.Voltage"))
			return {{"status", "adds"}, {"message", "Adds a read of device.Voltage as item 1."},
			        {"path", "device.Voltage"}, {"operation", "read"}};
		if (typed == QStringLiteral("measure.Voltage"))
			return {{"status", "adds"}, {"message", "Adds a read of measure.Voltage."},
			        {"path", "measure.Voltage"}, {"operation", "read"}};
		if (typed.compare(QStringLiteral("Ping"), Qt::CaseInsensitive) == 0)
			return {{"status", "choose"}, {"message", "2 endpoints are named Ping. Down to choose."}, {"path", "Ping"}};
		if (typed == QStringLiteral("command control.Ping"))
			return {{"status", "adds"}, {"message", "Adds Command control.Ping as item 2; it runs when the Batch is executed."},
			        {"path", "control.Ping"}, {"operation", "command"}};
		// One that takes input: added at its initial values (BA-4b).
		if (typed == QStringLiteral("control.Execute"))
			return {{"status", "adds"},
			        {"message", "Adds Command control.Execute as item 2, with taps [0 0 0 … (16)]; it runs when the Batch is executed."},
			        {"path", "control.Execute"}, {"operation", "command"}};
		if (typed == QStringLiteral("Volt"))
			return {{"status", "partial"}, {"message", "Enter takes measure.Voltage."}, {"path", "measure.Voltage"}};
		// Values typed after a path: set on the item instead.
		if (typed == QStringLiteral("control.Scale value=2"))
			return {{"status", "error"}, {"message", "Set values on the item, not here: remove \"value=2\"."},
			        {"path", "control.Scale"}};
		if (typed == QStringLiteral("Pi") || typed == QStringLiteral("service Pi"))
			return {{"status", "partial"}, {"message", "Enter takes command control.Ping."}, {"path", "control.Ping"}};
		if (typed.isEmpty())
			return {{"status", "empty"}, {"message", ""}};
		return {{"status", "missing"}, {"message", typed.contains('.') ? typed + " is not on this device."
		                                                               : "Nothing on this device is named " + typed + "."},
		        {"path", typed}};
	}
	Q_INVOKABLE QVariantList candidates(const QString& text) const
	{
		const auto entry = [](const char* path, const char* completion, const char* section, const char* type) {
			return QVariantMap{{"path", QString::fromUtf8(path)}, {"completion", QString::fromUtf8(completion)},
			                   {"kind", QString::fromUtf8(section).chopped(1)}, {"section", QString::fromUtf8(section)},
			                   {"typeText", QString::fromUtf8(type)}, {"container", false}};
		};
		// A heading, as the provider writes one: its kind's word before the text.
		const auto heading = [&text](const char* path, const char* word, int count, int shown) {
			return QVariantMap{{"heading", true}, {"path", QString::fromUtf8(path)}, {"word", QString::fromUtf8(word)},
			                   {"completion", QString::fromUtf8(word) + ' ' + text.trimmed()}, {"count", count},
			                   {"shown", shown}, {"container", false}};
		};
		const auto typed = text.trimmed();
		if (typed == QStringLiteral("device.Vo"))
			return {heading("Fields", "field", 1, 1), entry("device.Voltage", "device.Voltage", "Fields", "f32")};
		if (typed == QStringLiteral("Volt"))
			return {heading("Fields", "field", 1, 1), entry("measure.Voltage", "measure.Voltage", "Fields", "f32")};
		if (typed.compare(QStringLiteral("Ping"), Qt::CaseInsensitive) == 0 || typed == QStringLiteral("Pi"))
			return {heading("Commands", "command", 1, 1), entry("control.Ping", "command control.Ping", "Commands", "no input"),
			        heading("Services", "service", 1, 1), entry("control.Ping", "service control.Ping", "Services", "() -> ()")};
		if (typed == QStringLiteral("service Pi"))
			return {heading("Services", "service", 1, 1), entry("control.Ping", "service control.Ping", "Services", "() -> ()")};
		// A whole path that others start with: the longer one listed first.
		if (typed == QStringLiteral("measure.Voltage"))
			return {heading("Fields", "field", 2, 2), entry("measure.VoltageMax", "measure.VoltageMax", "Fields", "f32"),
			        entry("measure.Voltage", "measure.Voltage", "Fields", "f32")};
		// Empty: the first of each kind.
		if (typed.isEmpty())
			return {heading("Fields", "field", 120, 1), entry("device.Voltage", "device.Voltage", "Fields", "f32"),
			        heading("Commands", "command", 2, 1), entry("control.Ping", "command control.Ping", "Commands", "no input")};
		return {};
	}
	Q_INVOKABLE bool remove(int row)
	{
		removed.append(row);
		return false;
	}
	Q_INVOKABLE bool move(int row, int delta)
	{
		moved.append(QStringLiteral("%1:%2").arg(row).arg(delta));
		return false;
	}
	// A drag's one move (BA-4c).
	QStringList movedTo;
	Q_INVOKABLE bool moveTo(int row, int to)
	{
		movedTo.append(QStringLiteral("%1>%2").arg(row).arg(to));
		return true;
	}
	Q_INVOKABLE QVariantMap addPaths(const QStringList& lines)
	{
		added.append(lines);
		for (int at = 0; at < lines.size(); ++at)
			if (lines[at].trimmed() == QStringLiteral("Nope"))
				return {{"status", "refused"}, {"added", 0},
				        {"message", QStringLiteral("Nothing added: line %1, Nope: Nothing on this device is named Nope.").arg(at + 1)}};
		QVariantList items;
		for (const auto& line : lines) {
			items.append(QVariantMap{{"path", line}, {"what", "a read of " + line}});
			if (this->items) {
				auto* row = new QStandardItem;
				row->setData(line, Qt::UserRole + 1);
				row->setData(QStringLiteral("read"), Qt::UserRole + 2);
				row->setData(QStringLiteral("Ready"), Qt::UserRole + 3);
				row->setData(false, Qt::UserRole + 4);
				row->setData(false, Qt::UserRole + 5);
				this->items->appendRow(row);
			}
		}
		const int first = count + 1;
		count += int(lines.size());
		// The provider's step (UR-1): one serial per addition, and its words.
		return {{"status", "ok"}, {"added", int(lines.size())}, {"items", items}, {"first", first},
		        {"serial", 100 + int(added.size())}, {"reads", int(lines.size())},
		        {"message", QStringLiteral("Added %1 items as items %2-%3: %1 reads").arg(lines.size()).arg(first).arg(count)}};
	}
};

QQuickItem* named(QQuickItem* root, const char* name)
{
	if (root->objectName() == QLatin1String(name) && root->isVisible())
		return root;
	for (auto* child : root->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}
QQuickItem* shown(QQuickItem* root, const char* name)
{
	auto* found = root ? named(root, name) : nullptr;
	if (!found)
		throw std::runtime_error(std::string("not shown: ") + name);
	return found;
}
QString textOf(QQuickItem* root, const char* name)
{
	return shown(root, name)->property("text").toString();
}
void shot(QQuickWindow* window, int argc, char** argv, const QString& name)
{
	if (argc < 2)
		return;
	QDir().mkpath(QString::fromLocal8Bit(argv[1]));
	CHECK(window->grabWindow().save(QDir(QString::fromLocal8Bit(argv[1])).filePath(name + QStringLiteral(".png"))));
}
void settle()
{
	QCoreApplication::processEvents();
	QTest::qWait(30);
	QCoreApplication::processEvents();
}
void typeText(QQuickWindow* window, const char* text, bool wait = true)
{
	for (const char* at = text; *at; ++at)
		QTest::keyClick(window, *at);
	if (wait)
		QTest::qWait(150);  // past the row's 80 ms settle
}
void key(QQuickWindow* window, Qt::Key k, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	QTest::keyClick(window, k, modifiers);
	settle();
}
QList<QQuickItem*> rowsOf(QQuickItem* list)
{
	QList<QQuickItem*> rows;
	for (auto* child : list->property("contentItem").value<QQuickItem*>()->childItems())
		if (child->objectName() == QLatin1String("batchRow") && child->isVisible())
			rows.append(child);
	std::sort(rows.begin(), rows.end(), [](QQuickItem* a, QQuickItem* b) { return a->y() < b->y(); });
	return rows;
}
void clearField(QQuickWindow* window)
{
	key(window, Qt::Key_A, Qt::ControlModifier);
	key(window, Qt::Key_Delete);
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	// Details shows each row's kind with KindIcon (a ToolIcon).
	telemetry::ux::registerQmlTypes();
	telemetry::ux::fakes::QmlObjectDetails::registerQml();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(text));
	});
	try {
		{
			QStandardItemModel items, responses;
			Calls calls;
			QQmlApplicationEngine engine;
			items.setItemRoleNames({{Qt::UserRole + 1, "name"}, {Qt::UserRole + 2, "operation"}, {Qt::UserRole + 3, "status"},
			                        {Qt::UserRole + 4, "hasValue"}, {Qt::UserRole + 5, "historical"}});
			calls.items = &items;
			// The Batch, a BatchList of the check's own: its edits go to Calls.
			telemetry::ux::fakes::FakeBatchList fake(&items);
			fake.setCanAdd(true);
			fake.setStatus(QStringLiteral("Executed at 14:02:11 - 2 of 2 done."));
			fake.onRemove = [&calls](int row) { return calls.remove(row); };
			fake.onMove = [&calls](int row, int delta) { return calls.move(row, delta); };
			fake.onMoveTo = [&calls](int row, int to) { return calls.moveTo(row, to); };
			fake.onCheck = [&calls](const QString& text) { return calls.check(text); };
			fake.onAdd = [&calls, &fake](const QStringList& lines) {
				const auto result = calls.addPaths(lines);
				fake.setCanExecute(fake.count() > 0);
				return result;
			};
			AddingDrops drops;
			drops.add = [&fake](const QStringList& paths) { return fake.addPaths(paths); };
			engine.rootContext()->setContextProperty(QStringLiteral("batchFake"), &fake);
			engine.rootContext()->setContextProperty(QStringLiteral("batchDrops"), &drops);
			engine.rootContext()->setContextProperty(QStringLiteral("batchAddItems"), &items);
			engine.rootContext()->setContextProperty(QStringLiteral("batchAddResponses"), &responses);
			engine.rootContext()->setContextProperty(QStringLiteral("batchAddCalls"), &calls);
			engine.load(QUrl(QStringLiteral("qrc:/BatchAdd.qml")));
			CHECK(!engine.rootObjects().isEmpty());
			auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
			CHECK(window && QTest::qWaitForWindowExposed(window));
			settle();
			auto* content = window->contentItem();
			// Folded, the row is not there; unfolded, it sits under the list.
			CHECK(!named(content, "batchAddRow"));
			CHECK(shown(content, "batchToggle")->setProperty("checked", true));
			settle();
			auto* row = shown(content, "batchAddRow");
			// Its own names, never the Watchlist's.
			CHECK(textOf(content, "batchAddRest") == QStringLiteral("Add a Field, Command or Service"));
			// No operation box, no "Add selected draft" (BA-4b).
			CHECK(!named(content, "batchOperation") && !named(content, "addBatchButton"));
			CHECK(!named(content, "watchAddRow") && !named(content, "watchAddRest"));
			CHECK(QMetaObject::invokeMethod(row, "begin"));
			settle();
			auto* field = shown(content, "batchAddField");
			CHECK(field->hasActiveFocus());

			// No completion source: typed text lists nothing and Enter adds nothing.
			QSignalSpy said(named(content, "batchAddRow"), SIGNAL(added(QString, bool, int)));
			typeText(window, "device.Vo");
			key(window, Qt::Key_Return);
			CHECK(calls.added.isEmpty() && said.count() == 0);
			clearField(window);
			// Pasted lines: one call, in order, said with the step it recorded (UR-1).
			QGuiApplication::clipboard()->setText(QStringLiteral("device.Voltage\ncommand control.Ping\n"));
			key(window, Qt::Key_V, Qt::ControlModifier);
			CHECK(calls.added.size() == 1 &&
			      calls.added.last() == QStringList({QStringLiteral("device.Voltage"), QStringLiteral("command control.Ping")}));
			CHECK(said.count() == 1 && said.first().at(1).toBool() && said.first().at(2).toInt() == 101);
			CHECK(textOf(content, "batchAddNotice") == QStringLiteral("Added 2 items as items 1-2: 2 reads"));
			CHECK(field->property("text").toString().isEmpty() && field->hasActiveFocus());
			const auto noticeQuiet = shown(content, "batchAddNotice")->property("color");
			CHECK(!named(content, "batchAddNoticeGlyph"));
			// The item just added is the current one, its row saying it.
			auto* list = shown(content, "batchList");
			CHECK(list->property("count").toInt() == calls.count &&
			      list->property("currentIndex").toInt() == list->property("count").toInt() - 1);
			for (int more = 0; more < 4; ++more) {
				QGuiApplication::clipboard()->setText(QStringLiteral("device.Voltage\nmeasure.Voltage"));
				key(window, Qt::Key_V, Qt::ControlModifier);
			}
			CHECK(calls.added.size() == 5 && calls.count == 10);
			shot(window, argc, argv, QStringLiteral("batch-add-added-760"));
			// A refused paste: nothing added, the line named, in the error colour
			// with the glyph.
			QGuiApplication::clipboard()->setText(QStringLiteral("device.Voltage\nNope\n"));
			key(window, Qt::Key_V, Qt::ControlModifier);
			CHECK(textOf(content, "batchAddNotice") ==
			      QStringLiteral("Nothing added: line 2, Nope: Nothing on this device is named Nope."));
			CHECK(shown(content, "batchAddNotice")->property("color") != noticeQuiet && named(content, "batchAddNoticeGlyph"));
			CHECK(calls.count == 10);
			// Escape on an empty field: back to the list, never a hidden field.
			key(window, Qt::Key_Escape);
			CHECK(!field->hasActiveFocus() && shown(content, "batchList")->hasActiveFocus());
			// Down from the last item comes back to the row.
			key(window, Qt::Key_Down);
			CHECK(field->hasActiveFocus());

			// BA-4c. The rows have no Up, Down or Remove buttons; the current
			// one shows its menu and Remove.
			CHECK(!named(content, "moveBatchUpButton") && !named(content, "moveBatchDownButton"));
			list->setProperty("currentIndex", 1);
			list->forceActiveFocus();
			settle();
			CHECK(shown(content, "batchRowMenuButton") && shown(content, "removeBatchButton"));
			// Delete removes the current item; Alt+Up and Alt+Down move it.
			key(window, Qt::Key_Delete);
			CHECK(calls.removed == QList<int>({1}));
			key(window, Qt::Key_Up, Qt::AltModifier);
			key(window, Qt::Key_Down, Qt::AltModifier);
			CHECK(calls.moved == QStringList({QStringLiteral("1:-1"), QStringLiteral("1:1")}));
			// Shift+F10: the row's menu - move, Read | Write, remove.
			key(window, Qt::Key_F10, Qt::ShiftModifier);
			auto* menu = window->findChild<QObject*>(QStringLiteral("batchRowMenu"));
			// Fourteen on show with "Execute from here" and its rule (BA-5),
			// Duplicate (BA-7) and Copy path (NT-1); a host's list without
			// executeBatchFrom has it off. A list has nothing to fold, so what
			// every tree's menu ends with is not among them.
			CHECK(menu && menu->property("visible").toBool());
			int onShow = 0;
			for (int i = 0; i < menu->property("count").toInt(); ++i) {
				QQuickItem* item = nullptr;
				QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
				onShow += item && item->isVisible() && item->height() > 0;
			}
			CHECK(onShow == 14);
			auto* copyPath = window->findChild<QObject*>(QStringLiteral("batchMenuCopyPath"));
			CHECK(copyPath && copyPath->property("enabled").toBool());
			auto* executeFrom = window->findChild<QObject*>(QStringLiteral("batchMenuExecuteFrom"));
			CHECK(executeFrom && !executeFrom->property("enabled").toBool());
			auto* duplicate = window->findChild<QObject*>(QStringLiteral("batchMenuDuplicate"));
			CHECK(duplicate && duplicate->property("enabled").toBool());
			shot(window, argc, argv, QStringLiteral("batch-row-menu-760"));
			key(window, Qt::Key_Escape);
			CHECK(!menu->property("visible").toBool());
			// Paths dropped on the list: added as the row adds them, said on its line.
			auto* drop = window->findChild<QObject*>(QStringLiteral("batchDrop"));
			CHECK(drop && drop->property("keys").toStringList() == QStringList({QStringLiteral("application/x-telemetry-paths")}));
			QVariant dropped;
			CHECK(QMetaObject::invokeMethod(shown(content, "batchAddPanel"), "dropPaths", Q_RETURN_ARG(QVariant, dropped),
			                                Q_ARG(QVariant, QVariant(QStringList({QStringLiteral("device.Voltage"),
			                                                                      QStringLiteral("measure.Voltage")})))));
			settle();
			CHECK(dropped.toBool() && calls.added.last() == QStringList({QStringLiteral("device.Voltage"), QStringLiteral("measure.Voltage")}));
			CHECK(textOf(content, "batchAddNotice") == QStringLiteral("Added 2 items as items 11-12: 2 reads"));
			settle();

			// BA-4c. One line per item, Type.rowHeight tall: the number, the
			// kind in its own column, the line and the outcome.
			const int rowHeight = window->property("rowHeight").toInt();
			CHECK(rowHeight > 0 && list->property("count").toInt() == 12);
			QList<QQuickItem*> rows;
			for (auto* child : list->property("contentItem").value<QQuickItem*>()->childItems())
				if (child->objectName() == QLatin1String("batchRow") && child->isVisible())
					rows.append(child);
			std::sort(rows.begin(), rows.end(), [](QQuickItem* a, QQuickItem* b) { return a->y() < b->y(); });
			CHECK(rows.size() == 12);
			qreal kindX = -1;
			for (int at = 0; at < rows.size(); ++at) {
				CHECK(qRound(rows[at]->height()) == rowHeight && qRound(rows[at]->y()) == at * rowHeight);
				CHECK(textOf(rows[at], "batchRowNumber") == QString::number(at + 1));
				auto* kind = shown(rows[at], "batchRowKind");
				// The glyph and the verb (DD-2).
				CHECK(kind->property("text").toString() == QStringLiteral("Read"));
				CHECK(shown(kind, "batchRowGlyph")->property("kind").toString() == QStringLiteral("value"));
				const auto x = kind->mapToItem(list, QPointF()).x();
				CHECK(kindX < 0 || qFuzzyCompare(kindX + 1, x + 1));
				kindX = x;
				// The line after the kind, on the same line.
				auto* lineItem = shown(rows[at], "batchRowName");
				CHECK(lineItem->mapToItem(list, QPointF()).x() > x + kind->width());
				CHECK(qRound(lineItem->height()) == rowHeight);
			}
			CHECK(textOf(rows[0], "batchRowName") == QStringLiteral("device.Voltage"));
			// The header: the fold with the count - no "of 32": a Batch runs as
			// transfers (BA-5), and a host's list with one says only its items -
			// Clear flat at the left, Execute Batch the accent at the right.
			auto* toggle = shown(content, "batchToggle");
			CHECK((toggle->property("countText").toString().endsWith(QStringLiteral(" items")) ||
			       toggle->property("countText").toString().endsWith(QStringLiteral(" item"))) &&
			      !toggle->property("countText").toString().contains(QStringLiteral(" of ")));
			auto* clear = shown(content, "clearBatchButton");
			auto* execute = shown(content, "executeBatchButton");
			CHECK(clear->property("flat").toBool() && !execute->property("flat").toBool());
			CHECK(execute->property("text").toString() == QStringLiteral("Execute Batch"));
			const auto clearX = clear->mapToItem(content, QPointF()).x();
			const auto executeRight = execute->mapToItem(content, QPointF(execute->width(), 0)).x();
			CHECK(toggle->mapToItem(content, QPointF()).x() < clearX);
			CHECK(clearX + clear->width() < execute->mapToItem(content, QPointF()).x());
			CHECK(executeRight > content->width() - 40);
			const auto palette = execute->property("palette").value<QObject*>();
			CHECK(palette && palette->property("button").value<QColor>() == window->property("accent").value<QColor>());
			shot(window, argc, argv, QStringLiteral("batch-rows-760"));

			// Drag to reorder: a 2 px accent line where the item would land,
			// one move on release.
			const auto centre = [&](int at) {
				return rows[at]->mapToScene(QPointF(rows[at]->width() / 2, rowHeight / 2.0)).toPoint();
			};
			auto* moveLine = window->findChild<QQuickItem*>(QStringLiteral("batchMoveLine"));
			CHECK(moveLine && !moveLine->isVisible());
			QPoint at = centre(0);
			QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at);
			for (int step = 0; step < 16; ++step) {
				at.ry() += (2 * rowHeight + rowHeight / 2) / 16 + 1;
				QTest::mouseMove(window, at);
				QTest::qWait(5);
			}
			settle();
			CHECK(moveLine->isVisible() && qRound(moveLine->height()) == 2);
			CHECK(qAbs(moveLine->y() - 3 * rowHeight) <= 1);
			QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at);
			settle();
			CHECK(calls.movedTo == QStringList({QStringLiteral("0>2")}));
			CHECK(!moveLine->isVisible() && list->property("currentIndex").toInt() == 2);
			// Upwards, the item lands above the row it is dropped on.
			at = centre(4);
			QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at);
			for (int step = 0; step < 16; ++step) {
				at.ry() -= (3 * rowHeight) / 16 + 1;
				QTest::mouseMove(window, at);
				QTest::qWait(5);
			}
			settle();
			QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at);
			settle();
			CHECK(calls.movedTo.size() == 2 && calls.movedTo.last() == QStringLiteral("4>1"));
			// A drop back where it was moves nothing.
			at = centre(3);
			QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at);
			for (int step = 0; step < 4; ++step) {
				at.ry() += 4;
				QTest::mouseMove(window, at);
				QTest::qWait(5);
			}
			for (int step = 0; step < 4; ++step) {
				at.ry() -= 4;
				QTest::mouseMove(window, at);
				QTest::qWait(5);
			}
			QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at);
			settle();
			CHECK(calls.movedTo.size() == 2 && !moveLine->isVisible());
			// The drop of paths from other panels is still the list's.
			CHECK(drop->property("keys").toStringList() == QStringList({QStringLiteral("application/x-telemetry-paths")}));
			// The status line: muted, in the warning colour when it asks for attention.
			auto* status = shown(content, "batchOutcomeLabel");
			CHECK(status->property("text").toString() == QStringLiteral("Executed at 14:02:11 - 2 of 2 done."));
			const auto mutedStatus = status->property("color");
			fake.setStatus(fake.status(), true);
			settle();
			CHECK(status->property("color") != mutedStatus);
			fake.setStatus(fake.status(), false);
			// Back to the row for the checks that follow.
			CHECK(QMetaObject::invokeMethod(row, "begin"));
			settle();

			// While the Batch runs the row is off.
			fake.setPending(true);
			settle();
			CHECK(!row->isEnabled());
			// The reply in: the field takes the keys back.
			fake.setPending(false);
			settle();
			CHECK(row->isEnabled() && field->hasActiveFocus());

			// A click away never adds (WL-10b): a stray click must not schedule a
			// Command. The text stays for Enter; Escape empties the field.
			const int before = int(calls.added.size());
			const auto clickAway = [&]() {
				auto* first = rowsOf(list).value(0);
				CHECK(first);
				QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
				                  first->mapToScene(QPointF(first->width() * 0.6, first->height() / 2)).toPoint());
				settle();
			};
			typeText(window, "device.Voltage");
			clickAway();
			CHECK(!field->hasActiveFocus() && calls.added.size() == before);
			CHECK(field->property("text").toString() == QStringLiteral("device.Voltage"));
			shot(window, argc, argv, QStringLiteral("batch-add-left-760"));
			CHECK(QMetaObject::invokeMethod(row, "begin"));
			settle();
			key(window, Qt::Key_Escape);
			if (field->hasActiveFocus())
				key(window, Qt::Key_Escape);
			CHECK(!field->hasActiveFocus() && field->property("text").toString().isEmpty());
			CHECK(calls.added.size() == before);
			// DD-3: rows dropped from the Device tree are selected and revealed: the new last row
			// is current, with no TypeError from the drop's deferred step.
			{
				const int warned = warnings;
				const int rowsBefore = list->property("count").toInt();
				list->setProperty("currentIndex", 0);
				QVariant ok;
				CHECK(QMetaObject::invokeMethod(window, "dropFromTree", Q_RETURN_ARG(QVariant, ok)));
				settle();
				CHECK(ok.toBool() && list->property("count").toInt() == rowsBefore + 2);
				CHECK(list->property("currentIndex").toInt() == rowsBefore + 1);
				CHECK(warnings == warned);
			}
			window->close();
		}
		settle();
		CHECK(warnings == 0);
		qInfo().noquote() << QStringLiteral("Batch add checks=%1 warnings=%2").arg(checks).arg(warnings);
		return 0;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Batch add failure: %s\n", error.what());
		return 1;
	}
}
#include "BatchAdd.moc"
