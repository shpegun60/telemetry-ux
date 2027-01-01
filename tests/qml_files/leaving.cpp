// A copy changed in the tabs of a program of one's own, and a window that closes over it: what is asked, by whom and when, and
// what is on the disk and on the device after each answer. MIT.
#include "Shown.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <QtCore/QDirIterator>
#include <QtCore/QTimer>
#include <QtGui/QStyleHints>

namespace ux = telemetry::ux;
using checks::calm;
using checks::visual;
using files::await;
using files::row;
using files::Shown;
using files::Who;
using files::Wrong;

namespace {
const QString changes = QStringLiteral("allowChanges: true;");
// What the program does by itself when it really closes.
const QString closing = QStringLiteral("\n    onClosing: root.told = root.told.concat(['closing'])");

QString copyIn(const Shown& shown, const QString& path)
{
	return shown.dir.filePath(QStringLiteral("devices/") + files::folderOf(Who::Store) + path);
}

ux::FileContent* opens(Shown& shown, const QString& path)
{
	CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }));
	CHECK(shown.files->open(path) && shown.idle() && await([&] { return shown.files->opened()->contentFor(copyIn(shown, path)) != nullptr; }));
	return shown.files->opened()->contentFor(copyIn(shown, path));
}

// Changed as a person does it: Edit, and typed over the first byte.
void types(Shown& shown, Qt::Key key)
{
	if (!shown.fileShown()->editing())
		shown.click("hexEdit");
	CHECK(await([&] { return shown.fileShown()->editing() && shown.item("fileViewerHex"); }));
	shown.key(Qt::Key_Home, Qt::ControlModifier);
	shown.key(key);
	shown.key(key);
	CHECK(shown.fileShown()->modified());
}

QStringList words(QObject* menu)
{
	QStringList out;
	for (int at = 0; at < menu->property("count").toInt(); ++at) {
		QQuickItem* each = nullptr;
		QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, each), Q_ARG(int, at));
		if (each && each->isVisible() && each->height() > 0 && !each->property("text").toString().isEmpty())
			out << each->property("text").toString();
	}
	return out;
}

// The three dots over the file, or the menu of its tab; no two of its items on one letter.
QStringList menuOf(Shown& shown, bool dots)
{
	if (dots)
		shown.click("fileViewerMore");
	else
		shown.press(shown.tabs()[0], Qt::RightButton);
	auto* menu = dots ? shown.viewer()->findChild<QObject*>(QStringLiteral("fileViewerMenu")) : shown.root->findChild<QObject*>(QStringLiteral("fileTabMenu"));
	CHECK(menu && await([&] { return menu->property("opened").toBool(); }));
	auto all = words(menu);
	QString letters;
	for (auto& each : all) {
		const auto at = each.indexOf(QLatin1Char('&'));
		CHECK(at >= 0);
		const auto letter = each[at + 1].toLower();
		if (letters.contains(letter))
			std::printf("  twice: %s\n", qPrintable(all.join(QStringLiteral(" | "))));
		CHECK(!letters.contains(letter));
		letters += letter;
		each.remove(QLatin1Char('&')).replace(QLatin1Char('\t'), QLatin1Char(' '));
	}
	shown.key(Qt::Key_Escape);
	CHECK(await([&] { return !menu->property("visible").toBool(); }));
	return all;
}

QQuickItem* in(const QQuickWindow* window, const char* name)
{
	return visual(window->contentItem(), name);
}

// The dialog over edits that are not saved, in this window, whoever has it; and its buttons.
QObject* unsaved(const QQuickWindow* window)
{
	const auto all = QGuiApplication::topLevelWindows();
	for (const auto* any : all)
		for (auto* each : any->findChildren<QObject*>(QStringLiteral("filesLeavingEdits")))
			if (auto* over = each->property("parent").value<QQuickItem*>(); over && over->window() == window && each->property("opened").toBool())
				return each;
	return nullptr;
}
bool asksOf(const QQuickWindow* window, const QStringList& names)
{
	return await([&] { return unsaved(window) && unsaved(window)->property("names").toStringList() == names; }, 1500);
}
void answer(QObject* dialog, const char* how)
{
	CHECK(dialog);
	QMetaObject::invokeMethod(dialog, how);
	QTest::qWait(30);
}

// The window that asks where a download goes: the list has one, and the tabs.
QObject* placeAsked(const Shown& shown)
{
	for (auto* each : shown.root->findChildren<QObject*>(QStringLiteral("filesSaveOne")))
		if (each->property("visible").toBool())
			return each;
	return nullptr;
}

bool gone(const QQuickWindow* window, int milliseconds = 1500)
{
	return await([&] { return !window->isVisible(); }, milliseconds);
}

