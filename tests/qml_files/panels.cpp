// The two panels of the device's files in windows, over a thermostat with a day's work of files: what two people tried who
// had never seen them - an arrow that marks one tab and shows another, Ctrl+Tab that walks out of a table, a file that
// only waits, a reason that is cut - and every state at every width. MIT.
#include "../support/PlainContrast.hpp"
#include "Shown.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <Telemetry/UX/EventLog.hpp>
#include <Telemetry/UX/FileContent.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTranslator>
#include <QtGui/QClipboard>
#include <QtCore/QScopeGuard>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QStyleHints>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExpression>
#include <algorithm>

namespace ux = telemetry::ux;
using checks::calm;
using checks::visual;
using files::Shown;
using files::descriptor;
using files::listAlone;
using files::row;
using files::shots;
using files::stacked;
using files::tabsAlone;
using files::Address;
using files::await;
using files::Who;
using Files = ux::TelemetryFiles;

namespace {
// What the desktop would be asked to open.
struct Desktop : QObject {
	Q_OBJECT
public:
	QList<QUrl> opened;
	Q_INVOKABLE void open(const QUrl& url) { opened << url; }
};

// ---- 1. one file ----
void oneFile()
{
	Shown shown(row);
	// Of each kind there is: Descriptor, Values, Capability, Modbus map, JSON, Table, Text, Hex.
	const QStringList kinds{descriptor, QStringLiteral("/telemetry/values.bin"), QStringLiteral("/telemetry/read-many.bin"), QStringLiteral("/telemetry/modbus.bin"),
	                        files::json, files::week, files::notes, files::big};
	// The connection's own folder begins folded, and folds open like any.
	CHECK(!shown.listed(descriptor));
	shown.press(shown.listed(QStringLiteral("/telemetry")), Qt::LeftButton, {}, true);
	shown.key(Qt::Key_Right);
	CHECK(shown.listed(descriptor));
	for (const auto& path : kinds) {
		shown.open(path);
		CHECK(shown.one(path));
	}
	// Round from each, forth and back, whatever has the keys in it: a tree, a table, a text, the bytes.
	QStringList views;
	for (qsizetype at = 0; at < kinds.size(); ++at) {
		CHECK(shown.one(kinds[(at + 7) % 8]));
		views << shown.viewer()->property("shownMode").toString();
		shown.key(Qt::Key_Tab, Qt::ControlModifier | Qt::ShiftModifier);
		CHECK(shown.one(kinds[(at + 6) % 8]));
		shown.key(Qt::Key_Tab, Qt::ControlModifier);
		CHECK(shown.one(kinds[(at + 7) % 8]));
		shown.key(Qt::Key_Tab, Qt::ControlModifier);
	}
	views.removeDuplicates();
	CHECK(views.size() == 4 && shown.one(files::big));
	// The arrows on the tabs: the next is in front at once, and the keys stay on the tabs.
	shown.tabs().last()->forceActiveFocus(Qt::TabFocusReason);
	CHECK(shown.one(files::big, true));
	shown.key(Qt::Key_Left);
	CHECK(shown.one(files::notes, true));
	shown.key(Qt::Key_Home);
	CHECK(shown.one(descriptor, true));
	shown.key(Qt::Key_Left);
	CHECK(shown.one(descriptor, true));
	shown.key(Qt::Key_Right);
	CHECK(shown.one(kinds[1], true));
	shown.key(Qt::Key_End);
	CHECK(shown.one(files::big, true));
	shown.key(Qt::Key_Right);
	CHECK(shown.one(files::big, true));
	shown.key(Qt::Key_Down);
	CHECK(shown.one(files::big));
	// A click, a file that is open already, one from the list.
	shown.press(shown.tabs()[2]);
	CHECK(shown.one(kinds[2]));
	shown.open(files::week);
	CHECK(shown.one(files::week) && shown.tabs().size() == 8);
	// Closed: the next one is in front, or the one before where it was the last.
	shown.key(Qt::Key_W, Qt::ControlModifier);
	CHECK(shown.one(files::notes) && shown.tabs().size() == 7);
	shown.press(shown.tabs().last());
	shown.press(visual(shown.tabs().last(), "fileTabClose"));
	CHECK(shown.one(files::notes) && shown.tabs().size() == 6);
	// One before it is closed, and one behind it.
	shown.press(shown.tabs()[3]);
	CHECK(shown.one(kinds[3]));
	shown.press(shown.tabs()[0], Qt::MiddleButton);
	CHECK(shown.one(kinds[3]) && shown.tabs().size() == 5);
	shown.press(shown.tabs()[4], Qt::MiddleButton);
	CHECK(shown.one(kinds[3]) && shown.tabs().size() == 4);
	// The others, by the menu.
	shown.press(shown.tabs()[1], Qt::RightButton);
	CHECK(shown.menu("fileTabMenu"));
	shown.picks("fileTabMenu", "fileTabMenuCloseOthers");
	CHECK(shown.one(kinds[2]) && shown.tabs().size() == 1);
	// Closed by the program behind the panel's back.
	shown.open(files::notes);
	shown.open(files::json);
	shown.files->opened()->close(0);
	CHECK(shown.one(files::json) && shown.tabs().size() == 2);
	shown.files->opened()->close(1);
	CHECK(await([&] { return shown.tabs().size() == 1 && shown.fileShown() && shown.fileShown()->devicePath() == files::notes; }));
	shown.press(shown.tabs()[0]);
	CHECK(shown.one(files::notes));
	// The window narrow, and wide again: the list is a tab, and the file stays in front.
	shown.size(520, 480);
	CHECK(shown.item("tabFiles") && shown.one(files::notes));
	shown.key(Qt::Key_Tab, Qt::ControlModifier);
	CHECK(shown.one({}));
	shown.key(Qt::Key_Tab, Qt::ControlModifier);
	CHECK(shown.one(files::notes));
	// With the keys in the list it is the list that is in front, and they stay in it.
	shown.key(Qt::Key_F6);
	CHECK(shown.one({}));
	shown.size(1200, 480);
	CHECK(!shown.item("tabFiles") && await([&] { return shown.keysIn("filesList") && shown.fileShown() && shown.fileShown()->devicePath() == files::notes; }));
	shown.size(520, 480);
	CHECK(shown.one({}));
	shown.size(1200, 480);
	shown.key(Qt::Key_F6);
	CHECK(shown.one(files::notes));
	// The last one closed: the keys are in the list.
	shown.key(Qt::Key_W, Qt::ControlModifier);
	CHECK(shown.tabs().isEmpty() && await([&] { return shown.keysIn("filesList"); }) && shown.text("fileTabsEmpty") == QStringLiteral("Double-click a file in the list to open it here."));
	// Several at once: the last is in front, and all of them stay chosen.
	shown.press(shown.listed(files::week));
	shown.press(shown.listed(files::notes), Qt::LeftButton, Qt::ControlModifier);
	shown.key(Qt::Key_Return);
	CHECK(shown.idle() && await([&] { return shown.tabs().size() == 2 && shown.fileShown() && shown.fileShown()->devicePath() == files::notes && shown.keysIn(shown.viewer()); }));
	CHECK(shown.files->list()->selectedCount() == 2 && shown.text("filesSummary").startsWith(QStringLiteral("2 selected, ")));
	shown.key(Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(shown.tabs().isEmpty() && shown.quiet());
}

// ---- 2. the two bare lines ----
void bareLines()
{
	const auto within = [](const char* open, const char* close = "}") {
		return QStringLiteral("    %1 TelemetryFilesPanel { files: dev.files } TelemetryFilesTabs { files: dev.files } %2").arg(QLatin1String(open), QLatin1String(close));
	};
	struct Place {
		const char* name;
		QString body;
		bool gives;
	};
	int looked = 0;
	for (const auto& place : {Place{"row", within("RowLayout { anchors.fill: parent; spacing: 0;"), true}, Place{"grid", within("GridLayout { anchors.fill: parent; columns: 2; columnSpacing: 0;"), true},
	                          Place{"split", within("SplitView { anchors.fill: parent;"), true}, Place{"column", within("ColumnLayout { anchors.fill: parent; spacing: 0;"), false},
	                          Place{"item", within("Item { anchors.fill: parent;"), false}}) {
		Shown shown(place.body);
		const auto em = shown.run(QStringLiteral("Type.bodyPixels")).toReal();
		// Not by the mouse: in an Item the two lie over one another.
		for (const auto& path : {files::week, files::notes, files::json})
			shown.files->list()->select(shown.files->list()->indexOfPath(path), true);
		// Folded by hand, so it is the same list wherever it goes.
		QMetaObject::invokeMethod(shown.item("deviceFilesTree"), "collapse", Q_ARG(int, shown.listed(QStringLiteral("/logs"))->property("row").toInt()));
		calm(shown.window);
		CHECK(!shown.listed(files::week));
		std::map<int, bool> beside;
		const auto look = [&](int width) {
			shown.size(width, 480);
			const auto lists = shown.items("filesList");
			const bool asTab = shown.item("tabFiles") != nullptr, panel = shown.item("filesHeader") != nullptr;
			if (lists.size() != 1 || asTab == panel || (!place.gives && asTab)) {
				std::printf("  %s, %d px: %d lists, tab %d, panel %d\n", place.name, width, int(lists.size()), asTab, panel);
				CHECK(!"the list is once and only once there");
			}
			if (place.gives)
				CHECK(panel == (width >= 25 * em + 24 * em));
			if (shown.files->list()->selectedCount() != 3)
				std::printf("  %s, %d px: %s\n", place.name, width, qPrintable(shown.files->list()->selectedPaths().join(QLatin1Char(' '))));
			CHECK(shown.files->list()->selectedCount() == 3 && !shown.listed(files::week) && shown.listed(files::notes));
			// It changes place at the same width both ways.
			const auto [at, first] = beside.try_emplace(width, panel);
			CHECK(first || at->second == panel);
			const auto right = lists[0]->mapToScene(QPointF(lists[0]->width(), 0)).x();
			CHECK(lists[0]->width() >= 14 * em - 2 && (right <= width + 0.5 || qstrcmp(place.name, "item") == 0));
			++looked;
		};
		for (int width = 1200; width >= 300; width -= 50)
			look(width);
		for (int width = 300; width <= 1200; width += 50)
			look(width);
		if (place.gives)
			for (int width : {int(49 * em) + 1, int(49 * em) - 1, int(49 * em) + 1})
				look(width);
		if (!shown.quiet())
			std::printf("  %s\n", place.name);
		CHECK(shown.quiet());
	}
	std::printf("  %d sizes\n", looked);
	// On a page that is not to be seen they hold no window open, and the list has its width where there is room.
	Shown paged(QStringLiteral("    StackLayout { id: pages; anchors.fill: parent; Label { text: 'first' } RowLayout { id: page; spacing: 0; TelemetryFilesPanel { files: dev.files } TelemetryFilesTabs { files: dev.files } } }"));
	paged.run(QStringLiteral("pages.currentIndex = 1"));
	CHECK(await([&] { return paged.item("filesList"); }) && std::abs(paged.item("filesPanel")->width() - 25 * paged.run(QStringLiteral("Type.bodyPixels")).toReal()) < 1);
	paged.run(QStringLiteral("pages.currentIndex = 0"));
	paged.size(400, 480);
	CHECK(paged.run(QStringLiteral("page.width")).toReal() <= 1200);
	paged.run(QStringLiteral("pages.currentIndex = 1"));
	CHECK(await([&] { return paged.item("tabFiles") && paged.items("filesList").size() == 1; }) && paged.run(QStringLiteral("page.width")).toReal() <= 400.5 && paged.quiet());
	// In a row of the program's own that holds no tabs the list stays; made and taken away while the window is there.
	Shown shown(QStringLiteral("    RowLayout { anchors.fill: parent; Label { text: 'own' } TelemetryFilesPanel { files: dev.files } Loader { id: later; active: false; sourceComponent: TelemetryFilesTabs { files: dev.files } } }"), {.width = 320});
	CHECK(shown.items("filesList").size() == 1 && !shown.item("tabFiles") && shown.item("filesList")->width() > 200);
	shown.run(QStringLiteral("later.active = true"));
	CHECK(shown.items("filesList").size() == 1);
	shown.run(QStringLiteral("later.active = false"));
	CHECK(shown.items("filesList").size() == 1 && shown.quiet());
	// The list's panel goes while the tabs have its list: they have one of their own then, with what was chosen; and it comes back.
	Shown other(QStringLiteral("    RowLayout { anchors.fill: parent; Repeater { id: later; model: 1; TelemetryFilesPanel { files: dev.files } } TelemetryFilesTabs { files: dev.files } }"), {.width = 420});
	CHECK(await([&] { return other.items("filesList").size() == 1; }));
	other.press(other.listed(files::notes));
	other.run(QStringLiteral("later.model = 0"));
	CHECK(await([&] { return other.items("filesList").size() == 1 && other.item("tabFiles"); }) && other.files->list()->selectedPaths() == QStringList{files::notes});
	other.open(files::notes);
	other.run(QStringLiteral("later.model = 1"));
	CHECK(other.fileShown() && other.items("filesList").isEmpty());
	other.click("tabFiles");
	CHECK(await([&] { return other.items("filesList").size() == 1; }) && other.one({}) && other.quiet());
}

// ---- 3. copies ----
void copiesHere()
{
	Shown shown(row);
	const auto bytes = [&](const QString& path) { return files::read(shown.copyOf(path)); };
	const auto device = [](const QString& path) { return files::bytesOf(Who::Kitchen, path); };
	for (const auto& path : {files::week, files::json, files::notes})
		shown.open(path);
	CHECK(bytes(files::json) == device(files::json));
	shown.change(files::json);
	const auto mine = bytes(files::json);
	CHECK(mine != device(files::json));
	// Its row says so, over all of it, and Properties.
	CHECK(await([&] { return visual(shown.listed(files::json), "deviceFileCopyDiffers"); }));
	CHECK(shown.listed(files::json)->property("copyTip") == QStringLiteral("Your copy on this computer has 1 changed byte. Opening the file leaves it as it is."));
	// Opened again: beside it, at once told apart, and the copy as it was.
	shown.open(files::json);
	const auto when = QLocale().toString(QTime::currentTime(), QLocale::ShortFormat).left(3);
	CHECK(shown.tabNames().contains(QStringLiteral("settings.json your copy")) && shown.one(files::json));
	CHECK(await([&] { return shown.tabNames().last().startsWith(QStringLiteral("settings.json device, ") + when); }));
	CHECK(bytes(files::json) == mine && files::read(shown.latestOf(files::json)) == device(files::json));
	std::printf("  %s\n", qPrintable(shown.text("fileNoteWords")));
	CHECK(shown.text("fileNoteWords") == QStringLiteral("This is the device's file. 9imit: only in your copy, and 1 more is different. Your copy on this computer stays as it is."));
	CHECK(shown.viewer()->property("stateText").toString().startsWith(QStringLiteral("The device's file · read ")));
	CHECK(!shown.run(QStringLiteral("dev.files.question.number")).isValid());
	shown.picture(QStringLiteral("beside"));
	// The copy itself, and Read again from it: the device's file beside it once more.
	shown.click("fileNoteOpenCopy");
	CHECK(shown.fileShown()->localFile() == shown.copyOf(files::json) && shown.one(files::json) && !shown.item("fileNoteWords"));
	CHECK(shown.viewer()->property("stateText") == QStringLiteral("Changed on this computer · 1 byte differs from the device's"));
	shown.key(Qt::Key_R, Qt::ControlModifier);
	CHECK(shown.idle() && await([&] { return shown.fileShown()->localFile() == shown.latestOf(files::json); }) && shown.one(files::json) && bytes(files::json) == mine);
	CHECK(shown.tabs().size() == 4);
	// Replace, and Cancel: nothing. Esc is Cancel, and gives the keys back.
	shown.click("fileNoteReplace");
	CHECK(await([&] { return shown.item("filesQuestionWords"); }));
	const auto question = shown.text("filesQuestionWords");
	std::printf("  %s\n", qPrintable(question));
	CHECK(question.startsWith(QStringLiteral("1 byte of it was changed, last at ")) && question.endsWith(QStringLiteral(". The change will be lost.")));
	CHECK(await([&] { return shown.keysIn("filesQuestionCancel"); }) && shown.items("filesQuestionWords").size() == 1);
	shown.picture(QStringLiteral("question-copy"));
	shown.key(Qt::Key_Escape);
	CHECK(await([&] { return !shown.item("filesQuestionWords"); }) && bytes(files::json) == mine && shown.tabs().size() == 4 && await([&] { return shown.keysIn("fileTabs"); }));
	shown.click("fileNoteReplace");
	CHECK(await([&] { return shown.item("filesQuestionReplace"); }));
	// The button that asks stands there too, at some width: the second press of a double click is no answer, here or beside it.
	shown.press(shown.item("filesQuestionReplace"));
	QTest::mouseClick(shown.window, Qt::LeftButton, {}, QPoint(4, shown.window->height() - 4));
	CHECK(shown.item("filesQuestionReplace") && bytes(files::json) == mine);
	shown.click("filesQuestionReplace");
	CHECK(shown.idle() && await([&] { return shown.tabs().size() == 3; }) && shown.one(files::json) && bytes(files::json) == device(files::json));
	CHECK(shown.fileShown()->localFile() == shown.copyOf(files::json) && !shown.item("fileNoteWords") && shown.tabNames().contains(QStringLiteral("settings.json")));
	// Five at once, two of them with a changed copy: five in front of the person, none asked about.
	shown.key(Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
	shown.change(files::week);
	shown.change(files::notes);
	const auto weekHere = bytes(files::week), notesHere = bytes(files::notes);
	shown.press(shown.listed(files::week));
	for (const auto& path : {files::day, files::json, files::notes, QStringLiteral("/config/events.csv")})
		shown.press(shown.listed(path), Qt::LeftButton, Qt::ControlModifier);
	shown.key(Qt::Key_Return);
	CHECK(await([&] { return shown.tabs().size() == 5; }) && shown.idle() && bytes(files::week) == weekHere && bytes(files::notes) == notesHere);
	CHECK(files::read(shown.latestOf(files::week)) == device(files::week) && files::read(shown.latestOf(files::notes)) == device(files::notes) && bytes(files::day) == device(files::day));
	CHECK(shown.tabNames().filter(QStringLiteral("device")).size() == 2);
	// Two files of one name say their folder.
	CHECK(shown.tabNames().contains(QStringLiteral("events.csv config")) && shown.tabNames().filter(QStringLiteral("events.csv logs, device")).size() == 1);
	shown.picture(QStringLiteral("five"));
	// Three readings with one change on the device keep two versions.
	shown.key(Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
	shown.open(files::notes);
	shown.address.change(Who::Kitchen, files::notes, 'X');
	shown.key(Qt::Key_R, Qt::ControlModifier);
	CHECK(shown.idle());
	shown.key(Qt::Key_R, Qt::ControlModifier);
	CHECK(shown.idle());
	const auto versions = QDir(shown.copyOf(QStringLiteral("/device versions"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
	std::printf("  versions: %s\n", qPrintable(versions.join(QStringLiteral(", "))));
	int ofNotes = 0;
	for (const auto& each : versions)
		ofNotes += QFileInfo::exists(shown.copyOf(QStringLiteral("/device versions/") + each + files::notes));
	CHECK(ofNotes == 2 && bytes(files::notes) == notesHere && shown.quiet());
}

// A copy that is not of today says its day: in the question, at the foot, on the tab.
void days()
{
	Shown shown(row);
	shown.open(files::json);
	shown.change(files::json);
	const auto yesterday = QDateTime(QDate::currentDate().addDays(-1), QTime(16, 42));
	const auto age = [&](const QString& file) {
		QFile it(file);
		CHECK(it.open(QIODevice::ReadWrite) && it.setFileTime(yesterday, QFileDevice::FileModificationTime));
	};
	age(shown.copyOf(files::json));
	shown.open(files::json);
	const auto said = QLocale().toString(yesterday, QLocale::ShortFormat);
	std::printf("  %s\n", qPrintable(said));
	shown.click("fileNoteReplace");
	CHECK(await([&] { return shown.item("filesQuestionWords"); }));
	const auto words = shown.text("filesQuestionWords");
	std::printf("  %s\n", qPrintable(words));
	CHECK(words.contains(yesterday.toString(QStringLiteral("yy"))) && words.contains(QStringLiteral("42")));
	shown.click("filesQuestionCancel");
	// The device's file as it was read yesterday, opened from the disk.
	age(shown.latestOf(files::json));
	CHECK(await([&] { shown.files->opened()->open(shown.latestOf(files::json), files::json); calm(shown.window); return shown.tabNames().last().contains(yesterday.toString(QStringLiteral("yy"))); }, 2000));
	CHECK(shown.viewer()->property("stateText").toString().contains(yesterday.toString(QStringLiteral("yy"))));
	shown.picture(QStringLiteral("yesterday"));
	CHECK(shown.quiet());
}

// Another program changes a copy whose tab is open: it is there when the window has the keys again; with edits not saved it
// is left, and a line says so.
void followed()
{
	Shown shown(row);
	shown.open(files::week);
	shown.open(files::notes);
	QQuickWindow other;
	other.resize(200, 100);
	other.show();
	const auto away = [&] {
		other.requestActivate();
		CHECK(await([&] { return QGuiApplication::focusWindow() == &other; }));
	};
	const auto back = [&] {
		shown.window->requestActivate();
		CHECK(await([&] { return QGuiApplication::focusWindow() == shown.window; }));
		QTest::qWait(1);
		calm(shown.window);
	};
	CHECK(shown.viewer()->property("stateText").toString().startsWith(QStringLiteral("Same as the device's")));
	away();
	auto bytes = files::read(shown.copyOf(files::notes));
	bytes[0] = 'W';
	CHECK(files::write(shown.copyOf(files::notes), bytes));
	calm(shown.window);
	CHECK(shown.fileShown()->text().startsWith(QLatin1Char('T')));
	back();
	CHECK(await([&] { return shown.fileShown()->text().startsWith(QLatin1Char('W')); }));
	CHECK(shown.viewer()->property("stateText") == QStringLiteral("Changed on this computer · 1 byte differs from the device's") && visual(shown.listed(files::notes), "deviceFileCopyDiffers"));
	// One that nobody touched is not read again.
	CHECK(shown.fileShown()->devicePath() == files::notes);
	auto* content = shown.fileShown();
	content->setEditing(true);
	CHECK(content->overwrite(1, "x"));
	away();
	bytes[0] = 'V';
	bytes.append("more\n");
	CHECK(files::write(shown.copyOf(files::notes), bytes));
	back();
	CHECK(shown.item("fileChangedOutside") && content->bytes().startsWith("Wx") && shown.tabNames().contains(QStringLiteral("notes.txt ●")));
	shown.picture(QStringLiteral("changed-outside"));
	content->discard();
	CHECK(await([&] { return content->bytes() == bytes && !shown.item("fileChangedOutside"); }) && shown.quiet());
	// Undone, they can be done again over the file as it was, whatever has come to its place.
	content->setEditing(true);
	CHECK(content->overwrite(1, "z") && content->history()->undo() && !content->modified());
	away();
	CHECK(files::write(shown.copyOf(files::notes), "from another program\n"));
	back();
	CHECK(content->history()->redo() && content->modified() && await([&] { return shown.item("fileChangedOutside"); }));
	content->discard();
	CHECK(await([&] { return content->bytes() == "from another program\n"; }));
	// Edits not saved are asked about when their tab is closed.
	content->setEditing(true);
	CHECK(content->overwrite(1, "y"));
	shown.press(shown.viewer());
	shown.key(Qt::Key_W, Qt::ControlModifier);
	auto* unsaved = shown.root->findChild<QObject*>(QStringLiteral("fileTabsUnsaved"));
	CHECK(unsaved && unsaved->property("opened").toBool() && shown.tabs().size() == 2);
	QMetaObject::invokeMethod(unsaved, "reject");
	calm(shown.window);
	CHECK(shown.tabs().size() == 2 && content->modified() && shown.quiet());
}

// ---- 10. what waits, what is cancelled ----
void queue()
{
	Shown shown(row);
	shown.address.slow(12);
	CHECK(shown.files->download(files::big, shown.dir.filePath(QStringLiteral("bench/capture.bin"))));
	CHECK(shown.files->download(files::day, shown.dir.filePath(QStringLiteral("bench/day.csv"))));
	CHECK(await([&] { return shown.items("deviceFileTransfer").size() == 2; }));
	shown.press(shown.listed(files::notes), Qt::LeftButton, {}, true);
	CHECK(await([&] { return shown.text("fileViewerReadingName").startsWith(QStringLiteral("Waiting for capture.bin")); }));
	calm(shown.window);
	CHECK(shown.text("fileViewerFigures") == QStringLiteral("Then notes.txt is read.") && shown.keysIn("fileViewerCancel") && shown.items("deviceFileTransfer").size() == 2);
	CHECK(await([&] { return shown.text("fileViewerReadingName").endsWith(QStringLiteral(" %")); }));
	shown.picture(QStringLiteral("waits"));
	// Cancelled while it waits: no tab, no file.
	shown.click("fileViewerCancel");
	CHECK(await([&] { return shown.tabs().isEmpty(); }) && !QFileInfo::exists(shown.copyOf(files::notes)));
	// Before the download that waits.
	shown.press(shown.listed(files::notes), Qt::LeftButton, {}, true);
	CHECK(await([&] { return shown.fileShown() && shown.fileShown()->loaded(); }, 30000));
	CHECK(!QFileInfo::exists(shown.dir.filePath(QStringLiteral("bench/day.csv"))) && shown.keysIn(shown.viewer()) && !shown.keysIn("fileViewerCancel"));
	// From Cancel, which goes, into the file.
	CHECK(shown.one(files::notes));
	CHECK(shown.idle());
	// Cancel all is of what is listed here; what is opened is not.
	CHECK(shown.files->download(files::big, shown.dir.filePath(QStringLiteral("bench/again.bin"))) && shown.files->download(files::day, shown.dir.filePath(QStringLiteral("bench/again.csv"))));
	shown.press(shown.listed(files::json), Qt::LeftButton, {}, true);
	CHECK(await([&] { return shown.item("deviceFilesCancelAll") && shown.fileShown() && shown.fileShown()->devicePath() == files::json; }));
	shown.click("deviceFilesCancelAll");
	CHECK(await([&] { return shown.fileShown()->loaded(); }) && shown.idle());
	CHECK(!QFileInfo::exists(shown.dir.filePath(QStringLiteral("bench/again.bin"))) && !QFileInfo::exists(shown.dir.filePath(QStringLiteral("bench/again.csv"))));
	QStringList said;
	for (auto* each : shown.items("deviceFileTransferFigures"))
		said << each->property("text").toString();
	CHECK(said.count(QStringLiteral("Cancelled, nothing saved")) >= 1);
	// A file that was open stays, when it is read again and that is cancelled.
	shown.open(files::day);
	shown.address.slow(40);
	shown.key(Qt::Key_R, Qt::ControlModifier);
	CHECK(await([&] { return shown.fileShown()->loading(); }));
	shown.click("fileViewerCancel");
	CHECK(await([&] { return shown.fileShown() && shown.fileShown()->loaded(); }) && shown.fileShown()->devicePath() == files::day && shown.fileShown()->bytes() == files::bytesOf(Who::Kitchen, files::day));
	CHECK(shown.quiet());
}

// Opened before the device has said who it is; and for a folder that is not named yet.
void awaited()
{
	{
		Shown shown(row, {.connects = false});
		shown.address.slow(60);
		CHECK(shown.session->open() && await([&] { return shown.session->connected(); }));
		CHECK(shown.session->connection()->identityState() == telemetry::integration::qt::ConnectionSession::IdentityState::Reading);
		CHECK(shown.files->open(files::notes) && shown.files->awaiting() == QStringList{files::notes});
		calm(shown.window);
		if (!shown.files->awaiting().isEmpty()) {
			CHECK(shown.text("fileTabsWaits") == QStringLiteral("Waiting for the device to say who it is") && shown.text("fileTabsEmptyMore") == QStringLiteral("Then notes.txt is read."));
			shown.picture(QStringLiteral("who"));
		}
		CHECK(await([&] { return shown.files->awaiting().isEmpty(); }) && shown.idle() && await([&] { return shown.tabs().size() == 1; }));
		CHECK(QFileInfo::exists(shown.copyOf(files::notes)));
		// Not after all.
		shown.session->close();
		CHECK(await([&] { return !shown.session->connected(); }) && shown.session->open() && await([&] { return shown.session->connected(); }));
		CHECK(shown.files->open(files::week) && !shown.files->awaiting().isEmpty());
		calm(shown.window);
		if (!shown.files->awaiting().isEmpty())
			CHECK(shown.item("filesAwaitedLine") && shown.text("fileNoteWords") == QStringLiteral("Waiting for the device to say who it is. Then /logs/events.csv is read."));
		QStringList ended;
		QObject::connect(shown.files, &Files::finished, shown.window, [&](const QString& path, const QString& why) { ended << path + QStringLiteral(": ") + why; });
		shown.files->cancelAwaiting();
		CHECK(shown.files->awaiting().isEmpty() && (ended == QStringList{files::week + QStringLiteral(": Cancelled")} || shown.tabs().size() == 2));
		CHECK(shown.quiet());
	}
	// "" keeps nothing: a double click asks where to save.
	{
		Shown shown(row, {.more = QStringLiteral("files.folder: ''")});
		CHECK(shown.text("fileTabsEmpty") == QStringLiteral("A file is opened from a copy on this computer, and this program keeps none:"));
		shown.press(shown.listed(files::notes), Qt::LeftButton, {}, true);
		shown.chooses("filesSaveOne", "selectedFile", shown.dir.filePath(QStringLiteral("mine.txt")));
		CHECK(shown.idle() && files::read(shown.dir.filePath(QStringLiteral("mine.txt"))) == files::bytesOf(Who::Kitchen, files::notes) && shown.tabs().isEmpty());
		shown.press(shown.listed(files::notes), Qt::RightButton);
		CHECK(shown.menuItems("deviceFileMenu").first() == QStringLiteral("Download…"));
		shown.picture(QStringLiteral("no-copies"));
		CHECK(shown.quiet());
	}
	// Whoever hears folderWanted() names one, and the files are opened then; asked once for all of them.
	{
		Shown shown(row + QStringLiteral("\n    Connections { target: dev.files; function onFolderWanted() { root.told = root.told.concat(['wanted']) } }"), {.more = QStringLiteral("files.folder: ''")});
		shown.press(shown.listed(files::notes));
		shown.press(shown.listed(files::week), Qt::LeftButton, Qt::ControlModifier);
		shown.key(Qt::Key_Return);
		CHECK(shown.root->property("told").toStringList() == QStringList{QStringLiteral("wanted")} && shown.tabs().isEmpty());
		shown.files->setFolder(shown.dir.filePath(QStringLiteral("devices")));
		CHECK(await([&] { return shown.tabs().size() == 2; }) && shown.idle() && QFileInfo::exists(shown.copyOf(files::notes)));
		shown.files->setFolder({});
		CHECK(shown.files->open(files::json) && shown.tabs().size() == 2);
		shown.files->cancelAwaiting();
		shown.files->setFolder(shown.dir.filePath(QStringLiteral("devices")));
		QTest::qWait(50);
		CHECK(shown.tabs().size() == 2 && shown.quiet());
	}
}

// ---- 6. Download, and what is asked before something is lost ----
void downloaded()
{
	Desktop desktop;
	QDesktopServices::setUrlHandler(QStringLiteral("file"), &desktop, "open");
	Shown shown(row);
	const auto bench = shown.dir.filePath(QStringLiteral("bench"));
	CHECK(QDir().mkpath(bench));
	// One, by its name beside the picture.
	CHECK(!shown.item("filesDownload")->isEnabled());
	shown.press(shown.listed(files::day));
	CHECK(shown.text("filesSummary") == QStringLiteral("2026-12-25.csv") && shown.text("filesDownload") == QStringLiteral("Download 2026-12-25.csv…"));
	const auto documents = QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
	shown.click("filesDownload");
	auto* one = shown.root->findChild<QObject*>(QStringLiteral("filesSaveOne"));
	CHECK(one->property("currentFolder").toUrl() == documents);
	shown.chooses("filesSaveOne", "selectedFile", bench + QStringLiteral("/day.csv"));
	CHECK(shown.idle() && files::read(bench + QStringLiteral("/day.csv")) == files::bytesOf(Who::Kitchen, files::day));
	CHECK(shown.text("deviceFileTransferFigures") == QStringLiteral("Saved") && shown.item("deviceFileTransferShow")->opacity() == 1);
	CHECK(shown.logged().first().startsWith(QStringLiteral("Files  /logs/2026-12-25.csv saved as ")));
	shown.click("deviceFileTransferShow");
	CHECK(desktop.opened == QList<QUrl>{QUrl::fromLocalFile(bench)});
	// The next begins where that one went, that of an open file too, and of the file and nothing else.
	shown.open(files::week);
	CHECK(shown.text("filesDownload") == QStringLiteral("Download /logs/events.csv…") && shown.text("fileViewerDownload") == QStringLiteral("Download /logs/events.csv…"));
	shown.key(Qt::Key_S, Qt::ControlModifier);
	QObject* mine = nullptr;
	for (auto* each : shown.root->findChildren<QObject*>(QStringLiteral("filesSaveOne")))
		if (each->property("visible").toBool())
			mine = each;
	CHECK(mine && mine->property("currentFolder").toUrl() == QUrl::fromLocalFile(bench) && mine->property("selectedFile").toUrl().fileName() == QStringLiteral("events.csv"));
	shown.chooses("filesSaveOne", "selectedFile", bench + QStringLiteral("/events.csv"));
	CHECK(shown.idle() && files::read(bench + QStringLiteral("/events.csv")) == files::bytesOf(Who::Kitchen, files::week));
	// Among the copies: not there, said in a line, with another try.
	const auto before = files::listed(shown.dir.filePath(QStringLiteral("devices")));
	shown.press(shown.listed(files::day));
	shown.click("filesDownload");
	shown.chooses("filesSaveOne", "selectedFile", shown.copyOf(QStringLiteral("/today.csv")));
	CHECK(shown.text("noticeText") == QStringLiteral("Not saved: that folder holds this program's own copies.") && shown.text("noticeLink") == QStringLiteral("Choose another…"));
	CHECK(files::listed(shown.dir.filePath(QStringLiteral("devices"))) == before && shown.files->saveFolder() == QUrl::fromLocalFile(bench));
	shown.picture(QStringLiteral("own-copies"));
	shown.click("noticeLink");
	shown.chooses("filesSaveOne", "selectedFile", bench + QStringLiteral("/again.csv"));
	CHECK(shown.idle() && QFileInfo::exists(bench + QStringLiteral("/again.csv")) && !shown.item("filesNotice"));
	// Several, some of them there.
	CHECK(files::write(bench + files::notes, "mine") && files::write(bench + files::week, "mine too"));
	const auto all = [&] {
		shown.press(shown.listed(files::notes));
		for (const auto& path : {files::week, files::json, files::day})
			shown.press(shown.listed(path), Qt::LeftButton, Qt::ControlModifier);
		CHECK(shown.text("filesDownload") == QStringLiteral("Download 4 files…"));
		shown.click("filesDownload");
		shown.chooses("filesSaveSeveral", "selectedFolder", bench);
		CHECK(await([&] { return shown.item("filesQuestionWords"); }) && shown.items("filesQuestionWords").size() == 1 && await([&] { return shown.keysIn("filesQuestionCancel"); }));
	};
	all();
	CHECK(shown.text("filesQuestionWords") == QStringLiteral("2 of the 4 are in this folder already. What is there would be lost.") && shown.text("filesQuestionPlace") == QDir::toNativeSeparators(bench));
	CHECK(shown.items("filesQuestionRow").size() == 2 && shown.text("filesQuestionSafe") == QStringLiteral("Skip them") && shown.item("filesQuestionSafe")->property("highlighted").toBool());
	CHECK(shown.item("filesQuestionSafe")->mapToScene(QPointF{}).x() < shown.item("filesQuestionReplace")->mapToScene(QPointF{}).x() &&
	      shown.item("filesQuestionReplace")->mapToScene(QPointF{}).x() < shown.item("filesQuestionCancel")->mapToScene(QPointF{}).x());
	shown.picture(QStringLiteral("question-files"));
	shown.key(Qt::Key_Escape);
	CHECK(shown.idle() && !shown.item("filesQuestionWords") && files::read(bench + files::notes) == "mine" && !QFileInfo::exists(bench + files::json) && await([&] { return shown.keysIn("filesPanel"); }));
	all();
	shown.click("filesQuestionSafe");
	CHECK(shown.idle() && files::read(bench + files::notes) == "mine" && files::read(bench + files::week) == "mine too" && QFileInfo::exists(bench + files::json));
	CHECK(await([&] { return shown.logged().first() == QStringLiteral("Files  2 files saved to ") + QDir::toNativeSeparators(bench); }));
	shown.press(shown.listed(files::notes));
	shown.press(shown.listed(files::week), Qt::LeftButton, Qt::ControlModifier);
	shown.key(Qt::Key_S, Qt::ControlModifier);
	shown.chooses("filesSaveSeveral", "selectedFolder", bench);
	CHECK(await([&] { return shown.item("filesQuestionWords"); }) && shown.text("filesQuestionWords") == QStringLiteral("They are in this folder already. What is there would be lost.") && !shown.item("filesQuestionSafe"));
	// The window made narrow meanwhile asks once.
	shown.size(420, 480);
	CHECK(shown.items("filesQuestionWords").size() == 1);
	shown.picture(QStringLiteral("question-narrow"));
	shown.click("filesQuestionReplace");
	CHECK(shown.idle() && files::read(bench + files::notes) == files::bytesOf(Who::Kitchen, files::notes) && files::read(bench + files::week) == files::bytesOf(Who::Kitchen, files::week));
	// The desktop's window is answered when another device is there, or none.
	shown.size(1200, 480);
	for (const bool other : {true, false}) {
		shown.press(shown.listed(files::day));
		shown.click("filesDownload");
		shown.session->close();
		CHECK(await([&] { return !shown.session->connected(); }));
		if (other)
			shown.connects();
		shown.chooses("filesSaveOne", "selectedFile", bench + QStringLiteral("/late.csv"));
		CHECK(shown.idle() && !QFileInfo::exists(bench + QStringLiteral("/late.csv")));
		CHECK(shown.text("noticeText") == (other ? QStringLiteral("2026-12-25.csv not downloaded: the connection is another one now. Choose again.")
		                                         : QStringLiteral("2026-12-25.csv not downloaded: the connection has ended. Connect and choose again.")));
		if (!other)
			shown.connects();
	}
	// The second question opens where the first one stood: the second press of a double click does not answer it, Esc does.
	const auto again = shown.dir.filePath(QStringLiteral("again"));
	CHECK(files::write(again + files::notes, "mine") && files::write(bench + files::notes, "mine"));
	CHECK(shown.files->downloadInto({files::notes}, bench) && shown.files->downloadInto({files::notes}, again) && await([&] { return shown.item("filesQuestionReplace"); }));
	CHECK(shown.text("filesQuestionPlace") == QDir::toNativeSeparators(bench) && shown.text("filesQuestionWords") == QStringLiteral("It is in this folder already. What is there would be lost."));
	shown.click("filesQuestionReplace");
	CHECK(await([&] { return shown.text("filesQuestionPlace") == QDir::toNativeSeparators(again); }));
	shown.press(shown.item("filesQuestionReplace"));
	CHECK(shown.idle() && shown.text("filesQuestionPlace") == QDir::toNativeSeparators(again) && files::read(again + files::notes) == "mine");
	shown.key(Qt::Key_Escape);
	CHECK(await([&] { return !shown.item("filesQuestionPlace"); }) && shown.files->question().isEmpty() && files::read(again + files::notes) == "mine");
	CHECK(files::read(bench + files::notes) == files::bytesOf(Who::Kitchen, files::notes));
	// Save what is shown as…, only where that is another thing: the copy was changed.
	shown.size(1200, 480);
	shown.open(files::week);
	shown.press(shown.tabs()[0], Qt::RightButton);
	CHECK(shown.menuItems("fileTabMenu") == QStringList({QStringLiteral("Close"), QStringLiteral("Close others (only one tab)"), QStringLiteral("Close tabs to the right (none to the right)"), QStringLiteral("Close all"),
	                                                     QStringLiteral("Read again from the device"), QStringLiteral("Download…"), QStringLiteral("Copy path"), QStringLiteral("Copy local path"),
	                                                     QStringLiteral("Show in folder"), QStringLiteral("Open in another program")}));
	shown.picture(QStringLiteral("menu-tab"));
	shown.picks("fileTabMenu", "fileTabMenuCopyLocal");
	CHECK(QGuiApplication::clipboard()->text() == QDir::toNativeSeparators(shown.copyOf(files::week)) && shown.one(files::week));
	shown.change(files::week);
	shown.window->requestActivate();
	shown.files->opened()->open(shown.copyOf(files::week), files::week);
	calm(shown.window);
	shown.press(shown.tabs()[0], Qt::RightButton);
	CHECK(shown.menuItems("fileTabMenu").contains(QStringLiteral("Save what is shown as…")));
	shown.picks("fileTabMenu", "fileTabMenuSave");
	auto* copy = shown.root->findChild<QObject*>(QStringLiteral("fileTabs"));
	CHECK(copy);
	// The three dots: the same, short.
	CHECK(shown.quiet());
	QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
}

// ---- a failure ----
// The files of another session put under the panel while the desktop's window is open: each session is over its first
// connection, and what was chosen of the one is not saved from the other.
void anotherSession()
{
	Address second(Who::Kitchen);
	Shown shown(QStringLiteral(R"(    property bool turned: false
    TelemetrySession { id: other; objectName: "other"; host: "127.0.0.1"; port: %1; files.folder: "" }
    TelemetryFilesPanel { files: root.turned ? other.files : dev.files; anchors.fill: parent })").arg(second.port()));
	auto* other = shown.root->findChild<ux::TelemetrySession*>(QStringLiteral("other"));
	CHECK(other && files::connects(*other) && other->files()->connectionNumber() == shown.files->connectionNumber() && other->files()->connectionNumber() != 0);
	const auto turn = [&](bool on) {
		shown.root->setProperty("turned", on);
		calm(shown.window);
	};
	const auto place = shown.dir.filePath(QStringLiteral("late.txt"));
	shown.press(shown.listed(files::notes));
	shown.click("filesDownload");
	turn(true);
	shown.chooses("filesSaveOne", "selectedFile", place);
	CHECK(files::idle(*other->files()) && shown.idle() && !QFileInfo::exists(place));
	CHECK(shown.text("noticeText") == QStringLiteral("notes.txt not downloaded: the connection is another one now. Choose again."));
	// Neither by the link that offers another place.
	turn(false);
	shown.press(shown.listed(files::notes));
	shown.click("filesDownload");
	shown.chooses("filesSaveOne", "selectedFile", shown.copyOf(QStringLiteral("/today.csv")));
	CHECK(shown.text("noticeLink") == QStringLiteral("Choose another…"));
	turn(true);
	if (shown.item("noticeLink")) {
		shown.click("noticeLink");
		CHECK(!shown.root->findChild<QObject*>(QStringLiteral("filesSaveOne"))->property("visible").toBool());
	}
	// With its own files again it is as ever.
	turn(false);
	shown.press(shown.listed(files::notes));
	shown.click("filesDownload");
	shown.chooses("filesSaveOne", "selectedFile", place);
	CHECK(shown.idle() && files::read(place) == files::bytesOf(Who::Kitchen, files::notes));
	CHECK(other->files()->transfers()->rowCount() == 0);
	other->close();
	CHECK(await([&] { return !other->connected(); }));
}

void failed()
{
	Shown shown(row);
	shown.address.breaks(files::day);
	CHECK(shown.files->download(files::day, shown.dir.filePath(QStringLiteral("bench/day.csv"))) && shown.idle());
	auto reason = [&] { return shown.item("deviceFileTransferReason") ? shown.text("deviceFileTransferReason") : shown.text("deviceFileTransferFigures"); };
	CHECK(await([&] { return reason() == QStringLiteral("The device could not read it."); }) && shown.text("deviceFileTransferRetry") == QStringLiteral("Try again"));
	CHECK(shown.session->log()->problems()->index(0).data(ux::ProblemsModel::TextRole).toString() == QStringLiteral("2026-12-25.csv: the device could not read it"));
	shown.picture(QStringLiteral("failed"));
	// Tried again: at once how far, and then how often.
	shown.address.slow(15);
	shown.click("deviceFileTransferRetry");
	CHECK(await([&] { return shown.item("deviceFileTransferCancel"); }));
	CHECK(shown.idle() && reason() == QStringLiteral("The device could not read it, tried 2 times."));
	shown.address.slow(0);
	shown.address.breaks({});
	shown.click("deviceFileTransferRetry");
	CHECK(shown.idle() && await([&] { return reason() == QStringLiteral("Saved"); }) && shown.session->log()->problems()->errorCount() == 0);
	// Opened: its own tab says it, and no row under the list.
	const auto today = QStringLiteral("/logs/2026-12-26.csv");
	shown.address.breaks(today);
	shown.press(shown.listed(today), Qt::LeftButton, {}, true);
	CHECK(await([&] { return shown.item("fileViewerReadAgain"); }));
	calm(shown.window);
	CHECK(shown.items("deviceFileTransfer").size() == 1);
	if (!await([&] { return shown.keysIn("fileViewerReadAgain"); }, 2000))
		shown.where();
	CHECK(shown.keysIn("fileViewerReadAgain"));
	shown.address.breaks({});
	shown.key(Qt::Key_Space);
	CHECK(shown.idle() && await([&] { return shown.fileShown()->loaded(); }) && shown.one(today));
	// On another connection the row says why it is not tried again.
	shown.address.breaks(files::day);
	CHECK(shown.files->download(files::day, shown.dir.filePath(QStringLiteral("bench/other.csv"))) && shown.idle());
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
	shown.connects();
	shown.click("deviceFileTransferRetry");
	CHECK(await([&] { return shown.items("deviceFileTransferReason").size() + shown.items("deviceFileTransferFigures").size() >= 1 &&
	                         [&] { QStringList all; for (auto* each : shown.items("deviceFileTransfer")) checks::collect(each, all); return all.join(QLatin1Char(' ')); }().contains(QStringLiteral("Not tried again: the connection is another one now. Choose the file again.")); }));
	CHECK(shown.quiet());
}

// ---- 5. a menu whose row or tab goes ----
void menus()
{
	Shown shown(row);
	shown.open(files::week);
	shown.open(files::notes);
	const auto closes = [&] {
		// Ctrl+W still closes the file in front: no menu out of sight has the keys.
		const auto path = shown.fileShown()->devicePath();
		for (auto* each : shown.tabs())
			if (visual(each, "fileTabMark"))
				shown.press(each);
		CHECK(shown.one(path));
		const auto count = shown.tabs().size();
		shown.key(Qt::Key_W, Qt::ControlModifier);
		const bool one = await([&] { return shown.tabs().size() == count - 1; }, 2000);
		if (!one)
			shown.where();
		return one;
	};
	shown.press(shown.listed(files::json), Qt::RightButton);
	CHECK(shown.menu("deviceFileMenu"));
	shown.picture(QStringLiteral("menu-list"));
	shown.files->list()->refresh();
	CHECK(await([&] { return !shown.files->list()->loading() && !shown.menu("deviceFileMenu"); }));
	calm(shown.window);
	CHECK(closes());
	shown.open(files::notes);
	shown.press(shown.tab(QStringLiteral("notes.txt")), Qt::RightButton);
	CHECK(shown.menu("fileTabMenu"));
	shown.files->opened()->close(1);
	CHECK(await([&] { return !shown.menu("fileTabMenu"); }));
	CHECK(closes());
	shown.open(files::notes);
	shown.open(files::json);
	shown.press(shown.tab(QStringLiteral("settings.json")), Qt::RightButton);
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected() && shown.menuItems("fileTabMenu").contains(QStringLiteral("Read again from the device (not connected)")); }));
	shown.key(Qt::Key_Escape);
	CHECK(await([&] { return !shown.menu("fileTabMenu"); }) && shown.viewer()->property("stateText").toString().endsWith(QStringLiteral(" · not connected")));
	CHECK(closes());
	shown.press(shown.listed(files::json) ? shown.listed(files::json) : shown.item("filesList"), Qt::RightButton);
	shown.key(Qt::Key_Escape);
	CHECK(closes() && shown.quiet());
}

// ---- the keys ----
void keys()
{
	Shown shown(row);
	// Into the list: the ring on its first row says so, and nothing is chosen by it.
	auto* tree = shown.item("deviceFilesTree");
	CHECK(tree && shown.files->list()->selectedCount() == 0);
	tree->forceActiveFocus(Qt::TabFocusReason);
	calm(shown.window);
	CHECK(shown.items("deviceFileFocusFrame").size() == 1 && shown.files->list()->selectedCount() == 0);
	shown.picture(QStringLiteral("ring"));
	// All, but for the connection's own files.
	shown.key(Qt::Key_A, Qt::ControlModifier);
	CHECK(shown.files->list()->selectedCount() == 7);
	shown.key(Qt::Key_Escape);
	CHECK(shown.files->list()->selectedCount() == 0);
	// F6 with nothing opened stays; with a file it goes there, and back.
	shown.key(Qt::Key_F6);
	CHECK(shown.keysIn("filesList"));
	shown.open(files::week);
	shown.key(Qt::Key_F6);
	CHECK(await([&] { return shown.keysIn("filesList"); }));
	shown.key(Qt::Key_F6);
	CHECK(shown.one(files::week));
	shown.key(Qt::Key_C, Qt::AltModifier | Qt::ShiftModifier);
	CHECK(QGuiApplication::clipboard()->text() == files::week);
	// One Tab stop for the tabs, the one in front.
	int stops = 0;
	shown.open(files::notes);
	for (auto* each : shown.tabs())
		stops += each->activeFocusOnTab();
	CHECK(stops == 1);
	// Ctrl+Tab comes out of each to a window that takes it as a key: a table, two trees, a text.
	{
		Shown out(QStringLiteral("    Item { anchors.fill: parent; Keys.onPressed: event => { if (event.key !== Qt.Key_Control && event.key !== Qt.Key_Shift) root.told = root.told.concat([event.key]) }\n"
		                         "        TelemetryFilesTabs { files: dev.files; takesTabKeys: false; anchors.fill: parent } }"));
		for (const auto& path : {files::week, files::json, descriptor, files::notes}) {
			CHECK(out.files->open(path) && out.idle() && await([&] { return out.keysIn(out.viewer()); }));
			out.root->setProperty("told", QVariantList{});
			out.key(Qt::Key_Tab, Qt::ControlModifier);
			out.key(Qt::Key_Tab, Qt::ControlModifier | Qt::ShiftModifier);
			CHECK(out.root->property("told").toList().size() == 2 && out.one(path));
		}
		CHECK(out.quiet());
	}
	// A window's own keys are its own while the keys are elsewhere.
	CHECK(shown.quiet());
	const QStringList theirs{QStringLiteral("F6"), QStringLiteral("Ctrl+Tab"), QStringLiteral("Ctrl+W"), QStringLiteral("Ctrl+S"), QStringLiteral("Ctrl+R")};
	QString shortcuts;
	for (const auto& each : theirs)
		shortcuts += QStringLiteral("    Shortcut { sequence: '%1'; onActivated: root.told = root.told.concat(['%1']) }\n").arg(each);
	Shown own(shortcuts + QStringLiteral("    ColumnLayout { anchors.fill: parent; TextField { objectName: 'own' } RowLayout { spacing: 0; TelemetryFilesPanel { files: dev.files } TelemetryFilesTabs { files: dev.files } } }"));
	own.open(files::week);
	own.open(files::notes);
	const auto told = [&own] { return own.root->property("told").toStringList(); };
	const auto front = [&own] { return own.fileShown() ? own.fileShown()->devicePath() : QString{}; };
	own.key(Qt::Key_Tab, Qt::ControlModifier);
	CHECK(front() == files::week && told().isEmpty());
	own.key(Qt::Key_Tab, Qt::ControlModifier | Qt::ShiftModifier);
	CHECK(front() == files::notes && told().isEmpty());
	own.key(Qt::Key_F6);
	CHECK(own.keysIn("filesList"));
	// One right after the other, before the window has drawn anything: each is for where the one before has led.
	const auto quick = [&own](std::initializer_list<std::pair<Qt::Key, Qt::KeyboardModifiers>> keys) {
		own.awake();
		for (const auto& [key, with] : keys)
			QTest::keyClick(own.window, key, with);
		calm(own.window);
	};
	quick({{Qt::Key_F6, Qt::NoModifier}, {Qt::Key_Tab, Qt::ControlModifier}});
	CHECK(front() == files::week && told().isEmpty() && own.one(files::week));
	quick({{Qt::Key_F6, Qt::NoModifier}, {Qt::Key_F6, Qt::NoModifier}, {Qt::Key_F6, Qt::NoModifier}});
	QTest::qWait(60);
	CHECK(own.keysIn("filesList") && told().isEmpty());
	quick({{Qt::Key_F6, Qt::NoModifier}, {Qt::Key_W, Qt::ControlModifier}});
	CHECK(told().isEmpty() && own.tabs().size() == 1);
	own.click("own");
	CHECK(own.keysIn("own"));
	for (const auto& [key, with] : std::initializer_list<std::pair<Qt::Key, Qt::KeyboardModifier>>{{Qt::Key_W, Qt::ControlModifier}, {Qt::Key_S, Qt::ControlModifier}, {Qt::Key_R, Qt::ControlModifier}, {Qt::Key_F6, Qt::NoModifier}, {Qt::Key_Tab, Qt::ControlModifier}})
		own.key(key, with);
	CHECK(own.root->property("told").toList().size() == 5 && own.tabs().size() == 1);
	// A program that opens a file by itself takes the keys from nobody who types.
	CHECK(own.files->open(files::json) && own.idle() && await([&] { return own.tabs().size() == 2; }));
	QTest::qWait(60);
	CHECK(own.keysIn("own") && own.fileShown()->devicePath() == files::json && own.quiet());
	// Nor from a dialog of the program's, which came while the file did, wherever the keys were before.
	Shown asking(row + QStringLiteral("\n    property alias dialog: dialog\n    Dialog { id: dialog; modal: true; anchors.centerIn: parent; Button { id: no; objectName: 'no'; text: 'No' } onOpened: no.forceActiveFocus() }"));
	asking.open(files::week);
	for (const auto& path : {files::json, files::notes}) {
		CHECK(asking.files->open(path));
		QMetaObject::invokeMethod(asking.root->property("dialog").value<QObject*>(), "open");
		CHECK(asking.idle());
		QTest::qWait(60);
		CHECK(asking.keysIn("no"));
		QMetaObject::invokeMethod(asking.root->property("dialog").value<QObject*>(), "close");
		CHECK(await([&] { return asking.keysIn(asking.viewer()); }, 1500) && asking.fileShown()->devicePath() == path);
	}
	CHECK(asking.quiet());
}

// ---- one above the other ----
void folded()
{
	Shown shown(stacked, {.width = 520});
	CHECK(shown.item("panelFold") && shown.text("panelFold") == QStringLiteral("Files") && shown.item("filesList"));
	shown.open(files::week);
	shown.click("panelFold");
	CHECK(!shown.item("filesList") && !shown.item("tabFiles") && shown.item("filesLast") && shown.text("filesLast").isEmpty());
	shown.address.slow(10);
	CHECK(shown.files->download(files::big, shown.dir.filePath(QStringLiteral("bench/capture.bin"))) && shown.files->download(files::day, shown.dir.filePath(QStringLiteral("bench/day.csv"))));
	CHECK(await([&] { return shown.text("filesLast") == QStringLiteral("capture.bin, and 1 more"); }));
	calm(shown.window);
	shown.picture(QStringLiteral("folded-runs"));
	shown.address.breaks(files::day);
	CHECK(shown.idle() && await([&] { return shown.text("filesLast") == QStringLiteral("2026-12-25.csv: the device could not read it"); }) && shown.item("filesLastAgain"));
	calm(shown.window);
	shown.picture(QStringLiteral("folded-failed"));
	shown.address.breaks({});
	shown.address.slow(0);
	shown.click("filesLastAgain");
	CHECK(shown.idle() && await([&] { return shown.text("filesLast") == QStringLiteral("2026-12-25.csv saved"); }));
	// Space on the name, Enter on the line: open.
	shown.item("filesLast")->forceActiveFocus(Qt::TabFocusReason);
	shown.key(Qt::Key_Return);
	CHECK(shown.item("filesList") && !shown.item("filesLast"));
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
	shown.click("panelFold");
	CHECK(shown.text("filesLast") == QStringLiteral("No device is connected.") && shown.quiet());
	// Folded from the start it asks the device for nothing.
	Shown asleep(QStringLiteral("    TelemetryFilesPanel { files: dev.files; folded: true; anchors.fill: parent }"));
	CHECK(!asleep.root->findChild<QObject*>(QStringLiteral("filesList")));
}

// ---- 7. a line without `files`; and a panel that nobody sees ----
void unset()
{
	Shown shown(QStringLiteral("    RowLayout { anchors.fill: parent; TelemetryFilesPanel { } TelemetryFilesTabs { } }"));
	shown.expected = true;
	CHECK(shown.items("filesUnset").size() == 2 && shown.text("filesUnset") == QStringLiteral("This panel was not told whose files to show. The line in the program:"));
	QStringList code;
	for (auto* each : shown.items("codeLineText"))
		code << each->property("text").toString();
	code.sort();
	CHECK(code == QStringList({QStringLiteral("TelemetryFilesPanel { files: Device.files }"), QStringLiteral("TelemetryFilesTabs { files: Device.files }")}));
	std::printf("  %s\n", qPrintable(shown.warned.join(QStringLiteral("\n  "))));
	CHECK(shown.warned.size() == 2 && shown.warned[0].contains(QStringLiteral("Own.qml:")) && shown.warned[0].contains(QStringLiteral("this panel was not told whose files to show. Write files: Device.files")));
	shown.picture(QStringLiteral("unset"));
	Shown wrong(QStringLiteral("    TelemetryFilesPanel { files: dev }"));
	wrong.expected = true;
	std::printf("  %s\n", qPrintable(wrong.warned.join(QStringLiteral("\n  "))));
	CHECK(wrong.warned.size() == 2 && wrong.warned.join(QLatin1Char(' ')).contains(QStringLiteral("Unable to assign")));
	// On a page that nobody has opened yet nothing is read from the device.
	const auto bytesWith = [](const QString& body, const std::function<void(Shown&)>& then = {}) {
		Shown program(body);
		if (then)
			then(program);
		qint64 before = -1;
		while (before != program.address.received()) {
			before = program.address.received();
			QTest::qWait(300);
		}
		CHECK(program.quiet());
		return before;
	};
	const auto none = bytesWith(QStringLiteral("    Label { text: 'own' }"));
	const auto hidden = QStringLiteral("    StackLayout { id: pages; anchors.fill: parent; Label { text: 'first' } RowLayout { TelemetryFilesPanel { files: dev.files } TelemetryFilesTabs { files: dev.files } } }");
	const auto unseen = bytesWith(hidden), seen = bytesWith(hidden, [](Shown& program) { program.run(QStringLiteral("pages.currentIndex = 1")); });
	std::printf("  %lld bytes without, %lld with a page nobody opened, %lld opened\n", none, unseen, seen);
	CHECK(unseen == none && seen > none);
}

// ---- the thermostat as it leaves the works, the list away, a low window ----
void few()
{
	{
		Shown shown(row, {.who = Who::Bare});
		CHECK(shown.text("deviceFilesSystemOnly") == QStringLiteral("Only the connection's own files. The firmware has to offer a log or a settings file by its name:"));
		CHECK(shown.text("codeLineText") == QStringLiteral("resource::file(\"/logs/events.csv\", events)") && shown.listed(descriptor) && shown.item("deviceFilesHow"));
		shown.picture(QStringLiteral("only-own"));
		CHECK(shown.quiet());
	}
	{
		Shown shown(row, {.connects = false});
		CHECK(shown.text("deviceFilesNotConnected") == QStringLiteral("Not connected. The files of the device are listed here.") && !shown.item("filesDownload")->isEnabled() && !shown.item("filesRefresh")->isEnabled());
		shown.picture(QStringLiteral("not-connected"));
		shown.address.slow(40);
		CHECK(shown.session->open() && await([&] { return shown.item("deviceFilesReading"); }));
		shown.picture(QStringLiteral("reading-list"));
		CHECK(shown.text("deviceFilesReading") == QStringLiteral("Reading the list of files…") && await([&] { return shown.listed(files::notes); }) && !shown.item("deviceFilesReading"));
		CHECK(shown.quiet());
	}
	{
		// Without tabs a double click asks where to save, and Open is not offered.
		Shown shown(listAlone, {.width = 340});
		shown.press(shown.listed(files::notes), Qt::RightButton);
		const auto items = shown.menuItems("deviceFileMenu");
		CHECK(items.first() == QStringLiteral("Download…") && !items.contains(QStringLiteral("Open")));
		shown.key(Qt::Key_Escape);
		shown.press(shown.listed(files::notes), Qt::LeftButton, {}, true);
		shown.chooses("filesSaveOne", "selectedFile", shown.dir.filePath(QStringLiteral("notes.txt")));
		CHECK(shown.idle() && QFileInfo::exists(shown.dir.filePath(QStringLiteral("notes.txt"))) && !QFileInfo::exists(shown.dir.filePath(QStringLiteral("devices"))) && shown.quiet());
	}
	{
		// The tabs alone have the list; in a low window the foot's words are on the tab.
		Shown shown(tabsAlone, {.width = 340, .height = 220});
		CHECK(shown.item("tabFiles") && shown.items("filesList").size() == 1);
		shown.open(files::week);
		CHECK(shown.one(files::week) && !shown.item("fileViewerFooter") && shown.tabs()[0]->property("tip").toString().startsWith(QStringLiteral("Same as the device's · read ")));
		shown.address.slow(12);
		CHECK(shown.files->download(files::big, shown.dir.filePath(QStringLiteral("bench/capture.bin"))) && await([&] { return shown.text("tabFiles", "suffix").contains(QLatin1Char('%')); }));
		shown.picture(QStringLiteral("low"));
		shown.address.breaks(files::big);
		CHECK(shown.idle() && await([&] { return shown.text("tabFiles", "suffix") == QStringLiteral("⊗"); }));
		shown.address.breaks({});
		shown.address.slow(0);
		shown.size(340, 480);
		CHECK(shown.item("fileViewerFooter") && shown.quiet());
	}
	{
		// The window of a program with a toolbar of its own, as the client: no tools, no tab "Files", its own Ctrl+Tab.
		Shown shown(QStringLiteral("    TelemetryFilesTabs { files: dev.files; listShown: false; toolsShown: false; takesTabKeys: false; anchors.fill: parent; onWriteRequested: root.told = root.told.concat(['write']) }"));
		CHECK(!shown.item("tabFiles") && shown.items("filesList").isEmpty() && shown.files->open(files::week) && shown.files->open(files::notes) && shown.idle());
		CHECK(!shown.item("tabFiles") && !shown.item("fileViewerDownload") && !shown.item("fileViewerMore") && shown.one(files::notes));
		shown.key(Qt::Key_Tab, Qt::ControlModifier);
		CHECK(shown.fileShown()->devicePath() == files::notes);
		shown.press(shown.tabs()[1], Qt::RightButton);
		CHECK(shown.menuItems("fileTabMenu") == QStringList({QStringLiteral("Close"), QStringLiteral("Close others"), QStringLiteral("Close tabs to the right (none to the right)"), QStringLiteral("Close all"),
		                                                     QStringLiteral("Read again from the device"), QStringLiteral("Write to the device…"), QStringLiteral("Save a copy as…"), QStringLiteral("Copy path"),
		                                                     QStringLiteral("Copy local path"), QStringLiteral("Show in folder"), QStringLiteral("Open in another program")}));
		shown.picks("fileTabMenu", "fileTabMenuWrite");
		CHECK(shown.root->property("told").toStringList() == QStringList{QStringLiteral("write")} && shown.quiet());
	}
}

// ---- a changed copy: what is a person's, and what is the device's ----
void whose()
{
	Desktop desktop;
	QDesktopServices::setUrlHandler(QStringLiteral("file"), &desktop, "open");
	const auto opened = QScopeGuard([] { QDesktopServices::unsetUrlHandler(QStringLiteral("file")); });
	Shown shown(QStringLiteral("    TelemetryFilesTabs { files: dev.files; listShown: false; toolsShown: false; anchors.fill: parent; onWriteRequested: root.told = root.told.concat(['write']) }"));
	const auto reads = [&](const QString& path) { return shown.files->open(path) && shown.idle() && await([&] { return shown.fileShown() && shown.fileShown()->devicePath() == path; }); };
	const auto menuOn = [&](int tab) {
		shown.press(shown.tabs()[tab], Qt::RightButton);
		const auto items = shown.menuItems("fileTabMenu");
		shown.key(Qt::Key_Escape);
		return items;
	};
	const auto note = [&] { return shown.item("fileNote") ? shown.text("fileNote", "words") : QString{}; };
	// A device that does not say which one it is: the copy beside its file may be another's, and the line says that too.
	shown.address.turn(Who::Nameless);
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
	shown.connects();
	CHECK(reads(files::settings));
	const auto unnamed = shown.fileShown()->localFile();
	auto bytes = files::read(unnamed);
	bytes[5] = '9';
	CHECK(files::write(unnamed, bytes) && reads(files::settings) && shown.tabs().size() == 2 && await([&] { return !note().isEmpty(); }));
	// So does the question before that copy goes for it.
	shown.click("fileNoteReplace");
	CHECK(await([&] { return shown.item("filesQuestionWords"); }));
	std::printf("  %s\n", qPrintable(shown.text("filesQuestionWords")));
	CHECK(shown.text("filesQuestionWords").contains(QStringLiteral(" This device does not say which one it is: your copy was read at ")));
	shown.click("filesQuestionCancel");
	CHECK(await([&] { return !shown.item("filesQuestionWords"); }));
	std::printf("  %s\n", qPrintable(note()));
	CHECK(note().startsWith(QStringLiteral("This is the device's file. ")) && note().contains(QStringLiteral(" stays as it is. This device does not say which one it is: your copy was read at ")));
	CHECK(note().endsWith(QStringLiteral(" from what was on 127.0.0.1:%1 then.").arg(shown.address.port())));
	shown.picture(QStringLiteral("unsaid"));
	shown.files->opened()->close(1);
	shown.files->opened()->close(0);
	shown.address.turn(Who::Kitchen);
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
	shown.connects();
	// To another program goes what a person has changed, not what the device sent beside it; and that is what is in front.
	CHECK(reads(files::notes));
	shown.change(files::notes);
	CHECK(shown.files->open(files::notes, QStringLiteral("external")) && shown.idle() && await([&] { return !desktop.opened.isEmpty(); }, 2000));
	std::printf("  handed over: %s\n", qPrintable(desktop.opened.value(0).toLocalFile().mid(shown.dir.path().size())));
	CHECK(desktop.opened == QList<QUrl>{QUrl::fromLocalFile(shown.copyOf(files::notes))});
	CHECK(await([&] { return shown.fileShown()->localFile() == shown.copyOf(files::notes); }) && shown.tabs().size() == 2);
	shown.files->opened()->close(1);
	shown.files->opened()->close(0);
	// The device's own file is looked at and not changed, and not written from; the copy says whose it is.
	CHECK(reads(files::json));
	CHECK(menuOn(0).contains(QStringLiteral("Write to the device…")));
	auto mine = files::read(shown.copyOf(files::json));
	CHECK(files::write(shown.copyOf(files::json), QByteArray(mine).replace("21.5", "23.0").replace("\"every\": 60", "\"every\": 30").replace("\"unit\": \"C\", ", "")));
	CHECK(reads(files::json) && shown.tabs().size() == 2 && shown.fileShown()->localFile() == shown.latestOf(files::json));
	shown.fileShown()->setEditing(true);
	std::printf("  %s\n  %s\n", qPrintable(shown.fileShown()->readOnlyReason()), qPrintable(note()));
	CHECK(!shown.fileShown()->editing() && shown.fileShown()->readOnlyReason() == QStringLiteral("Read-only: this is the device's file, as it was read beside your copy."));
	CHECK(menuOn(1).filter(QStringLiteral("rite")).isEmpty() && menuOn(0).contains(QStringLiteral("Write your copy to the device…")));
	shown.run(QStringLiteral("undefined"));
	CHECK(shown.files->openBeside(files::json) && shown.idle());
	// What is another, by its names: of these three, the first and how many more.
	CHECK(note() == QStringLiteral("This is the device's file. display.unit: only on the device, and 2 more are different. Your copy on this computer stays as it is."));
	shown.picture(QStringLiteral("whose"));
	const auto differs = [&](const QString& path, const QByteArray& now) {
		CHECK(files::write(shown.copyOf(path), now) && shown.files->openBeside(path) && shown.idle());
		calm(shown.window);
		return note();
	};
	CHECK(differs(files::json, QByteArray(mine).replace("21.5", "23.0")) == QStringLiteral("This is the device's file. limit: 21.5 on the device, 23 in your copy. Your copy on this computer stays as it is."));
	CHECK(differs(files::json, QByteArray(mine).replace("\"unit\"", "\"scale\": 2, \"unit\"")) == QStringLiteral("This is the device's file. display.scale: only in your copy. Your copy on this computer stays as it is."));
	// Written in another way, and the same values; and no JSON any more: by its bytes.
	CHECK(differs(files::json, QByteArray(mine).replace("\n", " ")).startsWith(QStringLiteral("This is the device's file. Your copy on this computer has ")));
	CHECK(differs(files::json, QByteArray(mine).replace("{\n", "(\n")) == QStringLiteral("This is the device's file. Your copy on this computer has 1 changed byte and stays as it is."));
	// A table: the row by its first column.
	CHECK(reads(files::week));
	const auto week = files::read(shown.copyOf(files::week));
	CHECK(differs(files::week, QByteArray(week).replace("window open,19.4", "window open,18.4").replace("limit,23.5", "limit,24"))
	      == QStringLiteral("This is the device's file. 2026-12-26 11:20:18, value: 19.4 on the device, 18.4 in your copy, and 1 more is different. Your copy on this computer stays as it is."));
	CHECK(differs(files::week, week + "2026-12-26 15:00:00,limit,21\n") == QStringLiteral("This is the device's file. rows: 9 on the device, 10 in your copy. Your copy on this computer stays as it is."));
	// The device has by now what the copy has.
	CHECK(differs(files::week, QByteArray(week).replace("19.4", "18.4")).contains(QStringLiteral("19.4 on the device")));
	shown.address.change(Who::Kitchen, files::week, files::read(shown.copyOf(files::week))[week.size() / 2]);
	CHECK(files::write(shown.copyOf(files::week), files::read(shown.latestOf(files::week))) && shown.files->openBeside(files::week) && shown.idle());
	calm(shown.window);
	CHECK(note().isEmpty() || note() == QStringLiteral("This is the device's file, and your copy on this computer is the same."));
	// Two large ones are the same or not, read a piece at a time, and no more is said of them.
	const QByteArray large(5 * 1024 * 1024 + 1, 'x');
	const auto between = [&](const QByteArray& device, const QByteArray& yours) {
		CHECK(files::write(shown.latestOf(files::week), device) && files::write(shown.copyOf(files::week), yours));
		return shown.files->difference(shown.latestOf(files::week));
	};
	CHECK(between(large, large).value(QStringLiteral("same")).toBool());
	CHECK(between(large, QByteArray(large).replace(large.size() - 1, 1, "y")).isEmpty() && between(large, large + 'x').isEmpty() && between("x", large).isEmpty());
	CHECK(shown.quiet());
}

// ---- two windows over the files of one session ----
// Each leads to itself. What is asked is asked where it was pressed; that window gone, in another; and with none it is said.
// What another program wrote into a copy goes for a person's edits only by a press that names it, and theirs not for it.
void saves()
{
	Shown shown(QStringLiteral("    TelemetryFilesTabs { id: tabs; files: dev.files; listShown: false; toolsShown: false; anchors.fill: parent }"));
	const auto copy = shown.copyOf(files::notes);
	CHECK(shown.files->open(files::week) && shown.files->open(files::notes) && shown.idle() && await([&] { return shown.tabs().size() == 2; }));
	auto* content = shown.files->opened()->contentFor(copy);
	content->setEditing(true);
	const auto saved = [&] { return shown.run(QStringLiteral("tabs.viewerOf('%1').save()").arg(copy)).toString(); };
	const auto asks = [&] { return await([&] { return shown.item("saveOverReplace") != nullptr; }, 1000); };
	const auto line = [&] { return shown.item("fileChangedOutside") ? shown.text("fileChangedOutside", "words") : QString{}; };
	CHECK(content->overwrite(0, "mine"));
	// Written by another program while the window had the keys all the time: Save asks, and Cancel leaves both.
	CHECK(files::write(copy, "another program's\n"));
	const auto why = saved();
	std::printf("  %s\n", qPrintable(why));
	CHECK(files::read(copy) == "another program's\n" && content->modified() && !why.isEmpty() && asks());
	shown.picture(QStringLiteral("save-over"));
	shown.click("saveOverCancel");
	CHECK(await([&] { return line() == QStringLiteral("Another program changed this copy. Your edits are not saved."); }) && files::read(copy) == "another program's\n" && content->bytes().startsWith("mine"));
	// Yes is said to what was there then, and to nothing newer.
	CHECK(!saved().isEmpty() && asks() && files::write(copy, "and once more\n"));
	shown.click("saveOverReplace");
	CHECK(asks() && files::read(copy) == "and once more\n" && content->modified());
	shown.click("saveOverReplace");
	CHECK(await([&] { return !content->modified(); }) && files::read(copy) == content->bytes() && content->bytes().startsWith("mine") && await([&] { return line().isEmpty() && !shown.item("saveOverReplace"); }));
	// The size and the time as before: by its bytes.
	CHECK(content->overwrite(0, "MINE"));
	const auto time = QFileInfo(copy).lastModified();
	auto theirs = files::read(copy);
	theirs[8] = '#';
	CHECK(files::write(copy, theirs));
	{
		QFile file(copy);
		CHECK(file.open(QIODevice::ReadWrite) && file.setFileTime(time, QFileDevice::FileModificationTime));
	}
	CHECK(!saved().isEmpty() && asks() && files::read(copy) == theirs);
	shown.click("saveOverReplace");
	CHECK(await([&] { return files::read(copy).startsWith("MINE"); }));
	// Nobody else wrote: nothing is asked.
	CHECK(content->overwrite(0, "Mine") && saved().isEmpty() && files::read(copy).startsWith("Mine") && !shown.item("saveOverReplace") && shown.quiet());
}

// Closed together, one with edits; and while that is asked the other gets some, as from another window. Discard is about the first.
void closes()
{
	Shown shown(QStringLiteral("    TelemetryFilesTabs { id: tabs; files: dev.files; listShown: false; toolsShown: false; anchors.fill: parent }"));
	const auto copy = shown.copyOf(files::notes), week = shown.copyOf(files::week);
	CHECK(shown.files->open(files::week) && shown.files->open(files::notes) && shown.idle() && await([&] { return shown.tabs().size() == 2; }));
	auto* content = shown.files->opened()->contentFor(copy);
	content->setEditing(true);
	auto* other = shown.files->opened()->contentFor(week);
	CHECK(content->overwrite(0, "GONE"));
	shown.run(QStringLiteral("tabs.close(['%1', '%2'])").arg(copy, week));
	auto* unsaved = shown.root->findChild<QObject*>(QStringLiteral("fileTabsUnsaved"));
	CHECK(unsaved && await([&] { return unsaved->property("opened").toBool(); }) && unsaved->property("names").toStringList() == QStringList{QStringLiteral("notes.txt")});
	other->setEditing(true);
	CHECK(other->overwrite(0, "KEPT"));
	QPointer<ux::FileContent> kept(other);
	QMetaObject::invokeMethod(unsaved, "discarded");
	CHECK(await([&] { return unsaved->property("opened").toBool() && unsaved->property("names").toStringList() == QStringList{files::week}; }, 1000) && kept && kept->modified());
	QMetaObject::invokeMethod(unsaved, "reject");
	calm(shown.window);
	CHECK(kept && kept->modified() && kept->bytes().startsWith("KEPT") && shown.quiet());
}

// Two pumps of one kind, one after the other at one address, and the same file of both open: with the first one's own file in front and the second one there, nothing of the
// second is taken for the first.
void otherDevice()
{
	Shown shown(row, {.who = Who::Pump});
	const auto copyOf = [&](Who who) { return shown.dir.filePath(QStringLiteral("devices/") + files::folderOf(who) + files::settings); };
	const auto changes = [&](Who who, char to) {
		CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }) && shown.files->open(files::settings) && shown.idle());
		auto bytes = files::read(copyOf(who));
		bytes[5] = to;
		CHECK(files::write(copyOf(who), bytes));
		return bytes;
	};
	const auto first = changes(Who::Pump, 'F');
	CHECK(shown.files->openBeside(files::settings) && shown.idle() && await([&] { return shown.item("fileNoteReplace"); }));
	const auto beside = shown.fileShown()->localFile();
	shown.address.turn(Who::Other);
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
	shown.connects();
	const auto second = changes(Who::Other, 'S');
	for (const auto& place : {beside, copyOf(Who::Pump)}) {
		for (auto* each : shown.tabs())
			if (each->property("place").toString() == place)
				shown.press(each);
		CHECK(await([&] { return shown.fileShown() && shown.fileShown()->localFile() == place; }));
		CHECK(shown.files->list()->available() && shown.files->list()->selectedPaths().isEmpty() && !shown.item("fileNoteReplace"));
	}
	for (auto* each : shown.tabs())
		if (each->property("place").toString() == beside)
			shown.press(each);
	CHECK(await([&] { return shown.item("fileNoteOpenCopy"); }));
	CHECK(shown.files->question().isEmpty() && files::read(copyOf(Who::Pump)) == first && files::read(copyOf(Who::Other)) == second);
	// The first one again: there it is offered.
	shown.address.turn(Who::Pump);
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
	shown.connects();
	CHECK(await([&] { return shown.item("fileNoteReplace"); }) && shown.quiet());
}

// A copy of which nothing is recorded, opened as a file of this computer, with edits: the line's Open your copy is that tab.
void unknown()
{
	Shown shown(QStringLiteral("    TelemetryFilesTabs { id: tabs; files: dev.files; listShown: false; toolsShown: false; anchors.fill: parent }"));
	const auto copy = shown.copyOf(files::notes);
	CHECK(shown.files->open(files::week) && shown.files->open(files::notes) && shown.idle() && await([&] { return shown.tabs().size() == 2; }));
	shown.run(QStringLiteral("tabs.close(tabs.viewers().map(each => each.content.localFile))"));
	CHECK(await([&] { return shown.files->opened()->count() == 0; }));
	ux::DeviceBytes::forget(copy);
	CHECK(shown.files->opened()->open(copy) == 0);
	auto* content = shown.files->opened()->contentFor(copy);
	content->setEditing(true);
	CHECK(content->overwrite(0, "edit") && shown.files->open(files::notes) && shown.idle() && await([&] { return shown.item("fileNoteOpenCopy") != nullptr; }));
	shown.click("fileNoteOpenCopy");
	CHECK(await([&] { return shown.fileShown() == content; }, 1000) && shown.files->opened()->count() == 2 && content->modified() && shown.quiet());
}

// Written to a device that forgets it: what is kept is a person's, and its tab does not call it the device's.
void yours()
{
	Shown shown(QStringLiteral("    TelemetryFilesTabs { id: tabs; files: dev.files; listShown: false; toolsShown: false; anchors.fill: parent }"), {.who = Who::Pump, .more = QStringLiteral("allowChanges: true;")});
	const auto copy = shown.dir.filePath(QStringLiteral("devices/") + files::folderOf(Who::Pump) + files::settings);
	QStringList kept;
	QObject::connect(shown.files, &Files::versionKept, shown.files, [&](const QString&, const QString& file) { kept << file; });
	CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }));
	CHECK(shown.files->open(files::settings) && shown.idle());
	auto bytes = files::read(copy);
	bytes[5] = '9';
	CHECK(files::write(copy, bytes));
	const auto listed = shown.files->list()->fileAt(shown.files->list()->indexOfPath(files::settings)).value(QStringLiteral("fileIndex")).toInt();
	CHECK(shown.files->transfers()->upload(files::settings, listed, copy, shown.files->deviceFolder(), false, shown.files->opened()) >= 0 && shown.idle());
	shown.address.change(Who::Pump, files::settings, '!');
	CHECK(shown.files->open(files::settings) && shown.idle() && kept.size() == 1 && files::read(kept.value(0)) == bytes);
	CHECK(shown.files->opened()->open(kept.value(0)) >= 0);
	shown.run(QStringLiteral("tabs.show('%1')").arg(kept.value(0)));
	calm(shown.window);
	const auto suffixes = [&] {
		QStringList out;
		for (auto* each : shown.tabs())
			out << each->property("suffix").toString();
		return out;
	};
	std::printf("  %s | %s\n", qPrintable(kept.value(0).mid(shown.dir.path().size())), qPrintable(suffixes().join(QStringLiteral(" | "))));
	CHECK(await([&] { return suffixes().size() == 2 && suffixes().value(0).isEmpty() && suffixes().value(1).startsWith(QStringLiteral("yours, ")); }, 2000));
	CHECK(shown.text("fileNoteYours", "words") == QStringLiteral("You wrote this to the device, and the device has another one now."));
	shown.picture(QStringLiteral("yours"));
	shown.click("fileNoteYoursOpen");
	CHECK(shown.fileShown()->localFile() == copy && shown.tabs().size() == 2 && shown.quiet());
}

