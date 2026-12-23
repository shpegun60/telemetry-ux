// The Batch over a list of a program's own (UX-4e): a BatchList whose items are
// a plain item model with the roles the panel reads, driven through its items,
// its selection, Execute and what the run says - and nothing else: no provider,
// no session, no protocol, no "+" row (the list adds nothing), no Details pane
// (it names no item object). MIT.
#include "../support/PlotBatchFakes.hpp"
#include "../support/PressUnderChecks.hpp"
#include <Telemetry/UX/QmlTypes.hpp>
#include <QtCore/QDir>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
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
#include <stdexcept>
#include <string>

namespace {
int checks = 0, warnings = 0;
void check(bool condition, const char* expression, int line)
{
	++checks;
	if (!condition)
		throw std::runtime_error(std::string(expression) + " (line " + std::to_string(line) + ")");
}
#define CHECK(x) check(bool(x), #x, __LINE__)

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
	auto* found = named(root, name);
	if (!found)
		throw std::runtime_error(std::string("not shown: ") + name);
	return found;
}
QList<QQuickItem*> all(QQuickItem* root, const char* name)
{
	QList<QQuickItem*> out;
	if (root->objectName() == QLatin1String(name) && root->isVisible())
		out.push_back(root);
	for (auto* child : root->childItems())
		out += all(child, name);
	std::sort(out.begin(), out.end(), [](QQuickItem* a, QQuickItem* b) { return a->mapToScene(QPointF()).y() < b->mapToScene(QPointF()).y(); });
	return out;
}
QString textOf(QQuickItem* root, const char* name)
{
	return shown(root, name)->property("text").toString();
}
void settle(int milliseconds = 60)
{
	QCoreApplication::processEvents();
	QTest::qWait(milliseconds);
	QCoreApplication::processEvents();
}
// The rows the list shows, top to bottom.
QList<QQuickItem*> rows(QQuickItem* content)
{
	return all(content, "batchRow");
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	telemetry::ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(text));
	});
	try {
		// The items: only the roles the panel requires, and the words of a run.
		QStandardItemModel items;
		items.setItemRoleNames({{Qt::UserRole + 1, "name"}, {Qt::UserRole + 2, "operation"}, {Qt::UserRole + 3, "status"},
		                        {Qt::UserRole + 4, "hasValue"}, {Qt::UserRole + 5, "historical"}, {Qt::UserRole + 6, "outcome"},
		                        {Qt::UserRole + 7, "line"}});
		const auto add = [&items](const char* name, const char* operation, const char* line) {
			auto* row = new QStandardItem;
			row->setData(QString::fromLatin1(name), Qt::UserRole + 1);
			row->setData(QString::fromLatin1(operation), Qt::UserRole + 2);
			row->setData(QStringLiteral("Draft"), Qt::UserRole + 3);
			row->setData(false, Qt::UserRole + 4);
			row->setData(false, Qt::UserRole + 5);
			row->setData(QStringLiteral("–"), Qt::UserRole + 6);
			row->setData(QString::fromLatin1(line), Qt::UserRole + 7);
			items.appendRow(row);
		};
		add("plant/Gain", "write", "3");
		add("plant/Reset", "command", "");
		add("plant/Voltage", "read", "");
		telemetry::ux::fakes::FakeBatchList list(&items);
		list.setStatus(QString{});
		list.setCanExecute(true);

		QQmlApplicationEngine engine;
		engine.rootContext()->setContextProperty(QStringLiteral("ownList"), &list);
		engine.load(QUrl(QStringLiteral("qrc:/IndependentBatch.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		CHECK(window && QTest::qWaitForWindowExposed(window));
		settle();
		auto* content = window->contentItem();
		auto* panel = window->findChild<QObject*>(QStringLiteral("ownBatch"));
		CHECK(panel);
		CHECK(!panel->property("provider").isValid() || panel->property("provider").isNull());
		CHECK(panel->property("batch").value<QObject*>() == &list);

		// The items: three rows, each saying what it does, in order.
		CHECK(shown(content, "batchToggle")->setProperty("checked", true));
		settle();
		const auto lines = rows(content);
		CHECK(lines.size() == 3);
		CHECK(textOf(lines[0], "batchRowName") == QStringLiteral("plant/Gain = 3") &&
		      textOf(lines[1], "batchRowName") == QStringLiteral("plant/Reset") &&
		      textOf(lines[2], "batchRowName") == QStringLiteral("plant/Voltage"));
		CHECK(textOf(lines[0], "batchRowVerb") == QStringLiteral("Write") && textOf(lines[1], "batchRowVerb") == QStringLiteral("Execute") &&
		      textOf(lines[2], "batchRowVerb") == QStringLiteral("Read"));
		CHECK(textOf(lines[0], "batchRowValues") == QStringLiteral("= 3"));
		CHECK(shown(content, "batchToggle")->property("countText").toString() == QStringLiteral("3 items"));
		// Nothing is added by this list: no "+" row; and it names no item
		// object, so the panel has no pane for one.
		CHECK(!named(content, "batchAddRow") && !named(content, "batchAddRest") && !named(content, "batchItemPane"));
		// The status line says what to do until a run has said more.
		CHECK(textOf(content, "batchStatus") .isEmpty() || shown(content, "batchOutcomeLabel")->property("text").toString().startsWith(QStringLiteral("Not executed")));

		// A window's button over the rows or the titles gets its click, and no
		// row is carried off under it.
		CHECK(press_under::clicked(window, lines[1]));
		CHECK(press_under::clicked(window, shown(content, "batchListColumnHeader")));

		// Select: the list asks its own list, and follows the list's choice.
		auto* view = shown(content, "batchList");
		CHECK(view->setProperty("currentIndex", 1));
		settle();
		CHECK(!list.selected.isEmpty() && list.selected.last() == 1 && list.selection() == 1);
		list.setSelection(2);
		settle();
		CHECK(view->property("currentIndex").toInt() == 2);

		// Execute: one call; while it runs the button says so and is off, the
		// rows keep their places; the run's words are the status line, with the
		// attention glyph when the list asks for it, and each row's outcome.
		auto* execute = shown(content, "executeBatchButton");
		CHECK(execute->isEnabled() && execute->property("text").toString() == QStringLiteral("Execute Batch"));
		list.onExecute = [&list] { list.setPending(true); };
		CHECK(QMetaObject::invokeMethod(execute, "clicked"));
		settle();
		CHECK(list.executed == 1 && execute->property("text").toString() == QStringLiteral("Sending…") && !execute->isEnabled());
		CHECK(shown(content, "batchProgress")->property("running").toBool());
		QSignalSpy finished(&list, &telemetry::ux::BatchList::finished);
		const QStringList done{QStringLiteral("written"), QStringLiteral("executed"), QStringLiteral("3.31")};
		for (int at = 0; at < done.size(); ++at)
			items.item(at)->setData(done[at], Qt::UserRole + 6);
		list.finish(QStringLiteral("Executed 14:02:11 · 3 of 3 done"));
		settle();
		CHECK(finished.count() == 1 && execute->property("text").toString() == QStringLiteral("Execute Batch") && execute->isEnabled());
		CHECK(!shown(content, "batchProgress")->property("running").toBool());
		CHECK(textOf(content, "batchOutcomeLabel") == QStringLiteral("Executed 14:02:11 · 3 of 3 done") && !named(content, "batchStatusGlyph"));
		const auto outcomes = all(content, "batchRowOutcome");
		CHECK(outcomes.size() == 3 && outcomes[0]->property("text").toString() == QStringLiteral("written") &&
		      outcomes[2]->property("text").toString() == QStringLiteral("3.31"));
		// A run that stopped needs the eye: the glyph, and "Execute from" there.
		list.setStatus(QStringLiteral("Stopped at item 2: refused"), true);
		list.setResumeFrom(2);
		settle();
		CHECK(shown(content, "batchStatusGlyph") && shown(content, "batchResume"));
		CHECK(QMetaObject::invokeMethod(shown(content, "batchResume"), "clicked"));
		CHECK(list.executedFrom == QList<int>({1}));
		list.setResumeFrom(0);
		list.setStatus(QStringLiteral("Executed 14:02:11 · 3 of 3 done"));
		settle();
		// Nothing to send: Execute is off.
		list.setCanExecute(false);
		settle();
		CHECK(!execute->isEnabled());
		list.setCanExecute(true);
		settle();

		// Clear and Remove are the list's own calls.
		CHECK(QMetaObject::invokeMethod(shown(content, "clearBatchButton"), "clicked"));
		CHECK(list.cleared == 1);
		view->setProperty("currentIndex", 0);
		view->forceActiveFocus();
		settle();
		QTest::keyClick(window, Qt::Key_Delete);
		CHECK(list.removed == QList<int>({0}));
		// Changes off or the source busy: the list's say, the panel obeys.
		list.setBusy(true);
		settle();
		CHECK(!shown(content, "clearBatchButton")->isEnabled());
		// The Delete key obeys it as the button and the menu do: the item stays.
		view->forceActiveFocus();
		QTest::keyClick(window, Qt::Key_Delete);
		CHECK(list.removed == QList<int>({0}));
		list.setBusy(false);
		settle();
		if (argc > 1) {
			QDir().mkpath(QString::fromLocal8Bit(argv[1]));
			CHECK(window->grabWindow().save(QDir(QString::fromLocal8Bit(argv[1])).filePath(QStringLiteral("independent-batch-760.png"))));
		}

		// "+": a list that adds by path and has no completion source - a path
		// typed and Enter go to its own check and addPaths.
		{
			QStringList asked;
			list.onCheck = [](const QString& text) {
				return QVariantMap{{QStringLiteral("status"), QStringLiteral("adds")}, {QStringLiteral("words"), QStringLiteral("Adds ") + text}};
			};
			list.onAdd = [&](const QStringList& lines) {
				asked << lines;
				add("plant/Typed", "read", "");
				list.setCount(items.rowCount());
				return QVariantMap{{QStringLiteral("status"), QStringLiteral("ok")}, {QStringLiteral("added"), 1},
				                   {QStringLiteral("message"), QStringLiteral("Added plant/Typed")}};
			};
			list.setCanAdd(true);
			settle();
			auto* row = shown(content, "batchAddRow");
			CHECK(QMetaObject::invokeMethod(row, "begin"));
			settle();
			CHECK(shown(content, "batchAddField")->hasActiveFocus());
			for (const QChar letter : QStringLiteral("plant/Typed"))
				QTest::keyClick(window, letter.toLatin1());
			settle(300);
			QTest::keyClick(window, Qt::Key_Return);
			settle(100);
			CHECK(asked == QStringList{QStringLiteral("plant/Typed")});
			list.onAdd = nullptr;
			list.onCheck = nullptr;
			list.setCanAdd(false);
			settle();
		}

		// A list with nothing in it and no run: the panel is its empty self.
		list.onExecute = nullptr;
		items.clear();
		list.setCanExecute(false);
		list.setCount(0);
		settle();
		CHECK(rows(content).isEmpty() && !shown(content, "executeBatchButton")->isEnabled());
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Independent batch FAILED after %d checks: %s\n", checks, error.what());
		return 1;
	}
	std::printf("Independent batch checks=%d warnings=%d\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}