// ---- the tools, the keys, the menus ----
void edits()
{
	{
		Shown shown(row, {.who = Who::Store});
		(void)opens(shown, files::plan);
		CHECK(!shown.item("hexEdit") && !shown.item("hexSave") && !shown.item("fileViewerWrite") && !shown.item("deviceFilesAccessHeading"));
		const auto dots = menuOf(shown, true);
		CHECK(dots.filter(QStringLiteral("dit")).isEmpty() && dots.filter(QStringLiteral("Undo")).isEmpty() && dots.contains(QStringLiteral("Download… Ctrl+S")));
		// Nor in the bytes' own menu. Where a program lets them be changed all the same, the key that saves saves them, and no window for a download comes.
		auto* content = shown.fileShown();
		shown.viewer()->setProperty("mode", QStringLiteral("hex"));
		CHECK(await([&] { return shown.item("fileViewerHex"); }));
		shown.press(shown.item("fileViewerHex"), Qt::RightButton);
		auto* grid = shown.viewer()->findChild<QObject*>(QStringLiteral("hexContextMenu"));
		CHECK(grid && await([&] { return grid->property("opened").toBool(); }));
		const auto bytes = words(grid);
		CHECK(bytes.filter(QStringLiteral("dit")).isEmpty() && bytes.filter(QStringLiteral("aste")).isEmpty() && bytes.filter(QStringLiteral("Select a")).size() == 1);
		shown.key(Qt::Key_Escape);
		CHECK(await([&] { return !grid->property("visible").toBool(); }));
		content->setEditing(true);
		CHECK(content->overwrite(0, "@"));
		shown.key(Qt::Key_S, Qt::ControlModifier);
		CHECK(!content->modified() && files::read(copyIn(shown, files::plan)).startsWith('@') && !placeAsked(shown));
		CHECK(shown.quiet());
	}
	Shown shown(row, {.who = Who::Store, .more = changes});
	auto* content = opens(shown, files::plan);
	const auto file = copyIn(shown, files::plan);
	const auto old = files::read(file);
	// The letters of access are in the list, and the tools in their order.
	CHECK(shown.item("deviceFilesAccessHeading"));
	double last = -1;
	for (const char* each : {"fileViewerDownload", "hexEdit", "hexSave", "fileViewerWrite", "fileViewerMore"}) {
		CHECK(shown.item(each));
		const auto x = shown.item(each)->mapToScene(QPointF()).x();
		CHECK(x > last);
		last = x;
	}
	CHECK(!shown.item("hexSave")->isEnabled() && !shown.item("fileViewerWrite")->isEnabled());
	shown.picture(QStringLiteral("edit-before"));
	types(shown, Qt::Key_4);
	CHECK(content->bytes().startsWith('\x44') && shown.tabNames() == QStringList{QStringLiteral("plan.csv ●")} && shown.item("hexSave")->isEnabled() && files::read(file) == old);
	shown.picture(QStringLiteral("edit"));
	CHECK(menuOf(shown, true).contains(QStringLiteral("Undo Ctrl+Z")) && menuOf(shown, true).contains(QStringLiteral("Discard the changes…")) && menuOf(shown, true).contains(QStringLiteral("Download…")));
	const auto tab = menuOf(shown, false);
	CHECK(tab.contains(QStringLiteral("Save the changes Ctrl+S")) && tab.contains(QStringLiteral("Discard the changes…")) && tab.contains(QStringLiteral("Download…")));
	// Back, again, and back; and in a field it is what is typed there.
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	CHECK(!content->modified() && content->bytes() == old);
	shown.key(Qt::Key_Y, Qt::ControlModifier);
	CHECK(content->modified());
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	shown.key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(content->modified());
	shown.key(Qt::Key_F, Qt::ControlModifier);
	CHECK(await([&] { return shown.item("hexFindField") && shown.item("hexFindField")->hasActiveFocus(); }));
	shown.key(Qt::Key_7);
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	CHECK(content->modified() && shown.text("hexFindField").isEmpty());
	shown.key(Qt::Key_Y, Qt::ControlModifier);
	shown.key(Qt::Key_Y, Qt::ControlModifier);
	CHECK(content->modified() && shown.text("hexFindField") == QStringLiteral("7"));
	shown.key(Qt::Key_Escape);
	// Saved here, and the device has what it had. While it is edited the key is never the download's.
	shown.key(Qt::Key_S, Qt::ControlModifier);
	const auto mine = files::read(file);
	CHECK(!content->modified() && mine.startsWith('\x44') && mine.size() == old.size() && shown.address.held(Who::Store, files::plan) == old && content->editing() && !placeAsked(shown));
	shown.key(Qt::Key_S, Qt::ControlModifier);
	QTest::qWait(30);
	CHECK(!placeAsked(shown) && await([&] { return shown.item("fileViewerWrite")->isEnabled(); }));
	shown.click("hexEdit");
	CHECK(!content->editing());
	shown.key(Qt::Key_S, Qt::ControlModifier);
	CHECK(await([&] { return placeAsked(shown) != nullptr; }));
	QMetaObject::invokeMethod(placeAsked(shown), "close");
	shown.awake();
	// Written with edits that are not saved: that is said, and they are saved first.
	types(shown, Qt::Key_5);
	shown.click("fileViewerWrite");
	CHECK(await([&] { return shown.item("filesQuestionWrite"); }) && shown.text("filesQuestionWords").endsWith(QStringLiteral("Your edits are saved on this computer first.")));
	shown.click("filesQuestionWrite");
	CHECK(shown.idle() && await([&] { return shown.address.held(Who::Store, files::plan).startsWith('\x55'); }) && files::read(file) == shown.address.held(Who::Store, files::plan) && !content->modified());
	// Locked over edits: nothing more is typed, and what is typed can be saved, or not.
	types(shown, Qt::Key_7);
	const auto typed = content->bytes();
	shown.session->setAllowChanges(false);
	CHECK(await([&] { return !shown.item("hexEdit") && !content->editing(); }) && content->modified());
	shown.key(Qt::Key_8);
	CHECK(content->bytes() == typed);
	shown.session->setAllowChanges(true);
	QMetaObject::invokeMethod(content, "discard");
	// Back to what the device has, and that taken back.
	types(shown, Qt::Key_6);
	CHECK(menuOf(shown, true).contains(QStringLiteral("Restore the device's version…")));
	QMetaObject::invokeMethod(shown.viewer(), "askRestore");
	auto* restore = shown.viewer()->findChild<QObject*>(QStringLiteral("restoreDeviceDialog"));
	CHECK(restore && await([&] { return restore->property("opened").toBool(); }));
	QMetaObject::invokeMethod(restore, "accept");
	CHECK(await([&] { return content->bytes().startsWith('\x55') && !restore->property("visible").toBool(); }));
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	CHECK(content->bytes().startsWith('\x66'));
	QMetaObject::invokeMethod(content, "discard");
	// A line too short for them: all of it is in the menu.
	shown.size(320, 480);
	CHECK(await([&] { return !shown.item("hexEdit") && shown.item("fileViewerMore"); }));
	auto narrow = menuOf(shown, true);
	CHECK(narrow.contains(QStringLiteral("Stop editing")) && narrow.contains(QStringLiteral("Save the changes Ctrl+S")) && narrow.contains(QStringLiteral("Write to the device…")));
	shown.click("fileViewerMore");
	auto* dots = shown.viewer()->findChild<QObject*>(QStringLiteral("fileViewerMenu"));
	CHECK(await([&] { return dots->property("opened").toBool(); }));
	shown.picture(QStringLiteral("edit-narrow"));
	QMetaObject::invokeMethod(dots, "close");
	QMetaObject::invokeMethod(shown.viewer()->findChild<QObject*>(QStringLiteral("fileViewerEditItem")), "triggered");
	CHECK(await([&] { return !content->editing(); }) && menuOf(shown, true).contains(QStringLiteral("Edit the bytes")));
	shown.size(1200, 480);
	// One that is only read says why; so what the device had, which nobody changes.
	CHECK(opens(shown, files::fixed) && shown.item("hexEdit") && !shown.item("fileViewerWrite")->isEnabled());
	CHECK(shown.files->openBeside(files::plan) && shown.idle() && await([&] { return !shown.item("hexEdit"); }) && !shown.item("fileViewerWrite"));
	int versions = 0;
	for (QDirIterator each(shown.files->keptFiles().value(QStringLiteral("folder")).toString(), QDir::Files, QDirIterator::Subdirectories); each.hasNext();) {
		const auto place = each.next();
		CHECK(shown.files->opened()->open(place) >= 0 && shown.idle());
		auto* version = shown.files->opened()->contentFor(place);
		CHECK(version && await([&] { return version->loaded(); }));
		version->setEditing(true);
		CHECK(!version->editing() && !version->readOnlyReason().isEmpty());
		std::printf("  %s\n", qPrintable(version->readOnlyReason()));
		++versions;
	}
	CHECK(versions == 2 && shown.quiet());
}

// A program that writes by itself: its files are edited here all the same, and Write is its own.
void ownWrite()
{
	Shown shown(QStringLiteral("    TelemetryFilesTabs { files: dev.files; onWriteRequested: root.told = root.told.concat(['write']); anchors.fill: parent }"), {.who = Who::Store, .more = changes});
	(void)opens(shown, files::plan);
	types(shown, Qt::Key_4);
	shown.key(Qt::Key_S, Qt::ControlModifier);
	CHECK(files::read(copyIn(shown, files::plan)).startsWith('\x44') && !shown.item("fileViewerWrite"));
	CHECK(menuOf(shown, false).contains(QStringLiteral("Write to the device…")));
	QMetaObject::invokeMethod(shown.root->findChild<QObject*>(QStringLiteral("fileTabMenuWrite")), "triggered");
	QTest::qWait(50);
	CHECK(shown.root->property("told").toStringList() == QStringList{QStringLiteral("write")} && shown.files->question().isEmpty() && shown.quiet());
}

// A window that has an Undo of its own has the key.
void ownUndo()
{
	Shown shown(QStringLiteral("    UndoRouter { objectName: 'router'; onAnnounced: root.told = root.told.concat(['router']) }\n"
	                           "    TelemetryFilesTabs { files: dev.files; takesUndoKey: false; anchors.fill: parent }"),
	            {.who = Who::Store, .more = changes});
	auto* content = opens(shown, files::plan);
	types(shown, Qt::Key_4);
	CHECK(menuOf(shown, true).filter(QStringLiteral("Undo")).isEmpty());
	shown.awake();
	shown.viewer()->setProperty("mode", QStringLiteral("hex"));
	QMetaObject::invokeMethod(shown.viewer(), "focusContent");
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	CHECK(!content->modified() && shown.root->property("told").toStringList() == QStringList{QStringLiteral("router")} && shown.quiet());
}