// Writing, as it is seen: no word of it where the program does not change the device; else a button that says why not, a question with
// all that is to be known, and each way on in Transfers asks again.
void writes()
{
	const auto two = QStringLiteral("    RowLayout { anchors.fill: parent; spacing: 0; TelemetryFilesPanel { files: dev.files } TelemetryFilesTabs { files: dev.files } }");
	const auto copyIn = [](const Shown& shown) { return shown.dir.filePath(QStringLiteral("devices/") + files::folderOf(Who::Store) + files::plan); };
	const auto opens = [&](Shown& shown) {
		CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }) && shown.files->open(files::plan) && shown.idle() && await([&] { return shown.tabs().size() == 1; }));
		auto bytes = files::read(copyIn(shown));
		bytes[2500] = '#';
		CHECK(files::write(copyIn(shown), bytes));
		ux::DeviceBytes::changed();
		shown.files->opened()->contentFor(copyIn(shown))->reload();
		calm(shown.window);
		return bytes;
	};
	const auto menuWords = [](Shown& shown) {
		shown.press(shown.tabs()[0], Qt::RightButton);
		auto all = shown.menuItems("fileTabMenu");
		shown.key(Qt::Key_Escape);
		CHECK(await([&] { return !shown.menu("fileTabMenu"); }));
		shown.click("fileViewerMore");
		auto* dots = shown.viewer()->findChild<QObject*>(QStringLiteral("fileViewerMenu"));
		CHECK(dots && await([&] { return dots->property("opened").toBool(); }));
		for (int at = 0; at < dots->property("count").toInt(); ++at) {
			QQuickItem* each = nullptr;
			QMetaObject::invokeMethod(dots, "itemAt", Q_RETURN_ARG(QQuickItem*, each), Q_ARG(int, at));
			if (each && each->isVisible() && each->height() > 0)
				all << each->property("text").toString().remove(QLatin1Char('&'));
		}
		shown.key(Qt::Key_Escape);
		CHECK(await([&] { return !dots->property("visible").toBool(); }));
		return all;
	};
	{
		Shown shown(two, {.who = Who::Store});
		(void)opens(shown);
		QStringList words = menuWords(shown);
		checks::collect(shown.window->contentItem(), words);
		CHECK(!shown.item("fileViewerWrite") && words.filter(QRegularExpression(QStringLiteral("[Ww]rit|allow"))).isEmpty() && shown.quiet());
	}
	Shown shown(two, {.who = Who::Store, .more = QStringLiteral("allowChanges: true;")});
	CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }) && shown.files->open(files::plan) && shown.idle() && await([&] { return shown.item("fileViewerWrite"); }));
	auto* button = shown.item("fileViewerWrite");
	const auto why = [&] { return button->property("disabledReason").toString(); };
	CHECK(!button->isEnabled() && why() == QStringLiteral("your copy is the same as the device's file"));
	const auto mine = opens(shown);
	const auto old = files::bytesOf(Who::Store, files::plan);
	CHECK(await([&] { return button->isEnabled(); }) && why().isEmpty() && menuWords(shown).filter(QStringLiteral("Write to the device")).size() == 2);
	shown.root->findChild<ux::TelemetrySession*>(QStringLiteral("session"))->files()->setWriteBlocked(QStringLiteral("the pump is running"));
	CHECK(!button->isEnabled() && why() == QStringLiteral("the pump is running"));
	shown.files->setWriteBlocked({});
	shown.click("fileViewerWrite");
	CHECK(await([&] { return shown.item("filesQuestionWrite"); }));
	auto* dialog = shown.root->findChild<QObject*>(QStringLiteral("filesQuestion"));
	const auto said = [&] { return dialog->property("title").toString() + QStringLiteral(" | ") + shown.text("filesQuestionWords"); };
	std::printf("  %s\n", qPrintable(said()));
	CHECK(said().startsWith(QStringLiteral("Write your copy of plan.csv to Store S-0001? | 02:34, limit: 22.0 on the device, ")) && said().contains(QStringLiteral(" in your copy, as it was read at ")) &&
	      said().endsWith(QStringLiteral(". The whole file, 4.9\u00a0KiB, goes to Store S-0001 (127.0.0.1:%1), as /cfg/plan.csv. What the device has now is kept on this computer.").arg(shown.address.port())));
	CHECK(shown.item("filesQuestionCancel")->hasActiveFocus() && !shown.item("filesQuestionOver"));
	shown.picture(QStringLiteral("write"));
	// Its device is called otherwise while that is asked: the same question, with the name that it has now, whatever signs are in that.
	{
		QTemporaryDir own;
		auto& names = ux::DeviceNames::instance();
		names.setFile(own.filePath(QStringLiteral("device-names.json")));
		const auto done = qScopeGuard([&] { names.setFile({}); });
		CHECK(names.setName(QStringLiteral("S-0001"), QStringLiteral("Pump %1 %2")).isEmpty());
		std::printf("  %s\n", qPrintable(said()));
		CHECK(said().startsWith(QStringLiteral("Write your copy of plan.csv to Pump %1 %2? | ")) && said().contains(QStringLiteral(", goes to Pump %1 %2 (127.0.0.1:")));
		CHECK(shown.item("filesQuestionCancel")->hasActiveFocus() && dialog->property("opened").toBool());
	}
	CHECK(said().startsWith(QStringLiteral("Write your copy of plan.csv to Store S-0001? | ")));
	// The gate closes under it.
	shown.session->setAllowChanges(false);
	CHECK(await([&] { return shown.item("filesQuestionOver"); }) && !shown.item("filesQuestionWrite")->isEnabled() && shown.text("filesQuestionOver") == QStringLiteral("Not to be written now: this program does not change the device."));
	shown.session->setAllowChanges(true);
	CHECK(await([&] { return shown.item("filesQuestionWrite")->isEnabled() && !shown.item("filesQuestionOver"); }));
	// Refused in the middle: said, and what one can do.
	shown.address.goesWrong(files::Wrong::RefusesLater);
	shown.click("filesQuestionWrite");
	CHECK(await([&] { return shown.item("filesQuestionPutBack"); }));
	std::printf("  %s\n", qPrintable(said()));
	CHECK(said().startsWith(QStringLiteral("Writing plan.csv stopped part way | Writing stopped at 2.0 of 4.9\u00a0KiB: ")) && said().endsWith(QStringLiteral("may now be part old, part new. What it had before is kept on this computer.")));
	CHECK(shown.text("filesQuestionCancel") == QStringLiteral("Close") && shown.item("filesQuestionCancel")->hasActiveFocus());
	shown.picture(QStringLiteral("write-stopped"));
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.click("filesQuestionCancel");
	CHECK(await([&] { return !shown.item("filesQuestionCancel"); }));
	// It says so still, over the file and in Transfers; and there a press asks, and sends nothing.
	std::printf("  %s\n", qPrintable(shown.text("fileTrouble", "words")));
	CHECK(shown.text("fileTrouble", "words").contains(QStringLiteral("part old, part new")) && !shown.item("fileTabsNotice") && shown.text("deviceFileTransferWriteAnyway") == QStringLiteral("Write again\u2026"));
	shown.picture(QStringLiteral("write-after"));
	const auto sent = shown.address.written();
	shown.click("deviceFileTransferWriteAnyway");
	CHECK(await([&] { return shown.item("filesQuestionPutBack"); }));
	QTest::qWait(150);
	CHECK(shown.address.written() == sent);
	// What it had is taken away on this computer while it is asked: the window says why it does not go back.
	const auto kept = shown.files->question().value(QStringLiteral("before")).toString();
	CHECK(QFile::rename(kept, kept + QStringLiteral(".away")));
	shown.click("filesQuestionPutBack");
	const auto refused = [&] { return shown.text("fileTabsNotice", "said") + shown.text("filesNotice", "said"); };
	CHECK(await([&] { return refused().contains(QStringLiteral("no longer on this computer")); }, 3000) && refused().count(QStringLiteral("no longer")) == 1 && shown.address.written() == sent);
	std::printf("  %s\n", qPrintable(refused()));
	CHECK(QFile::rename(kept + QStringLiteral(".away"), kept));
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.click("deviceFileTransferWriteAnyway");
	CHECK(await([&] { return shown.item("filesQuestionPutBack"); }));
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.click("filesQuestionPutBack");
	CHECK(await([&] { return !shown.item("filesQuestionPutBack"); }) && shown.idle() && shown.address.held(Who::Store, files::plan) == old && await([&] { return !shown.item("fileTabsNotice") && !shown.item("fileTrouble"); }));
	// A colleague's, there meanwhile: his file first, and mine beside it.
	shown.address.change(Who::Store, files::plan, '!');
	const auto his = shown.address.held(Who::Store, files::plan);
	CHECK(await([&] { return button->isEnabled(); }));
	shown.click("fileViewerWrite");
	CHECK(await([&] { return shown.item("filesQuestionWrite"); }));
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.click("filesQuestionWrite");
	CHECK(await([&] { return shown.item("filesQuestionOpen"); }));
	std::printf("  %s\n", qPrintable(said()));
	CHECK(said().startsWith(QStringLiteral("The device's plan.csv has changed | It is another one than your copy was read from at ")) && said().endsWith(QStringLiteral(". Writing puts your copy in its place. What the device has now is kept on this computer, beside 1 earlier file of it, 4.9\u00a0KiB.")));
	shown.picture(QStringLiteral("write-changed"));
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.click("filesQuestionOpen");
	CHECK(shown.idle() && await([&] { return shown.tabs().size() == 2; }) && files::read(copyIn(shown)) == mine && shown.address.held(Who::Store, files::plan) == his);
	// From the device's own file there is nothing to write; from the copy there is.
	CHECK(await([&] { return !shown.item("fileViewerWrite"); }));
	shown.click("fileNoteOpenCopy");
	CHECK(await([&] { return shown.item("fileViewerWrite"); }));
	// As narrow as it gets: all of it is there, and each of the three is to be had.
	shown.size(320, 480);
	shown.address.goesWrong(files::Wrong::RefusesLater);
	CHECK(shown.files->write(files::plan) && await([&] { return shown.item("filesQuestionWrite"); }));
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.picture(QStringLiteral("write-narrow"));
	shown.click("filesQuestionWrite");
	CHECK(await([&] { return shown.item("filesQuestionOpen"); }));
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.click("filesQuestionWrite");
	CHECK(await([&] { return shown.item("filesQuestionPutBack"); }));
	calm(shown.window);
	for (const char* each : {"filesQuestionWrite", "filesQuestionPutBack", "filesQuestionCancel", "filesQuestionWords"}) {
		auto* at = shown.item(each);
		const auto place = at->mapRectToScene(QRectF(0, 0, at->width(), at->height()));
		CHECK(!at->property("truncated").toBool() && QRectF(0, 0, 320, 480).contains(place));
	}
	shown.picture(QStringLiteral("write-stopped-narrow"));
	CHECK(shown.quiet());
}

