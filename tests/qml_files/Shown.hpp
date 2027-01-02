// A program's window with the panels of the files in it, and what a person does there. No window on the desktop, no mouse and
// no key of this computer's. TELEMETRY_SHOTS names a folder for the pictures. MIT.
#ifndef TELEMETRY_TESTS_FILES_SHOWN_HPP
#define TELEMETRY_TESTS_FILES_SHOWN_HPP
#pragma once
#include "Checks.hpp"
#include <Telemetry/UX/EventLog.hpp>
#include <Telemetry/UX/FileContent.hpp>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QStyleHints>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExpression>
#include <algorithm>

namespace files {
inline const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS");
inline const QString descriptor = QStringLiteral("/telemetry/descriptor.bin");
inline const QString row = QStringLiteral("    RowLayout { id: pair; anchors.fill: parent; spacing: 0; TelemetryFilesPanel { files: dev.files } TelemetryFilesTabs { files: dev.files } }");
inline const QString tabsAlone = QStringLiteral("    TelemetryFilesTabs { files: dev.files; anchors.fill: parent }");
inline const QString listAlone = QStringLiteral("    TelemetryFilesPanel { files: dev.files; anchors.fill: parent }");
inline const QString stacked = QStringLiteral("    ColumnLayout { anchors.fill: parent; spacing: 0; TelemetryFilesPanel { id: list; files: dev.files; Layout.preferredHeight: 230 } TelemetryFilesTabs { files: dev.files } }");

// A program's window over the thermostat with `body` in it, connected unless it is told otherwise.
struct Shown {
	QTemporaryDir dir;
	Address address;
	QQmlEngine engine;
	QStringList warned;
	std::unique_ptr<QObject> root;
	QQuickWindow* window = nullptr;
	telemetry::ux::TelemetrySession* session = nullptr;
	telemetry::ux::TelemetryFiles* files = nullptr;