// After a write: nobody types on over what was sent, and the first Undo says that the device keeps it. The second one is an Undo.
void written()
{
	Shown shown(row, {.who = Who::Store, .more = changes});
	auto* content = opens(shown, files::plan);
	const auto old = content->bytes();
	types(shown, Qt::Key_4);
	CHECK(content->editing() && await([&] { return shown.item("fileViewerWrite")->isEnabled(); }));
	shown.click("fileViewerWrite");
	CHECK(await([&] { return shown.item("filesQuestionWrite"); }));
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.click("filesQuestionWrite");
	CHECK(shown.idle() && await([&] { return shown.address.held(Who::Store, files::plan).startsWith('\x44'); }) && !content->editing());
	shown.awake();
	QMetaObject::invokeMethod(shown.viewer(), "focusContent");
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	std::printf("  %s\n", qPrintable(shown.text("fileTabsNotice", "said")));
	CHECK(shown.text("fileTabsNotice", "said") == QStringLiteral("Writing plan.csv to the device is not undone; Undo changes only the copy on this computer.") && content->bytes().startsWith('\x44') && !content->modified());
	shown.picture(QStringLiteral("write-not-undone"));
	shown.key(Qt::Key_Z, Qt::ControlModifier);
	CHECK(content->bytes() == old && content->modified() && shown.address.held(Who::Store, files::plan).startsWith('\x44') && shown.quiet());
}