// A cut, and the device there again: what it has is said in the line over the file, among the problems and on its row in Transfers, where the cut was told already. No tab comes to the front
// for it, no question opens and the keys stay; each way on is on the line and on the open row, and in its menu.
const QString withProblems = QStringLiteral("    ColumnLayout { anchors.fill: parent; spacing: 0; TelemetryProblemsPanel { objectName: \"problems\"; log: dev.log; Layout.fillWidth: true; Layout.preferredHeight: 130 } TelemetryFilesTabs { files: dev.files } }");
void lookSeen()
{
	Shown shown(withProblems, {.width = 900, .height = 560, .who = Who::Store, .more = QStringLiteral("allowChanges: true;")});
	const auto copy = shown.dir.filePath(QStringLiteral("devices/") + files::folderOf(Who::Store) + files::plan);
	const auto cut = [&](files::Wrong how) {
		CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }) && (shown.files->opened()->contentFor(copy) || shown.files->open(files::plan)) && shown.idle());
		shown.press(shown.tabs()[0]);
		CHECK(await([&] { return shown.item("fileViewerWrite"); }) && files::write(copy, files::read(copy).replace("20.5", "20.4")));
		ux::DeviceBytes::changed();
		shown.files->opened()->contentFor(copy)->reload();
		calm(shown.window);
		shown.address.goesWrong(how);
		shown.click("fileViewerWrite");
		CHECK(await([&] { return shown.item("filesQuestionWrite"); }));
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
		shown.click("filesQuestionWrite");
		CHECK(shown.idle() && await([&] { return !shown.session->connected(); }));
		calm(shown.window);
	};
	const auto links = [&] {
		QStringList out;
		for (const char* each : {"fileTrouble_write", "fileTrouble_putBack", "fileTrouble_check", "fileTrouble_open", "fileTrouble_putAway", "fileTrouble_cancel"})
			if (shown.item(each))
				out << shown.text(each);
		return out;
	};
	cut(files::Wrong::LosesLater);
	std::printf("  %s\n", qPrintable(shown.text("fileTrouble", "words")));
	CHECK(shown.text("fileTrouble", "words").startsWith(QStringLiteral("plan.csv: Writing stopped at ")) && shown.item("fileTrouble")->property("severity").toInt() == 2 && !shown.item("fileTabsNotice") && links() == QStringList{QStringLiteral("Write again\u2026")});
	shown.picture(QStringLiteral("look-cut"));
	// Another file is in front, and somebody types there.
	shown.connects();
	CHECK(shown.files->open(files::note) && shown.idle() && await([&] { return shown.tabs().size() == 2 && shown.fileShown()->devicePath() == files::note; }));
	shown.viewer()->setProperty("mode", QStringLiteral("text"));
	calm(shown.window);
	auto* keys = shown.window->activeFocusItem();
	const auto sent = shown.address.written();
	CHECK(keys && files::sees(*shown.files, copy, [&] { return shown.files->troubleOf(copy).value(QStringLiteral("words")).toString().startsWith(QStringLiteral("plan.csv is part old, part new.")); }));
	calm(shown.window);
	CHECK(shown.window->activeFocusItem() == keys && shown.fileShown()->devicePath() == files::note && shown.tabs().size() == 2 && !shown.item("filesQuestionCancel") && !shown.item("fileTrouble") && shown.address.written() == sent);
	// The row: one way on it, and both once it is open; its menu has both.
	const auto row = [&] { return shown.item("problemRow"); };
	CHECK(row() && shown.items("problemRow").size() == 1 && shown.text("problemFix") == QStringLiteral("Write again\u2026") && !shown.item("problemAlso"));
	shown.press(row());
	CHECK(await([&] { return shown.item("problemAlso"); }) && shown.text("problemAlso") == QStringLiteral("Put back what it had\u2026") && shown.text("problemFix") == QStringLiteral("Write again\u2026"));
	shown.picture(QStringLiteral("look-row"));
	shown.press(row(), Qt::RightButton);
	CHECK(shown.menuItems("problemsMenu").contains(QStringLiteral("Put back what it had\u2026")) && shown.menuItems("problemsMenu").contains(QStringLiteral("Write again\u2026")));
	shown.key(Qt::Key_Escape);
	CHECK(await([&] { return !shown.menu("problemsMenu"); }));
	// Over the file itself.
	shown.press(shown.tabs()[0]);
	CHECK(await([&] { return shown.item("fileTrouble"); }) && links() == QStringList({QStringLiteral("Write again\u2026"), QStringLiteral("Put back what it had\u2026")}) && shown.text("fileTrouble", "words") == shown.text("problemText"));
	shown.picture(QStringLiteral("look-part"));
	// Narrow: all of it is there, and each to be had.
	shown.size(320, 560);
	for (const char* each : {"fileTrouble_write", "fileTrouble_putBack", "problemFixUnder", "problemAlsoUnder"}) {
		auto* at = shown.item(each);
		CHECK(at && at->isVisible());
		const auto place = at->mapRectToScene(QRectF(0, 0, at->width(), at->height()));
		CHECK(QRectF(0, 0, 320, 560).contains(place) && at->width() >= at->implicitWidth() - 1);
	}
	CHECK(!shown.item("problemFix"));
	shown.picture(QStringLiteral("look-part-narrow"));
	shown.size(900, 560);
	shown.click("fileTrouble_putBack");
	CHECK(await([&] { return shown.item("filesQuestionPutBack"); }) && shown.address.written() == sent);
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.click("filesQuestionPutBack");
	CHECK(shown.idle() && await([&] { return !shown.item("fileTrouble") && !shown.item("problemRow"); }) && shown.address.held(Who::Store, files::plan) == files::bytesOf(Who::Store, files::plan));
	// It forgot it: amber, and it stays until it is put away, here on the row.
	cut(files::Wrong::LosesLater);
	shown.address.restart(Who::Store);
	shown.connects();
	CHECK(files::sees(*shown.files, copy, [&] { return shown.text("fileTrouble", "words").startsWith(QStringLiteral("plan.csv is as it was before: nothing of your copy is there.")); }));
	calm(shown.window);
	CHECK(shown.item("fileTrouble")->property("severity").toInt() == 1 && links() == QStringList({QStringLiteral("Write again\u2026"), QStringLiteral("Put away")}));
	shown.picture(QStringLiteral("look-old"));
	shown.press(row());
	shown.click("problemAlso");
	CHECK(await([&] { return !shown.item("fileTrouble") && !shown.item("problemRow"); }));
	// Too slow a line for one that nobody waits for: a button that reads it, without a time, for it is another line than before the write; how far that is, and Cancel.
	cut(files::Wrong::LosesLater);
	shown.connects();
	shown.address.slow(400);
	const auto button = [&] { return links() == QStringList({QStringLiteral("Write again\u2026"), QStringLiteral("Check it")}); };
	CHECK(await(button, 8000));
	calm(shown.window);
	shown.picture(QStringLiteral("look-maybe"));
	shown.click("fileTrouble_check");
	CHECK(await([&] { return shown.text("fileTrouble", "words").startsWith(QStringLiteral("Checking plan.csv, ")); }, 8000) && links() == QStringList{QStringLiteral("Cancel")});
	calm(shown.window);
	shown.picture(QStringLiteral("look-checking"));
	QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
	shown.click("fileTrouble_cancel");
	CHECK(await(button));
	shown.address.slow(0);
	QTest::qWait(500);
	shown.click("fileTrouble_check");
	CHECK(await([&] { return shown.text("fileTrouble", "words").startsWith(QStringLiteral("plan.csv is part old, part new.")); }, 8000));
	CHECK(shown.quiet());
}