	struct With {
		int width = 1200, height = 480;
		const char* type = "TelemetryWindow";
		Who who = Who::Kitchen;
		bool connects = true;
		// Of the session, "files.folder: ''".
		QString more{};
		double body = 0;
	};
	explicit Shown(const QString& body) : Shown(body, With{}) {}
	Shown(const QString& body, const With& with) : address(with.who)
	{
		engine.setOutputWarningsToStandardError(false);
		QObject::connect(&engine, &QQmlEngine::warnings, &engine, [this](const QList<QQmlError>& all) {
			for (const auto& each : all)
				warned << each.toString();
		});
		QQmlComponent component(&engine);
		component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry
import Telemetry.UX
%1 {
    id: root; width: %2; height: %3; visible: true
    property var told: []
    TelemetrySession { id: dev; objectName: "session"; host: "127.0.0.1"; port: %4; files.folder: "%5"; %6 }
%7
})")
		                      .arg(QLatin1String(with.type)).arg(with.width).arg(with.height).arg(address.port())
		                      .arg(with.more.contains(QStringLiteral("files.folder")) ? QStringLiteral("x") : dir.filePath(QStringLiteral("devices")), with.more, body)
		                      .replace(QStringLiteral("files.folder: \"x\"; "), QString())
		                      .toUtf8(),
		                  QUrl(QStringLiteral("file:///Own.qml")));
		if (component.isReady())
			root.reset(component.create());
		if (!root)
			std::printf("%s\n", qPrintable(component.errorString()));
		CHECK(root);
		window = qobject_cast<QQuickWindow*>(root.get());
		session = root->findChild<telemetry::ux::TelemetrySession*>(QStringLiteral("session"));
		CHECK(window && session && QTest::qWaitForWindowExposed(window));
		window->requestActivate();
		files = session->files();
		if (with.body > 0)
			run(QStringLiteral("Type.body = %1").arg(with.body));
		if (with.connects)
			connects();
		checks::calm(window);
	}
	~Shown()
	{
		if (!warned.isEmpty() && !expected)
			std::printf("  warned: %s\n", qPrintable(warned.join(QLatin1Char('\n'))));
	}
	bool expected = false;
	bool quiet() const { return warned.isEmpty(); }
	void connects()
	{
		CHECK(files::connects(*session));
		// The list, where somebody has it on show.
		CHECK(await([&] { return !item("deviceFilesTree") || !files->list()->loading(); }));
		checks::calm(window);
	}
	bool idle()
	{
		const bool done = files::idle(*files);
		checks::calm(window);
		return done;
	}

	QQuickItem* item(const char* name) const { return checks::visual(window->contentItem(), name); }
	QList<QQuickItem*> items(const char* name) const
	{
		QList<QQuickItem*> out;
		const std::function<void(QQuickItem*)> walk = [&](QQuickItem* at) {
			if (!at->isVisible())
				return;
			if (at->objectName() == QLatin1String(name))
				out << at;
			for (auto* each : at->childItems())
				walk(each);
		};
		walk(window->contentItem());
		std::sort(out.begin(), out.end(), [](QQuickItem* one, QQuickItem* other) {
			const auto a = one->mapToScene(QPointF{}), b = other->mapToScene(QPointF{});
			return a.y() < b.y() || (a.y() == b.y() && a.x() < b.x());
		});
		return out;
	}
	QString text(const char* name, const char* property = "text") const
	{
		auto* found = item(name);
		return found ? found->property(property).toString() : QString{};
	}
	// A menu has a window of its own; the desktop gives the keys back to this one when that goes, and nobody does here.
	QWindow* awake() const
	{
		auto* now = QGuiApplication::focusWindow();
		if (now && now != window && now->isVisible())
			return now;
		if (now != window) {
			window->requestActivate();
			CHECK(await([&] { return QGuiApplication::focusWindow() == window; }));
			QTest::qWait(30);
			checks::calm(window);
		}
		return window;
	}
	void press(QQuickItem* on, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers with = {}, bool twice = false) const
	{
		CHECK(on);
		awake();
		const auto at = on->mapToScene(QPointF(on->width() / 2, std::min(on->height() / 2, 12.0))).toPoint();
		if (twice)
			QTest::mouseDClick(window, button, with, at);
		else
			QTest::mouseClick(window, button, with, at);
		QTest::qWait(1);
		checks::calm(window);
	}
	void click(const char* name) const
	{
		checks::calm(window);
		// A question takes no press for as long as a double click takes.
		if (qstrncmp(name, "filesQuestion", 13) == 0)
			QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 20);
		press(item(name));
	}
	void key(Qt::Key key, Qt::KeyboardModifiers with = {}) const
	{
		QTest::keyClick(awake(), key, with);
		checks::calm(window);
	}
	// A row of the list by its path; a double click on it is what opens a file.
	QQuickItem* listed(const QString& path) const
	{
		auto* tree = item("deviceFilesTree");
		const auto at = files->list()->indexOfPath(path);
		if (!tree || !at.isValid()) {
			std::printf("  the device does not list %s\n", qPrintable(path));
			return nullptr;
		}
		int row = -1;
		QMetaObject::invokeMethod(tree, "rowAtIndex", Q_RETURN_ARG(int, row), Q_ARG(QModelIndex, at));
		if (row < 0) {
			std::printf("  not in the list: %s\n", qPrintable(path));
			return nullptr;
		}
		QQmlExpression(qmlContext(tree), tree, QStringLiteral("positionViewAtRow(%1, TableView.Contain)").arg(row)).evaluate();
		checks::calm(window);
		for (auto* each : items("deviceFileRow"))
			if (auto* model = files->list(); model->pathAt(each->property("sourceIndex").toModelIndex()) == path)
				return each;
		std::printf("  not to be seen: %s, row %d of", qPrintable(path), row);
		for (auto* each : items("deviceFileRow"))
			std::printf(" %s", qPrintable(files->list()->pathAt(each->property("sourceIndex").toModelIndex())));
		std::printf("\n");
		return nullptr;
	}
	void open(const QString& path)
	{
		press(listed(path), Qt::LeftButton, {}, true);
		CHECK(await([&] { return fileShown() && fileShown()->devicePath() == path; }) && idle());
	}
	QList<QQuickItem*> tabs() const { return items("fileTab"); }
	QStringList tabNames() const
	{
		QStringList out;
		for (auto* each : tabs())
			out << (each->property("text").toString() + QLatin1Char(' ') + each->property("suffix").toString()).trimmed();
		return out;
	}
	QQuickItem* tab(const QString& name) const
	{
		const auto all = tabs();
		const auto at = tabNames().indexOf(name);
		return at < 0 ? nullptr : all[at];
	}
	QQuickItem* viewer() const { return item("fileTabsViewer"); }
	telemetry::ux::FileContent* fileShown() const { return viewer() ? viewer()->property("content").value<telemetry::ux::FileContent*>() : nullptr; }
	QVariant run(const QString& script) const
	{
		QQmlExpression expression(qmlContext(root.get()), root.get(), script);
		bool undefined = false;
		const auto out = expression.evaluate(&undefined);
		if (expression.hasError())
			std::printf("  %s\n", qPrintable(expression.error().toString()));
		CHECK(!expression.hasError());
		checks::calm(window);
		return out;
	}
	bool keysIn(const QQuickItem* in) const
	{
		for (auto* at = window->activeFocusItem(); at; at = at->parentItem())
			if (at == in)
				return true;
		return false;
	}
	bool keysIn(const char* name) const { return keysIn(item(name)); }
	QString copyOf(const QString& path) const { return dir.filePath(QStringLiteral("devices/") + folderOf(Who::Kitchen) + path); }
	QString latestOf(const QString& path) const { return copyOf(QStringLiteral("/device versions/latest") + path); }

	void where() const
	{
		std::printf("  the keys:");
		for (auto* at = window->activeFocusItem(); at; at = at->parentItem())
			std::printf(" %s%s", at->metaObject()->className(), at->objectName().isEmpty() ? "" : qPrintable(QLatin1Char('(') + at->objectName() + QLatin1Char(')')));
		std::printf(", active %d\n", window->isActive());
	}
	// The tab with the mark, the file that is shown, the keys and the choice in the list are one file; "" is the list.
	bool one(const QString& path, bool keysOnTabs = false)
	{
		awake();
		QString why;
		const bool so = await([&] {
			QQuickItem* front = nullptr;
			int marks = 0;
			for (auto* each : tabs() + items("tabFiles"))
				if (checks::visual(each, "fileTabMark")) {
					++marks;
					front = each;
				}
			if (marks != 1 || !front->property("front").toBool())
				return why = QStringLiteral("%1 marks").arg(marks), false;
			const auto marked = front->objectName() == QStringLiteral("tabFiles") ? QString() : front->property("devicePath").toString();
			if (marked != path)
				return why = QStringLiteral("the mark is on ") + marked, false;
			if (items("fileTabsViewer").size() != (path.isEmpty() ? 0 : 1) || (!path.isEmpty() && fileShown()->devicePath() != path))
				return why = QStringLiteral("shown is ") + (fileShown() ? fileShown()->devicePath() : QStringLiteral("nothing")), false;
			if (!(keysOnTabs ? keysIn(front) : keysIn(path.isEmpty() ? item("filesList") : viewer())))
				return why = QStringLiteral("the keys are in ") + (window->activeFocusItem() ? window->activeFocusItem()->objectName() + QLatin1String(window->activeFocusItem()->metaObject()->className()) : QStringLiteral("nothing")), false;
			if (!window->activeFocusItem()->isVisible())
				return why = QStringLiteral("the keys are in what nobody sees: ") + window->activeFocusItem()->objectName(), false;
			if (!path.isEmpty() && files->list()->available() && files->list()->selectedPaths() != QStringList{path})
				return why = QStringLiteral("the list has ") + files->list()->selectedPaths().join(QLatin1Char(' ')), false;
			return true;
		}, 3000);
		checks::calm(window);
		if (!so)
			where();
		if (!so)
			std::printf("  %s: %s\n", qPrintable(path.isEmpty() ? QStringLiteral("the list") : path), qPrintable(why));
		return so;
	}
	void size(int width, int height) const
	{
		window->resize(width, height);
		CHECK(await([&] { return window->width() == width && window->height() == height; }));
		checks::calm(window);
	}
	void picture(const QString& name) const
	{
		if (!shots.isEmpty())
			CHECK(window->grabWindow().save(shots + QLatin1Char('/') + name + QStringLiteral(".png")));
	}
	// The desktop's window for a place, answered as a person would.
	void chooses(const char* dialog, const char* property, const QString& place)
	{
		auto* asks = root->findChild<QObject*>(QLatin1String(dialog));
		for (auto* each : root->findChildren<QObject*>(QLatin1String(dialog)))
			if (each->property("visible").toBool())
				asks = each;
		CHECK(asks && await([&] { return asks->property("visible").toBool(); }, 3000));
		asks->setProperty(property, QUrl::fromLocalFile(place));
		QMetaObject::invokeMethod(asks, "close");
		checks::calm(window);
		QMetaObject::invokeMethod(asks, "accepted");
		QTest::qWait(1);
		awake();
		checks::calm(window);
	}
	QObject* menu(const char* name) const
	{
		for (auto* each : root->findChildren<QObject*>(QLatin1String(name)))
			if (each->property("opened").toBool())
				return each;
		return nullptr;
	}
	// The items of an open menu that can be seen, with the brackets' words.
	QStringList menuItems(const char* name) const
	{
		QStringList out;
		auto* open = menu(name);
		CHECK(open);
		for (int at = 0; at < open->property("count").toInt(); ++at) {
			QQuickItem* each = nullptr;
			QMetaObject::invokeMethod(open, "itemAt", Q_RETURN_ARG(QQuickItem*, each), Q_ARG(int, at));
			if (each && each->isVisible() && each->height() > 0 && !each->property("text").toString().isEmpty())
				out << each->property("text").toString().remove(QLatin1Char('&')).section(QLatin1Char('\t'), 0, 0);
		}
		return out;
	}
	void picks(const char* name, const char* item_) const
	{
		auto* open = menu(name);
		CHECK(open);
		auto* each = root->findChild<QObject*>(QLatin1String(item_));
		CHECK(each && each->property("enabled").toBool());
		QMetaObject::invokeMethod(open, "close");
		QMetaObject::invokeMethod(each, "triggered");
		QTest::qWait(30);
		checks::calm(window);
	}
	QStringList logged() const
	{
		QStringList out;
		auto* lines = session->log()->lines();
		for (int at = 0; at < lines->count(); ++at)
			out << lines->index(at).data(telemetry::ux::LogModel::SourceRole).toString() + QStringLiteral("  ") + lines->index(at).data(telemetry::ux::LogModel::LineRole).toString();
		return out;
	}
	// Changed here by another program.
	void change(const QString& path, char to = '9')
	{
		auto bytes = files::read(copyOf(path));
		bytes[5] = to;
		CHECK(files::write(copyOf(path), bytes));
		files->list()->refreshCopies();
		checks::calm(window);
	}
};
} // namespace files
#endif