// The questions alone: a window with a button and no panel; and one whose panel does not ask, where a program has a window of its own for the other kinds.
void asksAlone()
{
	const auto copy = [](const Shown& shown) { return copyIn(shown, files::plan); };
	const auto changed = [&](Shown& shown) {
		CHECK(shown.files->open(files::plan) && shown.idle() && await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }));
		auto bytes = files::read(copy(shown));
		bytes[2500] = '#';
		CHECK(files::write(copy(shown), bytes));
		ux::DeviceBytes::changed();
		// As a window does that has the keys again.
		shown.files->opened()->contentFor(copy(shown))->reload();
		calm(shown.window);
		return bytes;
	};
	const auto settled = [] { QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50); };
	{
		Shown shown(QStringLiteral("    Button { objectName: 'go'; text: 'Write'; onClicked: dev.files.write('%1') }\n"
		                           "    TelemetryFilesQuestion { objectName: 'asks'; files: dev.files; onRefused: words => root.told = root.told.concat([words]) }").arg(files::plan),
		            {.who = Who::Store, .more = changes});
		const auto mine = changed(shown);
		shown.click("go");
		CHECK(await([&] { return shown.item("filesQuestionWrite"); }) && shown.root->findChild<QObject*>(QStringLiteral("asks"))->property("asking").toBool());
		shown.picture(QStringLiteral("asks-alone"));
		settled();
		shown.address.goesWrong(files::Wrong::RefusesLater);
		shown.click("filesQuestionWrite");
		CHECK(await([&] { return shown.item("filesQuestionPutBack"); }));
		// What it had is gone from this computer: whoever asks is told why it does not go back.
		CHECK(QFile::remove(shown.files->question().value(QStringLiteral("before")).toString()));
		settled();
		shown.click("filesQuestionPutBack");
		CHECK(await([&] { return shown.root->property("told").toStringList().value(0).contains(QStringLiteral("no longer on this computer")); }, 3000));
		shown.click("go");
		CHECK(await([&] { return shown.item("filesQuestionWrite"); }));
		settled();
		shown.click("filesQuestionWrite");
		CHECK(shown.idle() && shown.address.held(Who::Store, files::plan) == mine && !shown.root->findChild<QObject*>(QStringLiteral("asks"))->property("asking").toBool());
		// A changed copy is asked about as well.
		CHECK(files::write(copy(shown), QByteArray(mine).replace('#', '%')));
		ux::DeviceBytes::changed();
		CHECK(shown.files->replaceCopy(files::plan) && await([&] { return shown.item("filesQuestionReplace"); }));
		settled();
		shown.click("filesQuestionCancel");
		CHECK(await([&] { return !shown.item("filesQuestionCancel"); }) && shown.quiet());
	}
	{
		// Its window closes without a word: that is asked by the panels, or by the program.
		Shown shown(QStringLiteral("    Button { objectName: 'go'; z: 1; anchors.right: parent.right; text: 'Write'; enabled: tabs.whyNotWrite.length === 0; onClicked: tabs.write() }\n"
		                           "    TelemetryFilesTabs { id: tabs; objectName: 'tabs'; files: dev.files; questionsShown: false; toolsShown: false; anchors.fill: parent }\n"
		                           "    TelemetryFilesQuestion { files: dev.files; kinds: ['write'] }\n"
		                           "    Connections { target: dev.files; function onAsked(question) { root.told = root.told.concat([question.what]) } }"),
		            {.who = Who::Store, .more = changes});
		(void)changed(shown);
		CHECK(shown.files->replaceCopy(files::plan) && await([&] { return shown.root->property("told").toStringList() == QStringList{QStringLiteral("copy")}; }));
		QTest::qWait(100);
		CHECK(!shown.item("filesQuestionCancel") && shown.files->answer(shown.files->question().value(QStringLiteral("number")).toInt(), ux::TelemetryFiles::Cancel));
		// The window's own button over the file in front, grey with a reason; and its changes can be locked for a while.
		const auto why = [&] { return shown.root->findChild<QObject*>(QStringLiteral("tabs"))->property("whyNotWrite").toString(); };
		CHECK(why().isEmpty() && shown.item("go")->isEnabled());
		shown.files->transfers()->setAllowChanges(false);
		CHECK(why() == QStringLiteral("changes to the device are locked") && !shown.item("go")->isEnabled());
		shown.files->transfers()->setAllowChanges(true);
		shown.click("go");
		CHECK(await([&] { return shown.item("filesQuestionWrite"); }) && shown.items("filesQuestionWrite").size() == 1);
		settled();
		shown.files->transfers()->setAllowChanges(false);
		CHECK(!shown.item("filesQuestionWrite")->isEnabled() && await([&] { return shown.text("filesQuestionOver") == QStringLiteral("Not to be written now: changes to the device are locked."); }));
		shown.files->transfers()->setAllowChanges(true);
		shown.click("filesQuestionCancel");
		CHECK(await([&] { return !shown.item("filesQuestionCancel"); }));
		auto* content = shown.fileShown();
		content->setEditing(true);
		CHECK(content->overwrite(0, "@") && shown.window->close() && shown.quiet());
	}
	{
		// One that asks about writes alone, in a window of its own that has the keys, beside the panels in another: each kind is asked by whoever takes it, also one after the other.
		Shown shown(row + QStringLiteral(R"(
    property alias second: second
    TelemetryWindow { id: second; objectName: "second"; width: 600; height: 300; visible: true
        TelemetryFilesQuestion { files: dev.files; kinds: ["write"] } })"), {.who = Who::Store, .more = changes});
		(void)changed(shown);
		auto* second = shown.root->findChild<QQuickWindow*>(QStringLiteral("second"));
		const auto at = [](QQuickWindow* window, const char* name) { return visual(window->contentItem(), name); };
		CHECK(second);
		second->requestActivate();
		CHECK(await([&] { return QGuiApplication::focusWindow() == second; }));
		calm(second);
		CHECK(shown.files->replaceCopy(files::plan));
		const bool asked = await([&] { return at(shown.window, "filesQuestionReplace"); }, 3000);
		if (!asked)
			std::printf("  a question of the other kind has nobody: %s\n", qPrintable(shown.files->question().value(QStringLiteral("what")).toString()));
		CHECK(asked && !at(second, "filesQuestionCancel"));
		// It waits behind that one, and is asked where its own kind is.
		CHECK(shown.files->write(files::plan));
		settled();
		shown.click("filesQuestionCancel");
		CHECK(await([&] { return at(second, "filesQuestionWrite") && !at(shown.window, "filesQuestionCancel"); }));
		// It stays there, wherever the person goes.
		shown.window->requestActivate();
		CHECK(await([&] { return QGuiApplication::focusWindow() == shown.window; }));
		QTest::qWait(100);
		CHECK(at(second, "filesQuestionWrite") && !at(shown.window, "filesQuestionWrite"));
		CHECK(shown.files->answer(shown.files->question().value(QStringLiteral("number")).toInt(), ux::TelemetryFiles::Cancel) && await([&] { return !at(second, "filesQuestionWrite"); }) && shown.quiet());
	}
	{
		// Alone with its own kind: another one has nobody, and that is said at once, as in a program that asks nothing. What comes after it is not held up.
		Shown shown(QStringLiteral("    TelemetryFilesQuestion { files: dev.files; kinds: ['write'] }\n"
		                           "    Connections { target: dev.files; function onRefused(why) { root.told = root.told.concat([why]) } }"),
		            {.who = Who::Store, .more = changes});
		(void)changed(shown);
		const bool taken = shown.files->replaceCopy(files::plan);
		std::printf("  %s\n", qPrintable(shown.files->problem()));
		CHECK(!taken && shown.files->question().isEmpty() && shown.files->problem().endsWith(QStringLiteral("nothing in this program asks what becomes of it.")));
		CHECK(await([&] { return shown.logged().join(QLatin1Char('\n')).contains(shown.files->problem()); }, 3000));
		CHECK(shown.files->write(files::plan) && await([&] { return shown.item("filesQuestionWrite"); }));
		settled();
		// One that is ordered while another is asked about hears no "false": it is said when its turn comes.
		CHECK(shown.files->replaceCopy(files::plan));
		shown.click("filesQuestionCancel");
		CHECK(await([&] { return shown.root->property("told").toStringList().size() == 1; }, 3000) && shown.files->question().isEmpty() && shown.quiet());
	}
	{
		// The window that asked about writes closes, and the other, which asks about copies, is there still: the write has nobody, and the copy has its turn.
		Shown shown(QStringLiteral(R"(    property alias second: second
    TelemetryFilesQuestion { files: dev.files; kinds: ["copy"] }
    TelemetryWindow { id: second; objectName: "second"; width: 600; height: 300; visible: true
        TelemetryFilesQuestion { files: dev.files; kinds: ["write"] } })"), {.who = Who::Store, .more = changes});
		(void)changed(shown);
		auto* second = shown.root->findChild<QQuickWindow*>(QStringLiteral("second"));
		CHECK(second && shown.files->write(files::plan) && await([&] { return visual(second->contentItem(), "filesQuestionWrite"); }));
		CHECK(shown.files->replaceCopy(files::plan));
		second->close();
		CHECK(await([&] { return shown.item("filesQuestionReplace"); }, 3000) && shown.files->problem().contains(QStringLiteral("nobody is there any more")));
		shown.click("filesQuestionCancel");
		CHECK(shown.quiet());
	}
	// With a panel that asks too there is one question, where the keys are.
	Shown shown(row + QStringLiteral("\n    TelemetryFilesQuestion { files: dev.files }"), {.who = Who::Store, .more = changes});
	(void)changed(shown);
	CHECK(shown.files->write(files::plan) && await([&] { return shown.item("filesQuestionWrite"); }));
	QTest::qWait(100);
	CHECK(shown.items("filesQuestionWrite").size() == 1);
	settled();
	shown.click("filesQuestionCancel");
	CHECK(await([&] { return !shown.item("filesQuestionCancel") && shown.files->question().isEmpty(); }) && shown.quiet());
}

// ---- what is kept of before ----
void earlier()
{
	Shown shown(row, {.who = Who::Store, .more = changes});
	auto* content = opens(shown, files::plan);
	const auto file = copyIn(shown, files::plan);
	const auto old = files::read(file);
	const QString item = QStringLiteral("Earlier versions…");
	CHECK(!menuOf(shown, true).contains(item) && !menuOf(shown, false).contains(item));
	// One limit is another, written, and the device has forgotten it.
	const auto at = old.indexOf("22.0") + 3;
	content->setEditing(true);
	CHECK(content->overwrite(at, "7") && content->save().isEmpty());
	const auto mine = files::read(file);
	CHECK(await([&] { return shown.item("fileViewerWrite")->isEnabled(); }));
	shown.click("fileViewerWrite");
	CHECK(await([&] { return shown.item("filesQuestionWrite"); }));
	shown.click("filesQuestionWrite");
	CHECK(shown.idle() && await([&] { return shown.address.held(Who::Store, files::plan) == mine; }) && !shown.item("fileTabsNotice"));
	auto his = old;
	his[at] = '5';
	shown.address.puts(Who::Store, files::plan, his);
	shown.key(Qt::Key_R, Qt::ControlModifier);
	CHECK(shown.idle() && await([&] { return shown.item("fileTabsNotice"); }) && files::read(file) == his);
	std::printf("  %s\n", qPrintable(shown.text("fileTabsNotice", "said")));
	CHECK(shown.text("fileTabsNotice", "said") == QStringLiteral("The device has another plan.csv than you wrote to it. Yours is kept."));
	shown.picture(QStringLiteral("earlier-forgotten"));
	shown.click("noticeLink");
	CHECK(await([&] { return shown.item("fileNoteYours"); }) && shown.fileShown()->bytes() == mine && shown.tabs().size() == 2);
	std::printf("  %s\n", qPrintable(shown.text("fileNoteYours", "words")));
	CHECK(shown.text("fileNoteYours", "words").contains(QStringLiteral(" in this one, ")) && !shown.item("hexEdit") && !shown.item("fileViewerWrite"));
	shown.picture(QStringLiteral("earlier-yours"));
	// The copy again: in front, not saved, and its own tab is gone. The line's Undo takes it back.
	const auto written = shown.address.written();
	shown.click("fileNoteTakeBack");
	CHECK(await([&] { return shown.tabs().size() == 1 && shown.fileShown() == content; }) && content->modified() && content->bytes() == mine && files::read(file) == his);
	CHECK(shown.text("fileTabsNotice", "said") == QStringLiteral("Your copy is what you wrote before. It is not saved yet.") && shown.tabNames().value(0).startsWith(QStringLiteral("plan.csv ●")));
	// Its values are shown at once.
	const auto says = [&](const char* value) {
		QStringList all;
		checks::collect(shown.viewer(), all);
		return all.contains(QLatin1String(value));
	};
	CHECK(await([&] { return says("22.7") && !says("22.5"); }));
	shown.picture(QStringLiteral("earlier-again"));
	shown.click("noticeLink");
	CHECK(!content->modified() && content->bytes() == his && !shown.item("fileTabsNotice") && await([&] { return says("22.5") && !says("22.7"); }));
	// From the menus: the list, with what the device had, and with the keys.
	CHECK(menuOf(shown, true).contains(item) && menuOf(shown, false).contains(item));
	bool dots = false;
	const auto list = [&] {
		// From the one menu and from the other, by turns.
		dots = !dots;
		if (dots)
			shown.click("fileViewerMore");
		else
			shown.press(shown.tabs()[0], Qt::RightButton);
		auto* menu = dots ? shown.viewer()->findChild<QObject*>(QStringLiteral("fileViewerMenu")) : shown.root->findChild<QObject*>(QStringLiteral("fileTabMenu"));
		CHECK(menu && await([&] { return menu->property("opened").toBool(); }));
		QMetaObject::invokeMethod(dots ? shown.viewer()->findChild<QObject*>(QStringLiteral("fileViewerEarlier")) : shown.root->findChild<QObject*>(QStringLiteral("fileTabMenuEarlier")), "triggered");
		QMetaObject::invokeMethod(menu, "close");
		CHECK(await([&] { return !menu->property("visible").toBool() && shown.item("filesEarlierList"); }));
		(void)shown.awake();
		CHECK(await([&] { return shown.item("filesEarlierList") && shown.item("filesEarlierList")->hasActiveFocus(); }));
		QStringList out;
		for (auto* each : shown.items("filesEarlierRow"))
			out << each->property("text").toString();
		return out;
	};
	auto rows = list();
	std::printf("  %s\n", qPrintable(rows.join(QStringLiteral(" | "))));
	QStringList words;
	checks::collect(shown.item("filesEarlierList"), words);
	CHECK(words.filter(QStringLiteral("as you wrote it")).size() >= 1);
	CHECK(rows.size() == 2 && rows.filter(QStringLiteral(", as you wrote it")).size() == 1 && rows.filter(QStringLiteral(", as the device had it")).size() == 1);
	shown.picture(QStringLiteral("earlier-list"));
	shown.key(Qt::Key_Escape);
	CHECK(await([&] { return !shown.item("filesEarlierList"); }) && shown.keysIn(shown.viewer()));
	rows = list();
	if (!rows[0].endsWith(QStringLiteral("as the device had it")))
		shown.key(Qt::Key_Down);
	shown.key(Qt::Key_Return);
	CHECK(await([&] { return shown.item("fileNoteEarlier"); }) && shown.fileShown()->bytes() == old);
	std::printf("  %s\n", qPrintable(shown.text("fileNoteEarlier", "words")));
	CHECK(shown.text("fileNoteEarlier", "words").startsWith(QStringLiteral("The device had this at ")) && !shown.item("fileNote") && !shown.item("fileNoteReplace"));
	shown.picture(QStringLiteral("earlier-devices"));
	shown.click("fileNoteTakeBack");
	CHECK(await([&] { return shown.fileShown() == content; }) && content->bytes() == old);
	shown.key(Qt::Key_S, Qt::ControlModifier);
	CHECK(files::read(file) == old && shown.address.written() == written && shown.address.held(Who::Store, files::plan) == his && !shown.item("fileTabsNotice"));
	// The same as the copy: there is nothing to make.
	(void)list();
	shown.press(shown.items("filesEarlierRow")[rows[0].endsWith(QStringLiteral("as the device had it")) ? 0 : 1]);
	CHECK(await([&] { return shown.item("fileNoteEarlier"); }) && shown.text("fileNoteEarlier", "words").endsWith(QStringLiteral(" Your copy on this computer is the same.")) && !shown.item("fileNoteTakeBack"));
	shown.click("fileNoteEarlierOpen");
	CHECK(await([&] { return shown.fileShown() == content; }));
	// What a person had in the copy and never sent is kept as well, and says so.
	const auto opensOne = [&](const char* as) {
		rows = list();
		for (qsizetype at_ = 0; at_ < rows.size(); ++at_)
			if (rows[at_].endsWith(QLatin1String(as)))
				return shown.press(shown.items("filesEarlierRow")[at_]);
		CHECK(!"such a row");
	};
	content->setEditing(true);
	CHECK(content->overwrite(0, "WORK") && content->save().isEmpty());
	opensOne("as the device had it");
	CHECK(await([&] { return shown.item("fileNoteTakeBack"); }));
	shown.click("fileNoteTakeBack");
	CHECK(await([&] { return shown.fileShown() == content; }) && content->bytes() == old);
	opensOne("as your copy was");
	CHECK(rows.size() == 3 && await([&] { return shown.item("fileNoteYours"); }) && shown.text("fileNoteYours", "words").startsWith(QStringLiteral("Your copy was this before you made another one of it.")));
	shown.picture(QStringLiteral("earlier-copy"));
	shown.click("fileNoteTakeBack");
	CHECK(await([&] { return shown.fileShown() == content; }) && content->bytes().startsWith("WORK") && shown.text("fileTabsNotice", "said") == QStringLiteral("Your copy is what it was before."));
	// The disk has that one, so there is nothing to save; and Undo leads back all the same.
	CHECK(!content->modified());
	shown.click("noticeLink");
	CHECK(content->bytes() == old && content->modified() && !shown.item("fileTabsNotice"));
	// As narrow as it gets; and where the program does not change the device it is looked at.
	shown.size(320, 480);
	rows = list();
	for (const char* each : {"filesEarlierWords", "filesEarlierFolder", "filesEarlierCancel"}) {
		auto* at_ = shown.item(each);
		CHECK(at_ && QRectF(0, 0, 320, 480).contains(at_->mapRectToScene(QRectF(0, 0, at_->width(), at_->height()))));
	}
	shown.picture(QStringLiteral("earlier-list-narrow"));
	shown.key(Qt::Key_Escape);
	CHECK(await([&] { return !shown.item("filesEarlierList"); }));
	opensOne("as you wrote it");
	CHECK(await([&] { return shown.item("fileNoteTakeBack"); }));
	shown.picture(QStringLiteral("earlier-narrow"));
	shown.session->setAllowChanges(false);
	CHECK(await([&] { return !shown.item("fileNoteTakeBack"); }) && shown.item("fileNoteYours") && shown.quiet());
}

// ---- a window that closes over edits ----
void leaves()
{
	const auto told = [](const Shown& shown) { return shown.root->property("told").toStringList(); };
	const QStringList once{QStringLiteral("closing")}, plan{QStringLiteral("plan.csv")};
	// Nothing is lost: nothing is asked.
	{
		Shown shown(row + closing, {.who = Who::Store, .more = changes});
		(void)opens(shown, files::plan);
		CHECK(shown.window->close() && gone(shown.window) && told(shown) == once && shown.quiet());
	}
	for (const auto& body : {row, files::listAlone}) {
		Shown shown(body + closing, {.who = Who::Store, .more = changes});
		auto* content = opens(shown, files::plan);
		const auto file = copyIn(shown, files::plan);
		const auto old = files::read(file);
		content->setEditing(true);
		CHECK(content->overwrite(0, "MINE"));
		// The program hears nothing of it until it closes.
		CHECK(!shown.window->close() && asksOf(shown.window, plan) && told(shown).isEmpty());
		calm(shown.window);
		shown.picture(QStringLiteral("leaving-edits"));
		// Once more while it is asked: the same question.
		CHECK(!shown.window->close() && asksOf(shown.window, plan));
		answer(unsaved(shown.window), "reject");
		QTest::qWait(100);
		CHECK(shown.window->isVisible() && !unsaved(shown.window) && content->modified() && files::read(file) == old && told(shown).isEmpty());
		// It cannot be saved, for another program wrote there: it says so, and stays.
		CHECK(files::write(file, QByteArray(old.size(), 'x')));
		CHECK(!shown.window->close() && asksOf(shown.window, plan));
		answer(unsaved(shown.window), "accept");
		CHECK(await([&] { return unsaved(shown.window) && !unsaved(shown.window)->property("problem").toString().isEmpty(); }) && shown.window->isVisible() && files::read(file) == QByteArray(old.size(), 'x'));
		std::printf("  %s\n", qPrintable(unsaved(shown.window)->property("problem").toString()));
		answer(unsaved(shown.window), "reject");
		CHECK(content->saveOver().isEmpty());
		CHECK(content->overwrite(0, "MORE") && !shown.window->close() && asksOf(shown.window, plan));
		answer(unsaved(shown.window), "accept");
		CHECK(gone(shown.window) && files::read(file).startsWith("MORE") && told(shown) == once && shown.quiet());
		// Opened again, and closed without them.
		shown.window->show();
		CHECK(QTest::qWaitForWindowExposed(shown.window) && content->overwrite(0, "LOST") && !shown.window->close() && asksOf(shown.window, plan));
		answer(unsaved(shown.window), "discarded");
		CHECK(gone(shown.window) && files::read(file).startsWith("MORE") && told(shown).size() == 2 && shown.quiet());
	}
	// The program asks by itself: nothing here does.
	{
		Shown shown(QStringLiteral("    TelemetryFilesTabs { files: dev.files; questionsShown: false; anchors.fill: parent }") + closing, {.who = Who::Store, .more = changes});
		auto* content = opens(shown, files::plan);
		content->setEditing(true);
		CHECK(content->overwrite(0, "MINE") && shown.window->close() && gone(shown.window) && shown.quiet());
	}
	// It ends in a way of its own: asked by one line.
	{
		Shown shown(QStringLiteral("    TelemetryFilesTabs { id: tabs; files: dev.files; anchors.fill: parent }"), {.who = Who::Store, .more = changes});
		const auto may = [&] { return shown.run(QStringLiteral("tabs.mayClose(() => root.told = root.told.concat(['then']))")).toBool(); };
		CHECK(may());
		auto* content = opens(shown, files::plan);
		CHECK(may() && told(shown).isEmpty());
		content->setEditing(true);
		CHECK(content->overwrite(0, "MINE") && !may() && asksOf(shown.window, plan));
		answer(unsaved(shown.window), "reject");
		// Twice before the answer: each hears of it.
		CHECK(told(shown).isEmpty() && !may() && asksOf(shown.window, plan) && !may());
		answer(unsaved(shown.window), "discarded");
		CHECK(await([&] { return told(shown) == QStringList{QStringLiteral("then"), QStringLiteral("then")}; }, 1000) && may() && shown.window->isVisible() && shown.quiet());
	}
	// Qt.quit(), from the program's own menu.
	{
		Shown shown(row + closing, {.who = Who::Store, .more = changes});
		auto* content = opens(shown, files::plan);
		content->setEditing(true);
		CHECK(content->overwrite(0, "MINE"));
		QObject::connect(&shown.engine, &QQmlEngine::quit, QCoreApplication::instance(), &QCoreApplication::quit, Qt::QueuedConnection);
		bool asked = false, stayed = false;
		QTimer::singleShot(0, shown.window, [&] { shown.run(QStringLiteral("Qt.quit()")); });
		QTimer::singleShot(400, shown.window, [&] {
			asked = unsaved(shown.window) && shown.window->isVisible();
			answer(unsaved(shown.window), "reject");
		});
		QTimer::singleShot(700, shown.window, [&] {
			stayed = shown.window->isVisible();
			shown.run(QStringLiteral("Qt.quit()"));
		});
		QTimer::singleShot(1100, shown.window, [&] { answer(unsaved(shown.window), "discarded"); });
		QTimer::singleShot(8000, shown.window, [] { QCoreApplication::exit(7); });
		CHECK(QCoreApplication::exec() == 0 && asked && stayed && told(shown) == once && shown.quiet());
	}
	// The same with two windows, and the files in either: to Cancel leaves both as they were.
	for (const bool second : {false, true}) {
		const auto label = QStringLiteral("Label { text: 'values' }");
		Shown shown((second ? label : files::tabsAlone) + QStringLiteral("\n    property alias second: second\n    TelemetryWindow { id: second; transientParent: null; width: 600; height: 400; visible: true\n") + (second ? files::tabsAlone : label) + QStringLiteral(" }"),
		            {.who = Who::Store, .more = changes});
		auto* other = shown.root->property("second").value<QQuickWindow*>();
		auto* content = opens(shown, files::plan);
		content->setEditing(true);
		CHECK(content->overwrite(0, "MINE"));
		const auto dialog = [&] { return unsaved(shown.window) ? unsaved(shown.window) : unsaved(other); };
		bool stayed = false;
		QTimer::singleShot(0, shown.window, [] { QCoreApplication::quit(); });
		QTimer::singleShot(300, shown.window, [&] {
			stayed = dialog() && shown.window->isVisible() && other->isVisible();
			answer(dialog(), "reject");
			stayed = stayed && shown.window->isVisible() && other->isVisible();
			QCoreApplication::quit();
		});
		QTimer::singleShot(700, shown.window, [&] { answer(dialog(), "discarded"); });
		QTimer::singleShot(8000, shown.window, [] { QCoreApplication::exit(7); });
		CHECK(QCoreApplication::exec() == 0 && stayed && shown.quiet());
	}
}

// ---- two windows ----
void leavesOne()
{
	const auto second = [](const Shown& shown) { return shown.root->property("second").value<QQuickWindow*>(); };
	const auto body = [](const QString& first, const QString& other) {
		return first + QStringLiteral("\n    property alias second: second\n    TelemetryWindow { id: second; objectName: 'second'; transientParent: null; width: 900; height: 480; visible: true\n") + other + QStringLiteral(" }");
	};
	const QStringList plan{QStringLiteral("plan.csv")};
	// The other one shows them too, and has them still.
	{
		Shown shown(body(row, files::tabsAlone), {.who = Who::Store, .more = changes});
		auto* other = second(shown);
		auto* content = opens(shown, files::plan);
		content->setEditing(true);
		CHECK(content->overwrite(0, "MINE") && other->close() && gone(other) && !unsaved(shown.window) && content->modified());
		CHECK(!shown.window->close() && asksOf(shown.window, plan));
		answer(unsaved(shown.window), "discarded");
		CHECK(gone(shown.window) && shown.quiet());
	}
	// Only the one that closes has the tabs: there it is asked, and the program goes on; and a window with nothing of theirs closes.
	{
		Shown shown(body(files::listAlone, files::tabsAlone) + QStringLiteral("\n    property alias third: third\n    TelemetryWindow { id: third; transientParent: null; width: 300; height: 200; visible: true }"),
		            {.who = Who::Store, .more = changes});
		auto *other = second(shown), *third = shown.root->property("third").value<QQuickWindow*>();
		auto* content = opens(shown, files::plan);
		content->setEditing(true);
		CHECK(content->overwrite(0, "MINE") && third->close() && gone(third));
		CHECK(!other->close() && asksOf(other, plan) && !unsaved(shown.window));
		answer(unsaved(other), "accept");
		CHECK(gone(other) && shown.window->isVisible() && !content->modified() && files::read(copyIn(shown, files::plan)).startsWith("MINE"));
		CHECK(shown.window->close() && gone(shown.window) && shown.quiet());
	}
	// The tabs are in a window that belongs to the other: that one ends the program, and is asked.
	{
		Shown shown(body(QStringLiteral("    Label { text: 'values' }"), files::tabsAlone).replace(QStringLiteral("transientParent: null; "), QString()), {.who = Who::Store, .more = changes});
		auto* other = second(shown);
		auto* content = opens(shown, files::plan);
		content->setEditing(true);
		CHECK(content->overwrite(0, "MINE"));
		other->hide();
		CHECK(!shown.window->close() && asksOf(shown.window, plan));
		answer(unsaved(shown.window), "accept");
		CHECK(gone(shown.window) && files::read(copyIn(shown, files::plan)).startsWith("MINE") && shown.quiet());
	}
	// Two devices, each with edits: one after the other, and a Cancel at the second asks of both again.
	{
		files::Address there(Who::OtherStore);
		Shown shown(QStringLiteral("    TelemetrySession { id: b; objectName: 'b'; host: '127.0.0.1'; port: %1; allowChanges: true; files.folder: dev.files.folder }\n"
		                           "    ColumnLayout { anchors.fill: parent; TelemetryFilesTabs { files: dev.files } TelemetryFilesTabs { files: b.files } }").arg(there.port()),
		            {.who = Who::Store, .more = changes});
		auto* b = shown.root->findChild<ux::TelemetrySession*>(QStringLiteral("b"));
		CHECK(files::connects(*b));
		auto* first = opens(shown, files::plan);
		CHECK(await([&] { return b->files()->list()->fileCount() > 0 && !b->files()->list()->loading(); }) && b->files()->open(files::note) && files::idle(*b->files()));
		auto* next = b->files()->opened()->contentFor(b->files()->deviceFolder() + files::note);
		CHECK(next);
		first->setEditing(true);
		next->setEditing(true);
		CHECK(first->overwrite(0, "MINE") && next->overwrite(0, "HIS") && !shown.window->close());
		CHECK(await([&] { return unsaved(shown.window) != nullptr; }));
		const auto one = unsaved(shown.window)->property("names").toStringList();
		answer(unsaved(shown.window), "accept");
		CHECK(asksOf(shown.window, one == plan ? QStringList{QStringLiteral("note.txt")} : plan));
		answer(unsaved(shown.window), "reject");
		CHECK(shown.window->isVisible() && !shown.window->close() && await([&] { return unsaved(shown.window) != nullptr; }));
		answer(unsaved(shown.window), "discarded");
		CHECK(gone(shown.window) && !first->modified() && !next->modified() && shown.quiet());
	}
}

// ---- what a panel has shown, and shows no more ----
void leavesGone()
{
	const QStringList plan{QStringLiteral("plan.csv")};
	struct Way {
		const char* name;
		QString body, script;
	};
	const auto tabs = QStringLiteral("TelemetryFilesTabs { files: root.which }"), with = QStringLiteral("    property var which: dev.files\n    TelemetrySession { id: b; host: '127.0.0.1' }\n");
	const std::vector<Way> ways{
	    {"none", with + QStringLiteral("    ColumnLayout { anchors.fill: parent; ") + tabs + QStringLiteral(" }"), QStringLiteral("root.which = null")},
	    {"another session's", with + QStringLiteral("    ColumnLayout { anchors.fill: parent; ") + tabs + QStringLiteral(" }"), QStringLiteral("root.which = b.files")},
	    {"unloaded", with + QStringLiteral("    Loader { id: page; anchors.fill: parent; sourceComponent: ") + tabs + QStringLiteral(" }"), QStringLiteral("page.active = false")},
	    {"popped", with + QStringLiteral("    StackView { id: pages; anchors.fill: parent; initialItem: Item {} Component { id: page; ") + tabs + QStringLiteral(" } Component.onCompleted: push(page) }"), QStringLiteral("pages.pop(null, StackView.Immediate)")}};
	for (const auto& way : ways)
		for (const bool writing : {false, true}) {
			Shown shown(way.body, {.who = Who::Store, .more = changes});
			auto* content = opens(shown, files::plan);
			const auto file = copyIn(shown, files::plan);
			if (writing) {
				auto mine = files::read(file);
				mine[500] = '#';
				CHECK(files::write(file, mine));
				ux::DeviceBytes::changed();
				content->reload();
				CHECK(shown.files->write(files::plan) && await([&] { return shown.item("filesQuestionWrite"); }));
				shown.address.slow(300);
				shown.click("filesQuestionWrite");
				CHECK(await([&] { return !shown.files->writing().isEmpty(); }));
			} else {
				content->setEditing(true);
				CHECK(content->overwrite(0, "MINE"));
			}
			shown.run(way.script);
			QTest::qWait(50);
			const bool closed = shown.window->close();
			const bool asked = !closed && (writing ? await([&] { return in(shown.window, "filesCutNow") != nullptr; }, 1500) : asksOf(shown.window, plan));
			if (!asked)
				std::printf("  %s, %s: closed without a word\n", way.name, writing ? "a write" : "edits");
			CHECK(asked);
			if (writing) {
				shown.click("filesCutWait");
				CHECK(gone(shown.window, 10000) && shown.address.held(Who::Store, files::plan) == files::read(file));
			} else {
				answer(unsaved(shown.window), "accept");
				CHECK(gone(shown.window) && files::read(file).startsWith("MINE"));
			}
			CHECK(shown.quiet());
		}
}

// Two devices of one kind, one after the other at one address, and the same file of both open: what is offered over a copy is for its own device, and the question tells the two apart.
void twoDevices()
{
	Shown shown(row, {.width = 1400, .who = Who::Store, .more = changes});
	const auto edited = [&](Who who, const char* with) {
		CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }) && shown.files->open(files::plan) && shown.idle());
		const auto place = shown.dir.filePath(QStringLiteral("devices/") + files::folderOf(who) + files::plan);
		auto* content = shown.files->opened()->contentFor(place);
		CHECK(content);
		content->setEditing(true);
		CHECK(content->overwrite(0, with) && content->save().isEmpty());
		return place;
	};
	const auto first = edited(Who::Store, "FIRST");
	// And the first one's own file beside it.
	shown.address.change(Who::Store, files::plan, '!');
	CHECK(shown.files->openBeside(files::plan) && shown.idle() && await([&] { return shown.item("fileNoteReplace"); }));
	const auto latest = shown.fileShown()->localFile();
	CHECK(latest != first);
	shown.address.turn(Who::OtherStore);
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
	shown.connects();
	const auto second = edited(Who::OtherStore, "OTHER");
	CHECK(shown.tabs().size() == 3 && shown.fileShown()->localFile() == second && await([&] { return shown.item("fileViewerWrite") && shown.item("fileViewerWrite")->isEnabled(); }));
	// Its own: by name and by what tells it from the other.
	shown.click("fileViewerWrite");
	CHECK(await([&] { return shown.item("filesQuestionWrite"); }));
	const auto title = shown.root->findChild<QObject*>(QStringLiteral("filesQuestion"))->property("title").toString();
	std::printf("  %s\n", qPrintable(title));
	CHECK(title.contains(QStringLiteral("S-0002")));
	shown.key(Qt::Key_Escape);
	CHECK(await([&] { return !shown.item("filesQuestionWrite"); }));
	const auto front = [&](const QString& place) {
		for (auto* each : shown.tabs())
			if (each->property("place").toString() == place)
				shown.press(each);
		CHECK(await([&] { return shown.fileShown() && shown.fileShown()->localFile() == place; }));
	};
	// The first one's own file has nothing to do with this one: it does not go over any copy now.
	front(latest);
	CHECK(await([&] { return shown.item("fileNoteOpenCopy"); }) && !shown.item("fileNoteReplace"));
	// The first one's copy in front, and it is not there: neither the button, nor the menu, nor the keys, nor a call that names it.
	front(first);
	// And the list, which is this one's, has not chosen its file of the same path.
	CHECK(shown.files->list()->selectedPaths().isEmpty());
	std::printf("  %s\n", qPrintable(shown.item("fileViewerWrite") ? shown.text("fileViewerWrite", "disabledReason") : QStringLiteral("no button")));
	CHECK(!shown.item("fileViewerWrite") || !shown.item("fileViewerWrite")->isEnabled());
	shown.press(shown.tabs()[0], Qt::RightButton);
	auto* item = shown.root->findChild<QObject*>(QStringLiteral("fileTabMenuWrite"));
	CHECK(item && !item->property("enabled").toBool());
	shown.key(Qt::Key_Escape);
	const auto before = shown.address.written();
	QMetaObject::invokeMethod(shown.viewer(), "writeRequested");
	QTest::qWait(50);
	CHECK(shown.files->question().isEmpty() && shown.address.written() == before);
	// Nor is the second one's file read into the first one's copy, or the other way, from the line over the device's own.
	CHECK(files::read(first).startsWith("FIRST") && files::read(second).startsWith("OTHER") && shown.quiet());
}