// What is another in a file is told whatever its names and values are.
void signs()
{
	Shown kitchen(QStringLiteral("    TelemetryFilesTabs { files: dev.files; listShown: false; toolsShown: false; anchors.fill: parent }"));
	CHECK(kitchen.files->open(files::json) && kitchen.idle());
	kitchen.change(files::json);
	CHECK(kitchen.files->open(files::json) && kitchen.idle());
	const auto differs = [&](const char* there, const char* here) {
		CHECK(files::write(kitchen.latestOf(files::json), there) && files::write(kitchen.copyOf(files::json), here));
		kitchen.files->opened()->fileSaved(kitchen.copyOf(files::json));
		calm(kitchen.window);
		return kitchen.item("fileNote") ? kitchen.text("fileNote", "words").section(QStringLiteral("file. "), 1).section(QStringLiteral(" Your copy"), 0, 0) : QString{};
	};
	const auto list = differs("[1, 2]", "[1, 2, 3]"), percent = differs("{ \"%2\": \"%3\", \"b\": 1, \"c\": 1 }", "{ \"%2\": \"%1\", \"b\": 2, \"c\": 2 }");
	std::printf("  %s | %s\n", qPrintable(list), qPrintable(percent));
	CHECK(list == QStringLiteral("the list: [2] on the device, [3] in your copy."));
	CHECK(percent == QStringLiteral("%2: %3 on the device, %1 in your copy, and 2 more are different."));
}

void windows()
{
	const QString body = row + QStringLiteral(R"(
    property alias second: second
    TelemetryWindow { id: second; objectName: "second"; width: 1000; height: 480; visible: true
        RowLayout { anchors.fill: parent; spacing: 0; TelemetryFilesPanel { files: dev.files } TelemetryFilesTabs { files: dev.files } } })");
	const auto keysIn = [](const QQuickWindow* window, const char* name) {
		for (auto* at = window->activeFocusItem(); at; at = at->parentItem())
			if (at->objectName() == QLatin1String(name))
				return true;
		return false;
	};
	const auto asks = [](QQuickWindow* window) { return visual(window->contentItem(), "filesQuestionCancel") != nullptr; };
	const auto active = [](QQuickWindow* window) {
		window->requestActivate();
		CHECK(await([&] { return QGuiApplication::focusWindow() == window; }));
		calm(window);
	};
	const auto pressed = [](QQuickWindow* window, const char* name) {
		auto* on = visual(window->contentItem(), name);
		CHECK(on);
		QTest::mouseClick(window, Qt::LeftButton, {}, on->mapToScene(QPointF(on->width() / 2, on->height() / 2)).toPoint());
		QTest::qWait(60);
	};
	{
		Shown shown(body);
		auto* first = shown.window;
		auto* second = shown.root->property("second").value<QQuickWindow*>();
		CHECK(second);
		shown.open(files::week);
		shown.open(files::notes);
		for (auto* window : {second, first, second}) {
			active(window);
			visual(window->contentItem(), "deviceFilesTree")->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_F6);
			CHECK(await([&] { return keysIn(window, "fileTabs"); }, 1000) && QGuiApplication::focusWindow() == window);
			QTest::keyClick(window, Qt::Key_F6);
			CHECK(await([&] { return keysIn(window, "filesList"); }, 1000) && QGuiApplication::focusWindow() == window);
		}
		shown.change(files::notes);
		CHECK(shown.files->open(files::notes) && shown.idle());
		for (auto* window : {first, second, first}) {
			auto* other = window == first ? second : first;
			active(window);
			CHECK(await([&] { return visual(window->contentItem(), "fileNoteReplace"); }));
			pressed(window, "fileNoteReplace");
			CHECK(await([&] { return asks(window); }, 1500) && !asks(other));
			// It does not follow the person into the other one.
			active(other);
			QTest::qWait(50);
			CHECK(asks(window) && !asks(other));
			active(window);
			QTest::keyClick(window, Qt::Key_Escape);
			CHECK(await([&] { return !asks(window) && shown.files->question().isEmpty(); }, 1500));
		}
		// While it is asked in the one, the other opens what needs no answer.
		active(first);
		pressed(first, "fileNoteReplace");
		CHECK(await([&] { return asks(first); }, 1500));
		active(second);
		CHECK(shown.files->opened()->rowOf(shown.copyOf(files::json)) < 0 && shown.files->open(files::json) && shown.idle() && shown.files->opened()->rowOf(shown.copyOf(files::json)) >= 0 && asks(first));
		// Minimised under it, nobody would see it there: the open one asks. And so where code calls.
		first->showMinimized();
		CHECK(await([&] { return asks(second); }, 1500) && !asks(first));
		CHECK(shown.files->answer(shown.files->question().value(QStringLiteral("number")).toInt(), ux::TelemetryFiles::Cancel) && await([&] { return !asks(second); }, 1500));
		first->showNormal();
		active(first);
		first->showMinimized();
		QTest::qWait(50);
		CHECK(shown.files->replaceCopy(files::notes) && await([&] { return asks(second); }, 1500) && !asks(first));
		CHECK(shown.files->answer(shown.files->question().value(QStringLiteral("number")).toInt(), ux::TelemetryFiles::Cancel) && await([&] { return !asks(second); }, 1500));
		first->showNormal();
		CHECK(shown.files->open(files::notes) && shown.idle() && await([&] { return visual(second->contentItem(), "fileNoteReplace"); }));
		// Its window is closed under it: the other one asks.
		active(second);
		pressed(second, "fileNoteReplace");
		CHECK(await([&] { return asks(second); }, 1500));
		second->hide();
		CHECK(await([&] { return asks(first); }, 1500));
		// And that one too: nobody can answer, and what waited behind it is not left there.
		shown.change(files::week);
		CHECK(shown.files->replaceCopy(files::week));
		first->hide();
		CHECK(await([&] { return shown.files->question().isEmpty(); }, 1500) && shown.files->problem().contains(QStringLiteral("nobody is there any more to answer")));
		CHECK(!shown.files->replaceCopy(files::notes) && shown.files->question().isEmpty() && !shown.files->problem().isEmpty());
		std::printf("  %s\n", qPrintable(shown.files->problem()));
		first->show();
		CHECK(QTest::qWaitForWindowExposed(first));
		CHECK(shown.files->replaceCopy(files::notes) && await([&] { return asks(first); }, 1500) && shown.quiet());
		CHECK(shown.files->answer(shown.files->question().value(QStringLiteral("number")).toInt(), ux::TelemetryFiles::Cancel));
	}
	// The list has a window of its own, which the person closes: the tabs have the list, and ask.
	{
		Shown shown(tabsAlone + QStringLiteral(R"(
    property alias second: second
    TelemetryWindow { id: second; objectName: "second"; width: 500; height: 480; visible: true
        TelemetryFilesPanel { files: dev.files; anchors.fill: parent } })"));
		auto* second = shown.root->property("second").value<QQuickWindow*>();
		CHECK(shown.files->open(files::json) && shown.idle() && !shown.item("tabFiles"));
		// The two are in two windows: F6 brings the other one to the front.
		active(shown.window);
		CHECK(shown.one(files::json));
		QTest::keyClick(shown.window, Qt::Key_F6);
		CHECK(await([&] { return QGuiApplication::focusWindow() == second && keysIn(second, "filesList"); }, 1500));
		QTest::keyClick(second, Qt::Key_F6);
		CHECK(await([&] { return QGuiApplication::focusWindow() == shown.window && keysIn(shown.window, "fileTabs"); }, 1500));
		second->hide();
		CHECK(await([&] { return shown.item("tabFiles") != nullptr; }, 1500));
		active(shown.window);
		CHECK(shown.one(files::json));
		shown.change(files::json);
		CHECK(shown.files->open(files::json) && shown.idle() && await([&] { return shown.item("fileNoteReplace"); }));
		shown.click("fileNoteReplace");
		CHECK(await([&] { return asks(shown.window); }, 1500));
		shown.click("filesQuestionCancel");
		CHECK(shown.files->open(files::notes) && shown.idle() && await([&] { return shown.fileShown() && shown.fileShown()->devicePath() == files::notes; }));
		second->show();
		CHECK(QTest::qWaitForWindowExposed(second) && await([&] { return !shown.item("tabFiles"); }, 1500) && shown.quiet());
	}
}