// ---- in the middle of a write ----
void leavesWriting()
{
	const auto told = [](const Shown& shown) { return shown.root->property("told").toStringList(); };
	const QStringList once{QStringLiteral("closing")};
	// Begun, and a piece of it is there.
	const auto begins = [](Shown& shown, Wrong wrong = Wrong::Nothing, int slow = 120) {
		(void)opens(shown, files::plan);
		auto mine = files::read(copyIn(shown, files::plan));
		for (int at = 500; at < mine.size(); at += 400)
			mine[at] = '#';
		CHECK(files::write(copyIn(shown, files::plan), mine));
		ux::DeviceBytes::changed();
		shown.fileShown()->reload();
		shown.address.goesWrong(wrong);
		CHECK(shown.files->write(files::plan) && await([&] { return shown.item("filesQuestionWrite"); }));
		shown.address.slow(slow);
		const auto before = shown.address.written();
		shown.click("filesQuestionWrite");
		CHECK(await([&] { return shown.address.written() > before; }) && shown.files->writing() == QStringList{files::plan});
		return mine;
	};
	const auto asked = [](const Shown& shown) { return await([&] { return in(shown.window, "filesCutNow") != nullptr; }, 1500); };
	const auto held = [](const Shown& shown) { return shown.address.held(Who::Store, files::plan); };
	const Shown::With with{.who = Who::Store, .more = changes};
	// To wait: it closes by itself, and all of it is there.
	{
		Shown shown(row + closing, with);
		const auto mine = begins(shown);
		CHECK(!shown.window->close() && asked(shown) && told(shown).isEmpty());
		calm(shown.window);
		std::printf("  %s | %s\n", qPrintable(shown.root->findChild<QObject*>(QStringLiteral("filesCut"))->property("title").toString()), qPrintable(shown.text("filesCutWords")));
		CHECK(shown.item("filesCutWait")->hasActiveFocus());
		shown.picture(QStringLiteral("leaving-write"));
		shown.click("filesCutWait");
		CHECK(!shown.item("filesCutWait") && shown.item("filesCutCancel")->hasActiveFocus() && shown.window->isVisible());
		shown.picture(QStringLiteral("leaving-write-waits"));
		CHECK(!shown.window->close());
		CHECK(gone(shown.window, 8000) && held(shown) == mine && told(shown) == once && shown.files->writing().isEmpty() && shown.quiet());
	}
	// To stay: it goes on, and the window too.
	{
		Shown shown(row + closing, with);
		const auto mine = begins(shown);
		CHECK(!shown.window->close() && asked(shown));
		shown.key(Qt::Key_Escape);
		CHECK(shown.idle() && held(shown) == mine);
		QTest::qWait(150);
		CHECK(shown.window->isVisible() && !in(shown.window, "filesCutNow") && shown.window->close() && gone(shown.window) && shown.quiet());
	}
	// Not answered, and it ends well: there is nothing left to ask.
	{
		Shown shown(row + closing, with);
		const auto mine = begins(shown);
		CHECK(!shown.window->close() && asked(shown) && gone(shown.window, 8000) && held(shown) == mine && told(shown) == once && shown.quiet());
	}
	// To close now: at once.
	{
		Shown shown(row + closing, with);
		(void)begins(shown, Wrong::Nothing, 500);
		CHECK(!shown.window->close() && asked(shown));
		shown.click("filesCutNow");
		CHECK(gone(shown.window, 500) && shown.files->writing().size() == 1 && told(shown) == once && shown.quiet());
	}
	// To close now, and the program itself does not let it: that was said of this once, and it is asked again.
	{
		Shown shown(row + QStringLiteral("\n    onClosing: close => { root.told = root.told.concat(['closing']); close.accepted = root.told.length > 1 }"), with);
		(void)begins(shown, Wrong::Nothing, 500);
		CHECK(!shown.window->close() && asked(shown));
		shown.click("filesCutNow");
		CHECK(await([&] { return told(shown) == once; }, 500) && shown.window->isVisible() && !in(shown.window, "filesCutNow") && shown.files->writing().size() == 1);
		CHECK(!shown.window->close() && asked(shown) && told(shown) == once);
		shown.click("filesCutNow");
		CHECK(gone(shown.window, 500) && told(shown).size() == 2 && shown.quiet());
	}
	// Waited for, and it is cut or refused: the window stays and asks what is to be done.
	for (const auto wrong : {Wrong::RefusesLater, Wrong::LosesLater}) {
		Shown shown(row + closing, with);
		(void)begins(shown, wrong);
		CHECK(!shown.window->close() && asked(shown));
		shown.click("filesCutWait");
		CHECK(await([&] { return !in(shown.window, "filesCutNow"); }, 8000));
		QTest::qWait(300);
		CHECK(shown.window->isVisible() && told(shown).isEmpty());
		if (wrong == Wrong::RefusesLater)
			CHECK(await([&] { return shown.item("filesQuestionPutBack"); }));
		else
			CHECK(shown.item("deviceFileTransferWriteAnyway") && shown.logged().value(0).contains(QStringLiteral("part old, part new")));
		// What waited then does not close it later.
		if (shown.item("filesQuestionCancel"))
			shown.click("filesQuestionCancel");
		QTest::qWait(200);
		CHECK(shown.window->isVisible() && shown.window->close() && gone(shown.window) && shown.quiet());
	}
	// With edits in another file: first those, and then it waits by itself.
	{
		Shown shown(row + closing, with);
		auto* text = opens(shown, files::note);
		const auto mine = begins(shown);
		text->setEditing(true);
		CHECK(text->overwrite(0, "MINE") && !shown.window->close() && asksOf(shown.window, {QStringLiteral("note.txt")}) && !in(shown.window, "filesCutNow"));
		answer(unsaved(shown.window), "accept");
		CHECK(asked(shown));
		shown.click("filesCutWait");
		CHECK(gone(shown.window, 8000) && held(shown) == mine && files::read(copyIn(shown, files::note)).startsWith("MINE") && told(shown) == once && shown.quiet());
	}
	// A window that is not the last closes: the write goes on in the other.
	{
		Shown shown(row + QStringLiteral("\n    property alias second: second\n    TelemetryWindow { id: second; transientParent: null; width: 900; height: 480; visible: true; TelemetryFilesTabs { files: dev.files; anchors.fill: parent } }"), with);
		const auto mine = begins(shown);
		auto* other = shown.root->property("second").value<QQuickWindow*>();
		CHECK(other->close() && gone(other) && shown.files->writing().size() == 1 && shown.idle() && held(shown) == mine && shown.quiet());
	}
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::leavingScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"panel-edits", edits}, {"panel-own-undo", ownUndo}, {"panel-own-write", ownWrite}, {"panel-written", written}, {"panel-asks-alone", asksAlone}, {"panel-earlier", earlier}, {"panel-leaves", leaves}, {"panel-leaves-one", leavesOne}, {"panel-leaves-writing", leavesWriting}, {"panel-leaves-gone", leavesGone}, {"panel-two-devices", twoDevices}};
	return all;
}