// What can be seen of an item, in the window.
QRectF seen(const QQuickItem* item, QRectF of);

// The tab with the mark is in sight whatever is said on it, also when that is said a moment later.
void inSight()
{
	for (const int width : {320, 420, 520, 900}) {
		Shown shown(width == 900 ? row : tabsAlone, {.width = width});
		const auto whole = [&](const char* after) {
			QTest::qWait(60);
			calm(shown.window);
			for (auto* each : shown.tabs())
				if (visual(each, "fileTabMark")) {
					const auto part = seen(each, QRectF(0, 0, each->width(), each->height())).width();
					if (part < std::min(each->width(), shown.item("fileTabsStrip")->width()) - 1) {
						std::printf("  %d px, %s: %.0f of %.0f px\n", width, after, part, each->width());
						return false;
					}
				}
			return true;
		};
		for (const auto& path : {files::week, files::json, files::notes, files::day})
			CHECK(shown.files->open(path) && shown.idle() && whole("opened"));
		shown.change(files::json);
		CHECK(shown.files->open(files::json) && shown.idle() && whole("beside"));
		for (int turn = 0; turn < 7; ++turn) {
			shown.key(Qt::Key_Tab, Qt::ControlModifier);
			CHECK(whole("Ctrl+Tab"));
		}
		shown.key(Qt::Key_W, Qt::ControlModifier);
		CHECK(whole("Ctrl+W") && shown.quiet());
	}
}

// One Ctrl+W more than there are files is not the window's, wherever the list is by then; without tabs beside it, it is.
void onceMore()
{
	const auto own = QStringLiteral("    Shortcut { sequence: 'Ctrl+W'; onActivated: root.told = root.told.concat(['closed']) }\n    Shortcut { sequence: 'Ctrl+Shift+W'; onActivated: root.told = root.told.concat(['all']) }\n");
	for (const int width : {1200, 500}) {
		Shown shown(own + row, {.width = width});
		const auto told = [&] { return shown.root->property("told").toList().size(); };
		CHECK(shown.files->open(files::week) && shown.files->open(files::notes) && shown.idle());
		CHECK(await([&] { return shown.keysIn(shown.viewer()); }));
		for (int turn = 0; turn < 4; ++turn)
			shown.key(Qt::Key_W, Qt::ControlModifier);
		CHECK(shown.tabs().isEmpty() && told() == 0 && shown.keysIn("filesList"));
		// In the list beside open files it closes none and does not close the window; all are closed by the other.
		CHECK(shown.files->open(files::week) && shown.files->open(files::notes) && shown.idle() && await([&] { return shown.tabs().size() == 2; }));
		shown.key(Qt::Key_F6);
		if (!shown.keysIn("filesList"))
			shown.key(Qt::Key_F6);
		CHECK(shown.keysIn("filesList"));
		shown.key(Qt::Key_W, Qt::ControlModifier);
		CHECK(shown.tabs().size() == 2 && told() == 0);
		shown.key(Qt::Key_W, Qt::ControlModifier | Qt::ShiftModifier);
		CHECK(shown.tabs().isEmpty() && told() == 0 && shown.quiet());
	}
	Shown alone(own + QStringLiteral("    TelemetryFilesPanel { files: dev.files; anchors.fill: parent }"));
	alone.press(alone.listed(files::week));
	alone.key(Qt::Key_W, Qt::ControlModifier);
	CHECK(alone.root->property("told").toList().size() == 1);
}

// The panels are taken away in the turn after a file came, was closed, was changed, or something was asked: not a word in the
// program's output.
void goesAway()
{
	const auto body = QStringLiteral("    property alias holds: both\n    Loader { id: both; anchors.fill: parent; sourceComponent: RowLayout { spacing: 0; property alias a: one; property alias b: two\n"
	                                 "        Loader { id: one; Layout.fillHeight: true; Layout.preferredWidth: 340; sourceComponent: TelemetryFilesPanel { files: dev.files } }\n"
	                                 "        Loader { id: two; Layout.fillWidth: true; Layout.fillHeight: true; sourceComponent: TelemetryFilesTabs { files: dev.files } } } }");
	const QStringList ways{QStringLiteral("holds.item.a.active = false"), QStringLiteral("holds.item.b.active = false"), QStringLiteral("holds.active = false")};
	for (const auto& way : ways)
		for (int what = 0; what < 5; ++what) {
			Shown shown(body);
			shown.open(files::json);
			shown.change(files::json);
			switch (what) {
			case 0: CHECK(shown.files->openBeside(files::big)); break;
			case 1: shown.files->opened()->close(0); break;
			case 2: CHECK(shown.files->replaceCopy(files::json)); break;
			case 3: CHECK(shown.files->replaceCopy(files::json) && await([&] { return shown.item("filesQuestionCancel"); })); break;
			default:
				CHECK(shown.files->open(files::json) && shown.idle() && shown.files->open(files::notes));
				shown.window->resize(700, 480);
			}
			shown.run(way);
			QTest::qWait(60);
			if (!shown.quiet())
				std::printf("  %s, %d\n", qPrintable(way), what);
			CHECK(shown.quiet());
			(void)shown.files->answer(shown.files->question().value(QStringLiteral("number")).toInt(), ux::TelemetryFiles::Cancel);
		}
}

// ---- a window with keys, menus, questions and a project of its own, as the client's ----
void ownWindow()
{
	Shown shown(QStringLiteral("    property bool on: false\n    property string why\n    Shortcut { sequence: 'F6'; onActivated: root.told = root.told.concat(['F6']) }\n"
	                           "    Connections { target: dev.files; function onAsked(question) { root.told = root.told.concat([question.what]) } }\n"
	                           "    TelemetryFilesTabs { id: tabs; files: dev.files; listShown: false; toolsShown: false; takesTabKeys: false; questionsShown: false; writeBlocked: root.why; visible: root.on; anchors.fill: parent\n"
	                           "        onWriteRequested: root.told = root.told.concat(['write']); onProgramRequested: file => root.told = root.told.concat(['program']) }"));
	const auto told = [&] {
		const auto all = shown.root->property("told").toStringList();
		shown.root->setProperty("told", QVariantList{});
		return all;
	};
	const auto quoted = [](const QString& file) { return QStringLiteral("'%1'").arg(file); };
	const auto front = [&] { return shown.fileShown() ? shown.fileShown()->localFile() : QString{}; };
	const auto week = shown.copyOf(files::week), notes = shown.copyOf(files::notes);
	// Out of sight nothing is asked of the device; once the program itself opens a file its tab is there, and how it is looked at can be said.
	CHECK(!shown.files->used());
	CHECK(shown.files->open(files::week) && shown.files->open(files::notes) && shown.idle() && shown.files->used());
	CHECK(shown.run(QStringLiteral("tabs.viewers().length")).toInt() == 2 && shown.run(QStringLiteral("tabs.viewerOf(%1).mode = 'hex'").arg(quoted(week))).toString() == QStringLiteral("hex"));
	shown.root->setProperty("on", true);
	calm(shown.window);
	CHECK(front() == notes && !shown.item("tabFiles"));
	// To the front, round, and closed by their places.
	CHECK(shown.run(QStringLiteral("tabs.show(%1)").arg(quoted(week))).toBool() && shown.one(files::week) && shown.viewer()->property("shownMode") == QStringLiteral("hex"));
	CHECK(!shown.run(QStringLiteral("tabs.show('elsewhere')")).toBool() && shown.one(files::week) && shown.run(QStringLiteral("tabs.viewerOf('elsewhere') === null")).toBool());
	shown.run(QStringLiteral("tabs.step(1)"));
	CHECK(shown.one(files::notes));
	shown.run(QStringLiteral("tabs.step(1)"));
	CHECK(shown.one(files::week));
	shown.run(QStringLiteral("tabs.step(-1)"));
	CHECK(shown.one(files::notes));
	// No list to go to: the key is the window's.
	shown.key(Qt::Key_F6);
	CHECK(told() == QStringList{QStringLiteral("F6")});
	// Three of one name, two of them of this computer alone.
	const auto here = shown.dir.filePath(QStringLiteral("project/a/notes.txt")), there = shown.dir.filePath(QStringLiteral("project/b/notes.txt"));
	CHECK(files::write(here, "one\n") && files::write(there, "two\n") && shown.files->opened()->open(here) == 2 && shown.files->opened()->open(there) == 3);
	const auto suffixes = [&] {
		QStringList out;
		for (auto* each : shown.tabs())
			out << each->property("suffix").toString();
		return out;
	};
	CHECK(await([&] { return suffixes() == QStringList({QString{}, QStringLiteral("device"), QStringLiteral("a"), QStringLiteral("b")}); }));
	// Of a file of this computer alone nothing is read again and nothing written.
	shown.run(QStringLiteral("tabs.show(%1)").arg(quoted(here)));
	const auto menuOfFront = [&] {
		shown.press(shown.tabs()[shown.files->opened()->rowOf(front())], Qt::RightButton);
		return shown.menuItems("fileTabMenu");
	};
	auto items = menuOfFront();
	CHECK(front() == here && items.contains(QStringLiteral("Close tabs to the right")) && items.filter(QStringLiteral("device")).isEmpty());
	shown.key(Qt::Key_Escape);
	// Written by the program, where it can be.
	shown.run(QStringLiteral("tabs.show(%1)").arg(quoted(notes)));
	auto* write = shown.root->findChild<QObject*>(QStringLiteral("fileTabMenuWrite"));
	shown.root->setProperty("why", QStringLiteral("not now"));
	CHECK(menuOfFront().contains(QStringLiteral("Write to the device…")) && !write->property("enabled").toBool());
	shown.root->setProperty("why", QString{});
	CHECK(write->property("enabled").toBool());
	shown.picks("fileTabMenu", "fileTabMenuWrite");
	CHECK(told() == QStringList{QStringLiteral("write")});
	// A program of one's own from the descriptor, and why that is not to be edited.
	CHECK(shown.files->open(descriptor) && shown.idle() && shown.run(QStringLiteral("tabs.show(%1)").arg(quoted(shown.copyOf(descriptor)))).toBool());
	CHECK(shown.item("fileViewerProgram") && shown.viewer()->property("stateText") == QStringLiteral("Read-only · made by the device's firmware"));
	CHECK(menuOfFront().contains(QStringLiteral("Your own Qt program…")));
	shown.picks("fileTabMenu", "fileTabMenuProgram");
	CHECK(told() == QStringList{QStringLiteral("program")});
	// Saved over a file that is open with edits: they stay, and it is said; taken back, they can be done again, and what was saved can be had.
	auto* mine = shown.files->opened()->contentFor(here);
	mine->setEditing(true);
	CHECK(shown.run(QStringLiteral("tabs.show(%1)").arg(quoted(here))).toBool() && mine->overwrite(0, "O") && shown.files->download(files::notes, here) && shown.idle());
	CHECK(await([&] { return shown.item("fileChangedOutside"); }) && shown.text("fileChangedOutside", "words") == QStringLiteral("The device's file was saved over this one. Your edits are not saved.") && !shown.item("fileChangedOutsideShow"));
	CHECK(mine->history()->undo() && !mine->modified());
	CHECK(await([&] { return shown.text("fileChangedOutside", "words") == QStringLiteral("The device's file was saved over this one. What is shown is from before."); }) && shown.item("fileChangedOutsideShow")
	      && shown.tabNames().contains(QStringLiteral("notes.txt ● a")));
	shown.picture(QStringLiteral("from-before"));
	CHECK(mine->history()->redo() && await([&] { return !shown.item("fileChangedOutsideShow"); }) && mine->history()->undo());
	CHECK(await([&] { return shown.item("fileChangedOutsideShow"); }) && menuOfFront().contains(QStringLiteral("Show the downloaded file")));
	shown.picks("fileTabMenu", "fileTabMenuAsItIs");
	CHECK(await([&] { return !shown.item("fileChangedOutside") && mine->bytes() == files::read(here); }) && mine->bytes() == files::read(notes));
	// Another program over edits that were taken back: the same, in its words.
	mine->setEditing(true);
	CHECK(mine->overwrite(0, "O") && mine->history()->undo() && files::write(here, "from another program\n"));
	shown.files->opened()->fileSaved(here); // what tells the panel to look again; a program that comes back to the front does
	CHECK(await([&] { return shown.text("fileChangedOutside", "words") == QStringLiteral("Another program changed this copy. What is shown is from before."); }));
	shown.click("fileChangedOutsideShow");
	CHECK(await([&] { return !shown.item("fileChangedOutside") && mine->bytes() == "from another program\n"; }));
	// What is asked, the program asks, alone.
	shown.change(files::notes);
	CHECK(shown.files->replaceCopy(files::notes) && await([&] { return !shown.root->property("told").toList().isEmpty(); }));
	calm(shown.window);
	auto* question = shown.root->findChild<QObject*>(QStringLiteral("filesQuestion"));
	CHECK(told() == QStringList{QStringLiteral("copy")} && question && !question->property("visible").toBool());
	CHECK(shown.files->answer(shown.files->question().value(QStringLiteral("number")).toInt(), ux::TelemetryFiles::Cancel));
	// Several closed at once, those with edits asked about first.
	mine->setEditing(true);
	CHECK(mine->overwrite(0, "F") && mine->modified());
	shown.run(QStringLiteral("tabs.close([%1, %2, 'elsewhere'])").arg(quoted(here), quoted(there)));
	auto* unsaved = shown.root->findChild<QObject*>(QStringLiteral("fileTabsUnsaved"));
	CHECK(unsaved && await([&] { return unsaved->property("opened").toBool(); }) && shown.tabs().size() == 5);
	QMetaObject::invokeMethod(unsaved, "discarded");
	CHECK(await([&] { return shown.tabs().size() == 3; }) && files::read(here) == "from another program\n" && shown.quiet());
	// Where nobody makes a program of one's own the descriptor offers none.
	Shown plain(row);
	CHECK(plain.files->open(descriptor) && plain.idle() && await([&] { return plain.viewer() && plain.viewer()->property("ready").toBool(); }) && !plain.item("fileViewerProgram") && plain.quiet());
}

// ---- 4. every state, narrow, in large letters, in longer words ----
// Every word 40 % longer, as another language has it.
struct Longer : QTranslator {
	bool isEmpty() const override { return false; }
	QString translate(const char*, const char* source, const char*, int) const override
	{
		const auto text = QString::fromUtf8(source);
		auto words = text.section(QLatin1Char('\t'), 0, 0);
		const auto keys = text.mid(words.size());
		if (std::count_if(words.cbegin(), words.cend(), [](QChar each) { return each.isLetter(); }) > 4)
			words += QLatin1Char(' ') + QStringLiteral("lang ").repeated(1 + int(words.size() * 2 / 25)).trimmed();
		return words + keys;
	}
};

// What can be seen of an item, in the window.
QRectF seen(const QQuickItem* item, QRectF of)
{
	auto out = item->mapRectToScene(of);
	for (auto* above = item->parentItem(); above; above = above->parentItem())
		if (above->clip())
			out = out.intersected(above->mapRectToScene(QRectF(0, 0, above->width(), above->height())));
	return out.intersected(QRectF(QPointF{}, QSizeF(item->window()->size())));
}

void looks(Shown& shown, const QString& state, int& texts)
{
	calm(shown.window);
	struct Word {
		QRectF place;
		QString text;
	};
	std::vector<Word> words;
	QStringList wrong;
	const std::function<void(QQuickItem*, double)> walk = [&](QQuickItem* at, double opacity) {
		opacity *= at->opacity();
		if (!at->isVisible() || opacity < 0.05)
			return;
		const auto text = at->property("text").toString();
		if (at->property("contentWidth").isValid() && at->property("elide").isValid() && !text.isEmpty()) {
			const double width = at->property("contentWidth").toDouble(), room = at->width(), height = at->property("contentHeight").toDouble();
			const int side = at->property("effectiveHorizontalAlignment").toInt(), up = at->property("verticalAlignment").toInt();
			const double x = side == Qt::AlignRight ? room - width : side == Qt::AlignHCenter ? (room - width) / 2 : 0;
			const double y = up == Qt::AlignVCenter ? (at->height() - height) / 2 : up == Qt::AlignBottom ? at->height() - height : 0;
			const auto place = seen(at, QRectF(x, y, width, height));
			// A name or a path may give way, what stands in an empty field, a heading whose links stand beside it, and the lines at the foot, which their tips have
			// whole. A reason and what can be pressed may not.
			const QStringList yields{QStringLiteral("deviceFilesTransfersHeading"), QStringLiteral("fileViewerState"), QStringLiteral("hexStatus")};
			const bool name = text.contains(QStringLiteral(".csv")) || text.contains(QStringLiteral(".bin")) || text.contains(QStringLiteral(".json")) || text.contains(QStringLiteral(".txt")) ||
			                  text.contains(QStringLiteral(".key")) || text.contains(QStringLiteral("int16 ")) || text.startsWith(QLatin1Char('{')) || text.contains(QLatin1Char('/')) || text.contains(QLatin1Char('\\'));
			if (at->property("truncated").toBool() && !name && !yields.contains(at->objectName()) && !QByteArray(at->metaObject()->className()).contains("Placeholder") && place.width() > 0)
				wrong << QStringLiteral("cut: ") + text;
			if (place.width() > 1 && place.height() > 1)
				words.push_back({place.adjusted(1, 1.5, -1, -1.5), text});
		}
		for (auto* each : at->childItems())
			walk(each, opacity);
	};
	// Under a question the rest is dimmed.
	auto* overlay = shown.item("filesQuestionWords");
	for (const char* const each : {"filesCutWords", "filesEarlierWords"})
		if (!overlay)
			overlay = shown.item(each);
	for (const auto* each : shown.root->findChildren<QObject*>(QStringLiteral("filesLeavingEdits")))
		if (each->property("opened").toBool())
			overlay = each->property("contentItem").value<QQuickItem*>();
	if (overlay)
		while (overlay->parentItem() && overlay->parentItem()->parentItem() != shown.window->contentItem())
			overlay = overlay->parentItem();
	walk(overlay ? overlay : shown.window->contentItem(), 1);
	for (std::size_t one = 0; one < words.size(); ++one)
		for (std::size_t other = one + 1; other < words.size(); ++other)
			// A table keeps cells that it does not draw for the next row it needs; here they are under their like.
			if (words[one].place.intersects(words[other].place) && !(words[one].place == words[other].place && words[one].text == words[other].text))
				wrong << QStringLiteral("over one another: \"%1\" and \"%2\"").arg(words[one].text, words[other].text);
	// All that there is no room for is in the menu of the three dots.
	if (auto* more = shown.item("fileViewerMore"); more && more->mapRectToScene(QRectF(0, 0, more->width(), more->height())).right() > shown.window->width())
		wrong << QStringLiteral("the three dots are outside");
	texts += int(words.size());
	shown.picture(state);
	if (!wrong.isEmpty())
		std::printf("  %s:\n    %s\n", qPrintable(state), qPrintable(wrong.join(QStringLiteral("\n    "))));
	CHECK(wrong.isEmpty());
}

void statesOf(const QString& name, int width, double body)
{
	int texts = 0;
	const auto state = [&](const char* what) { return QStringLiteral("state-%1-%2").arg(name, QLatin1String(what)); };
	{
		Shown shown(row, {.width = width, .height = 440, .connects = false, .body = body});
		looks(shown, state("away"), texts);
		shown.address.slow(30);
		CHECK(shown.session->open() && await([&] { return shown.item("deviceFilesReading"); }));
		looks(shown, state("list"), texts);
		shown.address.slow(0);
		CHECK(await([&] { return shown.listed(files::json); }));
		shown.press(shown.listed(files::json));
		looks(shown, state("chosen"), texts);
		// Several downloads: one that failed, one that is saved, one that runs, one that waits.
		const auto to = [&](const char* file) { return shown.dir.filePath(QStringLiteral("bench/") + QLatin1String(file)); };
		shown.address.breaks(files::day);
		CHECK(shown.files->download(files::day, to("2026-12-25.csv")) && shown.idle());
		looks(shown, state("failed"), texts);
		CHECK(shown.files->download(files::notes, to("notes.txt")) && shown.idle());
		shown.address.slow(25);
		CHECK(shown.files->download(files::big, to("capture.bin")) && shown.files->download(files::json, to("settings.json")));
		CHECK(await([&] { return shown.item("deviceFilesCancelAll"); }));
		QTest::qWait(2600);
		looks(shown, state("runs"), texts);
		// What runs is in sight, whatever has ended before it.
		bool running = false;
		for (auto* each : shown.items("deviceFileTransfer"))
			running = running || (each->property("state").toInt() == 1 && seen(each, QRectF(0, 0, each->width(), each->height())).height() > each->height() / 2);
		CHECK(running);
		shown.press(shown.listed(files::week), Qt::LeftButton, {}, true);
		CHECK(await([&] { return shown.text("fileViewerFigures").length() > 0; }));
		looks(shown, state("waits"), texts);
		shown.files->transfers()->cancelAll();
		CHECK(shown.idle());
		if (shown.item("tabFiles"))
			shown.click("tabFiles");
		looks(shown, state("cancelled"), texts);
		shown.press(shown.listed(files::big), Qt::LeftButton, {}, true);
		CHECK(await([&] { return shown.fileShown() && shown.fileShown()->loading() && shown.fileShown()->progress() > 0.1; }));
		looks(shown, state("opening"), texts);
		shown.address.slow(0);
		CHECK(shown.idle());
		looks(shown, state("bytes"), texts);
	}
	{
		Shown shown(row, {.width = width, .height = 440, .body = body});
		const auto opens = [&](const QString& path) {
			CHECK(shown.files->open(path) && shown.idle() && await([&] { return shown.fileShown() && shown.fileShown()->devicePath() == path && shown.fileShown()->loaded(); }));
		};
		opens(files::week);
		looks(shown, state("table"), texts);
		opens(files::json);
		auto bytes = files::read(shown.copyOf(files::json));
		for (int at = 0; at < 12; ++at)
			bytes[at + 4] = 'x';
		CHECK(files::write(shown.copyOf(files::json), bytes));
		opens(files::json);
		looks(shown, state("beside"), texts);
		CHECK(shown.files->replaceCopy(files::json) && await([&] { return shown.item("filesQuestionWords"); }));
		looks(shown, state("replace"), texts);
		shown.key(Qt::Key_Escape);
		CHECK(shown.files->download(files::week, shown.dir.filePath(QStringLiteral("bench/logs/events.csv"))) && shown.files->download(files::day, shown.dir.filePath(QStringLiteral("bench/logs/2026-12-25.csv"))) && shown.idle());
		CHECK(shown.files->downloadInto({files::week, files::day, files::notes}, shown.dir.filePath(QStringLiteral("bench"))) && await([&] { return shown.item("filesQuestionSafe"); }));
		looks(shown, state("files"), texts);
		shown.key(Qt::Key_Escape);
		shown.address.breaks(files::day);
		CHECK(shown.files->open(files::day) && shown.idle() && await([&] { return shown.item("fileViewerReadAgain"); }));
		looks(shown, state("unread"), texts);
		CHECK(shown.quiet());
	}
	// Written back: of a device that does not say which one it is, stopped in the middle, afterwards, and where another file stands there.
	{
		Shown shown(row, {.width = width, .height = 440, .who = Who::NamelessStore, .more = QStringLiteral("allowChanges: true;"), .body = body});
		CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }) && shown.files->open(files::plan) && shown.idle() && await([&] { return shown.item("fileViewerMore"); }));
		// As text: a table of so many rows keeps cells that nobody sees, one over the other.
		shown.viewer()->setProperty("mode", QStringLiteral("text"));
		looks(shown, state("same"), texts);
		// Edited, and the window closes over it.
		auto* content = shown.fileShown();
		QMetaObject::invokeMethod(shown.viewer(), "startEditing");
		CHECK(content->overwrite(0, "@@"));
		looks(shown, state("edit"), texts);
		const auto dialog = [&](const char* name) {
			for (auto* each : shown.root->findChildren<QObject*>(QLatin1String(name)))
				if (each->property("opened").toBool())
					return each;
			return static_cast<QObject*>(nullptr);
		};
		CHECK(!shown.window->close() && await([&] { return dialog("filesLeavingEdits") != nullptr; }));
		looks(shown, state("leaving"), texts);
		QMetaObject::invokeMethod(dialog("filesLeavingEdits"), "reject");
		content->discard();
		content->setEditing(false);
		shown.viewer()->setProperty("mode", QStringLiteral("text"));
		const auto copy = shown.files->deviceFolder() + files::plan;
		auto bytes = files::read(copy);
		bytes[2500] = '#';
		const auto asks = [&](const char* button) {
			CHECK(await([&] { return shown.item(button); }));
			QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
		};
		CHECK(files::write(copy, bytes) && shown.files->write(files::plan));
		asks("filesQuestionWrite");
		looks(shown, state("write"), texts);
		shown.address.goesWrong(files::Wrong::RefusesLater);
		shown.address.slow(400);
		shown.click("filesQuestionWrite");
		CHECK(await([&] { return !shown.files->writing().isEmpty(); }) && !shown.window->close() && await([&] { return dialog("filesCut") != nullptr; }));
		looks(shown, state("cut"), texts);
		shown.click("filesCutWait");
		looks(shown, state("cut-waits"), texts);
		shown.click("filesCutCancel");
		shown.address.slow(0);
		asks("filesQuestionPutBack");
		looks(shown, state("write-stopped"), texts);
		// Put back, and that stops too: it is the putting back that goes on, and the copy is called by its name.
		shown.address.goesWrong(files::Wrong::RefusesLater);
		shown.click("filesQuestionPutBack");
		CHECK(await([&] { return shown.text("filesQuestionPutBack").startsWith(QStringLiteral("Put it back again")); }));
		asks("filesQuestionPutBack");
		CHECK(shown.text("filesQuestionWrite").startsWith(QStringLiteral("Write your copy")) && shown.item("filesQuestionPutBack")->isEnabled() && shown.item("filesQuestionWrite")->isEnabled());
		looks(shown, state("write-back"), texts);
		shown.click("filesQuestionCancel");
		CHECK(await([&] { return !shown.item("filesQuestionWords"); }));
		looks(shown, state("write-after"), texts);
		if (shown.item("tabFiles"))
			shown.click("tabFiles");
		looks(shown, state("write-after-list"), texts);
		CHECK(shown.files->openBeside(files::plan) && shown.idle() && shown.files->replaceCopy(files::plan));
		asks("filesQuestionReplace");
		shown.click("filesQuestionReplace");
		CHECK(shown.idle());
		bytes[10] = '#';
		CHECK(files::write(copy, bytes));
		shown.address.change(Who::NamelessStore, files::plan, '!');
		CHECK(shown.files->write(files::plan));
		asks("filesQuestionWrite");
		looks(shown, state("write-more"), texts);
		shown.click("filesQuestionWrite");
		asks("filesQuestionOpen");
		looks(shown, state("write-changed"), texts);
		shown.key(Qt::Key_Escape);
		// What is kept: the list, and one of them.
		CHECK(shown.files->openBeside(files::plan) && shown.idle() && await([&] { return shown.item("fileNote"); }));
		QMetaObject::invokeMethod(shown.viewer(), "earlierRequested");
		CHECK(await([&] { return shown.item("filesEarlierWords"); }));
		looks(shown, state("earlier-list"), texts);
		shown.key(Qt::Key_Return);
		CHECK(await([&] { return shown.item("fileNoteEarlier"); }));
		shown.viewer()->setProperty("mode", QStringLiteral("text"));
		looks(shown, state("earlier"), texts);
		shown.click("fileNoteTakeBack");
		CHECK(await([&] { return shown.item("fileTabsNotice"); }));
		shown.viewer()->setProperty("mode", QStringLiteral("text"));
		looks(shown, state("earlier-again"), texts);
		CHECK(shown.quiet());
	}
	// A cut, and what was found after it.
	for (const auto how : {files::Wrong::LosesLater, files::Wrong::LosesSave}) {
		Shown shown(withProblems, {.width = width, .height = 440, .who = Who::Store, .more = QStringLiteral("allowChanges: true;"), .body = body});
		const auto copy = shown.dir.filePath(QStringLiteral("devices/") + files::folderOf(Who::Store) + files::plan);
		CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }) && shown.files->open(files::plan) && shown.idle() && files::write(copy, files::read(copy).replace("20.5", "20.4")));
		ux::DeviceBytes::changed();
		shown.address.goesWrong(how);
		CHECK(shown.files->write(files::plan) && await([&] { return shown.item("filesQuestionWrite"); }));
		QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
		shown.click("filesQuestionWrite");
		CHECK(shown.idle() && await([&] { return !shown.session->connected(); }) && await([&] { return shown.item("fileTrouble"); }));
		shown.connects();
		CHECK(files::sees(*shown.files, copy, [&] { return shown.files->troubleOf(copy).value(QStringLiteral("words")).toString().startsWith(how == files::Wrong::LosesLater ? QStringLiteral("plan.csv is part old") : QStringLiteral("plan.csv has your copy")); }));
		shown.press(shown.item("problemRow"));
		shown.viewer()->setProperty("mode", QStringLiteral("text"));
		looks(shown, state(how == files::Wrong::LosesLater ? "look-part" : "look-unkept"), texts);
		CHECK(shown.quiet());
	}
	{
		Shown shown(row, {.width = width, .height = 440, .who = Who::Bare, .body = body});
		looks(shown, state("own"), texts);
	}
	{
		Shown shown(row, {.width = width, .height = 440, .more = QStringLiteral("files.folder: ''"), .body = body});
		looks(shown, state("none"), texts);
	}
	{
		Shown shown(stacked, {.width = width, .height = 440, .body = body});
		shown.run(QStringLiteral("list.folded = true"));
		shown.address.slow(15);
		CHECK(shown.files->download(files::big, shown.dir.filePath(QStringLiteral("bench/capture.bin"))) && shown.files->download(files::day, shown.dir.filePath(QStringLiteral("bench/day.csv"))));
		CHECK(await([&] { return shown.item("filesLast"); }));
		QTest::qWait(200);
		looks(shown, state("folded"), texts);
		CHECK(shown.quiet());
	}
	std::printf("  %s: %d texts\n", qPrintable(name), texts);
	CHECK(texts > 200);
}
void narrow() { statesOf(QStringLiteral("320"), 320, 0); }
void large() { statesOf(QStringLiteral("320-13pt"), 320, 13); }
void longer()
{
	Longer language;
	QCoreApplication::installTranslator(&language);
	statesOf(QStringLiteral("320-longer"), 320, 0);
	statesOf(QStringLiteral("1200-longer"), 1200, 0);
	QCoreApplication::removeTranslator(&language);
}
void wide()
{
	statesOf(QStringLiteral("1200"), 1200, 0);
	statesOf(QStringLiteral("520"), 520, 0);
}

// ---- 6. in a program without the library's style, on a light desktop ----
void inQtsStyle()
{
	Shown shown(QStringLiteral(R"(    palette { window: "#f0f0f0"; windowText: "#000000"; base: "#ffffff"; text: "#000000"; button: "#f0f0f0"; buttonText: "#000000"
              highlight: "#0078d7"; highlightedText: "#ffffff"; mid: "#a0a0a0"; dark: "#a0a0a0"; light: "#ffffff"; midlight: "#e3e3e3" }
    RowLayout { objectName: "all"; anchors.fill: parent; spacing: 0; TelemetryFilesPanel { files: dev.files } TelemetryFilesTabs { files: dev.files } })"),
	            {.width = 1000, .type = "ApplicationWindow"});
	const auto style = QGuiApplication::arguments().value(1).mid(6);
	unsigned looked = 0;
	const auto look = [&](const char* state) {
		// The pointer on nothing that has a tip: one would lie over the words.
		QTest::mouseMove(shown.window, QPoint(shown.window->width() - 3, shown.window->height() / 2));
		QTest::qWait(400);
		calm(shown.window);
		auto found = plain_contrast::look(shown.window, shown.item("all"));
		// The row of a file that cannot be read is dimmed, as what is off.
		found.unreadable.removeIf([&](const QString& each) { return each.contains(shown.run(QStringLiteral("String(Theme.textDisabled)")).toString()); });
		looked += unsigned(found.looked);
		if (!found.unreadable.isEmpty())
			std::printf("  %s: %s\n", state, qPrintable(found.unreadable.join(QStringLiteral("\n    "))));
		shown.picture(style + QLatin1Char('-') + QLatin1String(state));
		CHECK(found.unreadable.isEmpty());
	};
	look("empty");
	shown.address.breaks(files::day);
	CHECK(shown.files->download(files::day, shown.dir.filePath(QStringLiteral("bench/day.csv"))) && shown.idle());
	shown.open(files::week);
	shown.open(files::json);
	shown.change(files::json);
	shown.open(files::json);
	CHECK(shown.one(files::json));
	look("beside");
	shown.key(Qt::Key_Tab, Qt::ControlModifier);
	CHECK(shown.one(files::week));
	look("table");
	shown.size(420, 440);
	CHECK(shown.item("tabFiles"));
	shown.click("tabFiles");
	look("narrow");
	CHECK(shown.files->replaceCopy(files::json) && await([&] { return shown.item("filesQuestionCancel"); }) && shown.keysIn("filesQuestionCancel"));
	shown.picture(style + QStringLiteral("-question"));
	shown.key(Qt::Key_Escape);
	std::printf("  %u texts\n", looked);
	CHECK(looked > 60 && shown.quiet());
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::panelScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{
	    {"panel-one-file", oneFile}, {"panel-lines", bareLines}, {"panel-copies", copiesHere}, {"panel-days", days}, {"panel-followed", followed}, {"panel-queue", queue}, {"panel-whose", whose}, {"panel-own-window", ownWindow}, {"panel-windows", windows}, {"panel-saves", saves}, {"panel-closes", closes}, {"panel-unknown", unknown}, {"panel-yours", yours}, {"panel-other-device", otherDevice}, {"panel-signs", signs}, {"panel-write", writes}, {"panel-look", lookSeen}, {"panel-marked", inSight}, {"panel-once-more", onceMore}, {"panel-goes-away", goesAway},
	    {"panel-awaited", awaited}, {"panel-downloads", downloaded}, {"panel-another-session", anotherSession}, {"panel-failed", failed}, {"panel-menus", menus}, {"panel-keys", keys}, {"panel-folded", folded},
	    {"panel-unset", unset}, {"panel-few", few}, {"panel-narrow", narrow}, {"panel-large", large}, {"panel-longer", longer}, {"panel-wide", wide},
	    {"panel-in-basic", inQtsStyle}, {"panel-in-fusion", inQtsStyle}};
	return all;
}

#include "panels.moc"
