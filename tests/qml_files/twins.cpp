// A device with two files of one name, /cfg/plan.csv and /old/plan.csv: wherever a sentence names one of them it says which. Everything that is said on the way is gathered, in the
// log, the problems, the questions, the rows of Transfers and in every window, and none may say "plan.csv" alone; only what is seen of a tab and of a row of the list may, which have the
// folder beside them. TELEMETRY_SAID=1 prints them all. MIT.
#include "Program.hpp"
#include "Shown.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <Telemetry/UX/DeviceFileTransfers.hpp>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>

namespace ux = telemetry::ux;
using namespace files;
using Transfers = ux::DeviceFileTransfers;

namespace {
struct Heard {
	QSet<QString> all;
	// What it was said of, for whoever reads a failure.
	QStringList alone;
	void add(const QString& text, const char* where)
	{
		if (!text.contains(QStringLiteral("plan.csv")) || all.contains(text))
			return;
		all.insert(text);
		// Its path on the device, or its place on this computer; or as a tab says it.
		static const QRegularExpression bare(QStringLiteral("(?<!cfg/)(?<!old/)(?<!cfg\\\\)(?<!old\\\\)plan\\.csv(?!, in (cfg|old)\\b)"));
		if (text.contains(bare))
			alone << QLatin1String(where) + QStringLiteral(": ") + text;
	}
	void of(ux::TelemetrySession& session)
	{
		auto& files = *session.files();
		for (const auto& line : lines(session.log()))
			add(line, "log");
		for (const auto& line : session.log()->problems()->text().split(QLatin1Char('\n')))
			add(line, "problem");
		add(files.problem(), "files.problem");
		add(files.question().value(QStringLiteral("name")).toString(), "question");
		add(files.question().value(QStringLiteral("unsure")).toString(), "question");
		auto* rows = files.transfers();
		add(rows->summary(), "summary");
		for (int row = 0; row < rows->rowCount(); ++row)
			for (const int role : {int(Transfers::NameRole), int(Transfers::ResultRole), int(Transfers::WaitingForRole)})
				add(rows->data(rows->index(row), role).toString(), "a row of Transfers");
		auto* tabs = files.opened();
		for (const auto& name : tabs->modifiedNames())
			add(name, "modifiedNames()");
		for (int row = 0; row < tabs->rowCount(); ++row) {
			auto* content = qobject_cast<ux::FileContent*>(tabs->data(tabs->index(row), ux::OpenFiles::ContentRole).value<QObject*>());
			for (const auto& text : {content->problem(), content->readOnlyReason(), content->history()->undoText(), content->history()->redoText(), content->history()->blockedReason(), content->history()->irreversibleNote()})
				add(text, "an open file");
			add(files.troubleOf(content->localFile()).value(QStringLiteral("words")).toString(), "troubleOf()");
		}
	}
	bool good(int least)
	{
		for (const auto& each : std::as_const(alone))
			std::printf("  which one? %s\n", qPrintable(each));
		if (qEnvironmentVariableIsSet("TELEMETRY_SAID"))
			for (const auto& each : std::as_const(all))
				std::printf("  | %s\n", qPrintable(each));
		std::printf("  %d sentences name one of the two\n", int(all.size()));
		return alone.isEmpty() && all.size() >= least;
	}
};

// Everything that a program of one's own is told, over everything that becomes of both.
void twins()
{
	Writer p(Who::TwoPlans);
	Heard heard;
	const auto hears = [&] { heard.of(p.session); };
	QObject::connect(&p.files, &Files::refused, &p.files, [&](const QString& why, const QString&) { heard.add(why, "refused()"); });
	QObject::connect(&p.files, &Files::finished, &p.files, [&](const QString&, const QString& why) { heard.add(why, "finished()"); });
	QObject::connect(p.files.transfers(), &Transfers::summaryChanged, &p.files, hears);
	QObject::connect(p.files.transfers(), &Transfers::dataChanged, &p.files, hears);
	const QStringList both{plan, otherPlan};
	CHECK(p.joins());
	// Not begun, for one reason and another.
	for (const auto& path : both) {
		CHECK(!p.files.write(path));
		hears();
		CHECK(!p.files.downloadInto({path}, QStringLiteral("here")));
		hears();
		p.session.setAllowChanges(false);
		(void)p.files.write(path);
		hears();
		p.session.setAllowChanges(true);
	}
	// What the device cannot read: two problems, and nobody takes one for the other.
	for (const auto& path : both) {
		p.address.breaks(path);
		CHECK(p.files.download(path, p.bench(path)) && p.idle() && p.files.open(path) && p.idle());
		hears();
	}
	p.address.breaks({});
	const auto told = p.troubles();
	CHECK(told.size() == 4 && QSet<QString>(told.begin(), told.end()).size() == 2);
	// Tried again over another connection, which is none for it.
	CHECK(p.closes() && p.joins());
	for (const auto& key : p.keys()) {
		p.problems()->fix(key);
		hears();
	}
	p.files.transfers()->clearFinished();
	CHECK(await([&] { return p.troubles().isEmpty(); }));
	for (const auto& path : both)
		CHECK(p.files.open(path) && p.idle());
	// Changed here, and the device's wanted; kept beside; taken back from what is kept.
	for (const auto& path : both) {
		(void)p.edits(path, '#');
		CHECK(p.files.replaceCopy(path) && await([&] { return p.fact("what") == QStringLiteral("copy"); }));
		hears();
		CHECK(p.answer(Files::Cancel) && p.files.openBeside(path) && p.idle());
		hears();
	}
	// Written, with all that goes wrong: of both before any is settled, and each of them well after that.
	char next = 'A';
	for (const auto wrong : {Wrong::LosesLater, Wrong::LosesReadBack, Wrong::Ignores, Wrong::Full, Wrong::RefusesFirst, Wrong::RefusesLater, Wrong::Nothing}) {
		for (const auto& path : both) {
			CHECK(p.joins());
			(void)p.edits(path, next++);
			p.address.goesWrong(wrong);
			CHECK(p.files.write(path) && await([&] { return p.fact("what") == QStringLiteral("write"); }));
			hears();
			CHECK(p.answer(Files::Write) && p.idle());
			QTest::qWait(30);
			hears();
			// What is asked at once after it.
			if (!p.files.question().isEmpty())
				CHECK(p.answer(Files::Cancel));
		}
		const auto troubles = p.troubles();
		if (troubles.size() != (wrong == Wrong::Nothing ? 0 : 2))
			std::printf("  %d: %s\n", int(wrong), qPrintable(troubles.join(QStringLiteral(" | "))));
		CHECK(wrong == Wrong::Nothing ? troubles.isEmpty() : troubles.size() == 2 && troubles[0].contains(both[0]) != troubles[1].contains(both[0]) && troubles[0].contains(both[1]) != troubles[1].contains(both[1]));
		CHECK(p.joins());
		for (const auto& path : both) {
			const auto id = [&] { return p.files.troubleOf(p.copy(path)).value(QStringLiteral("id")).toString(); };
			if (wrong == Wrong::Nothing)
				continue;
			// Looked at again, where there is something to see.
			(void)await([&] { return p.files.transfers()->activeCount() == 0 && !p.files.troubleOf(p.copy(path)).value(QStringLiteral("checking")).toBool(); });
			(void)p.files.goOn(id(), QStringLiteral("check"));
			QTest::qWait(60);
			hears();
			if (id().isEmpty())
				continue;
			CHECK(await([&] { return p.files.goOn(id(), QStringLiteral("write")); }) && await([&] { return p.fact("what") == QStringLiteral("write"); }));
			hears();
			CHECK(p.answer(Files::Write) && p.idle());
			hears();
		}
		CHECK(await([&] { return p.troubles().isEmpty(); }));
	}
	// What is kept of before is taken back, and Undo names it; not where there is no copy.
	for (const auto& path : both) {
		const auto kept = p.files.versionsOf(p.copy(path));
		CHECK(!kept.isEmpty() && p.files.takeBack(kept.last().toMap().value(QStringLiteral("file")).toString()));
		hears();
		CHECK(!p.files.takeBack(p.copy(path)));
		hears();
	}
	// Edited, and written here by another program meanwhile.
	for (const auto& path : both) {
		auto* content = p.files.opened()->contentFor(p.copy(path));
		content->setEditing(true);
		CHECK(content->overwrite(3, "*"));
		hears();
		auto other = files::read(p.copy(path));
		other[7] = '!';
		CHECK(files::write(p.copy(path), other));
		heard.add(content->save(), "save()");
		(void)p.files.write(path);
		if (!p.files.question().isEmpty())
			(void)p.answer(Files::Write);
		hears();
	}
	// Another device is there, with one plan alone: what is said of these two stays as it was.
	p.address.goesWrong(Wrong::LosesLater);
	auto* one = p.files.opened()->contentFor(p.copy(plan));
	CHECK(one->saveOver().isEmpty() && p.files.write(plan) && await([&] { return p.fact("what") == QStringLiteral("write"); }) && p.answer(Files::Write) && p.idle());
	const auto copy = p.copy(plan), words = p.troubles().value(0);
	CHECK(words.contains(plan) && p.turns(Who::Store));
	QTest::qWait(50);
	CHECK(p.troubles().size() == 1 && p.troubles()[0].contains(plan) && !p.files.goOn(p.files.troubleOf(copy).value(QStringLiteral("id")).toString(), QStringLiteral("check")));
	hears();
	// That one's has its name for itself, and is called by it.
	CHECK(p.files.called(otherPlan) != QStringLiteral("plan.csv") && p.files.called(note) == QStringLiteral("note.txt"));
	CHECK(heard.good(60));
	// One that had its name for itself when it was written, and has a second one beside it when the device is back: from then on it says which.
	Writer q;
	CHECK(q.joins());
	(void)q.edits(plan, '#');
	q.address.goesWrong(Wrong::LosesLater);
	CHECK(q.files.write(plan) && q.asksToWrite() && q.answer(Files::Write) && q.idle() && q.troubles().value(0).startsWith(QStringLiteral("plan.csv: ")));
	q.address.named(Who::TwoPlans, "Store", "S-0001");
	q.address.turn(Who::TwoPlans);
	CHECK(q.closes() && q.joins() && sees(q.files, q.copy(plan), [&] { return q.troubles().value(0).contains(QStringLiteral("is as it was before")); }));
	std::printf("  %s\n", qPrintable(q.troubles().value(0)));
	CHECK(q.troubles().size() == 1 && q.troubles()[0].startsWith(plan) && q.files.transfers()->index(q.files.transfers()->rowCount() - 1).data(Transfers::NameRole) == plan);
}

// And everything that a person sees: the texts, what a screen reader says of each, and the titles.
void panelTwins()
{
	Shown shown(QStringLiteral("    ColumnLayout { anchors.fill: parent; spacing: 0; RowLayout { spacing: 0; TelemetryFilesPanel { files: dev.files } TelemetryFilesTabs { files: dev.files } }\n"
	                           "      DeviceTransfersPanel { transfers: dev.files.transfers; openingsShown: true; Layout.fillWidth: true; Layout.preferredHeight: 200 } }\n"
	                           "    Connections { target: dev.files; function onRefused(why) { root.told = root.told.concat([why]) } }"),
	            {.width = 1300, .height = 900, .who = Who::TwoPlans, .more = QStringLiteral("allowChanges: true;")});
	Heard heard;
	const auto copy = [&](const QString& path) { return shown.dir.filePath(QStringLiteral("devices/") + folderOf(Who::TwoPlans) + path); };
	const std::function<void(QQuickItem*)> read = [&](QQuickItem* item) {
		if (!item->isVisible() || item->objectName() == QStringLiteral("deviceFileRow"))
			return;
		// What is seen of a tab has the folder beside it. Of one tab alone nobody needs that.
		const auto* tab = item;
		while (tab && tab->objectName() != QStringLiteral("fileTab"))
			tab = tab->parentItem();
		if (tab && shown.tabs().size() < 2)
			return;
		if (tab)
			CHECK(!tab->property("suffix").toString().isEmpty());
		// The file itself, and the place over it.
		if (item->objectName() == QStringLiteral("fileViewerText") || item->objectName() == QStringLiteral("fileViewerTable"))
			return;
		for (const auto* spoken : item->children())
			if (spoken->inherits("QQuickAccessibleAttached"))
				for (const auto* name : {"name", "description"})
					heard.add(spoken->property(name).toString(), qPrintable(QStringLiteral("spoken, ") + item->objectName()));
		for (const auto* name : {"text", "title"})
			if (const auto text = item->property(name); text.typeId() == QMetaType::QString && !tab)
				heard.add(text.toString(), qPrintable(QStringLiteral("seen, ") + item->objectName()));
		for (auto* each : item->childItems())
			read(each);
	};
	const auto hears = [&] {
		checks::calm(shown.window);
		heard.of(*shown.session);
		read(shown.window->contentItem());
		for (auto* each : shown.root->findChildren<QObject*>())
			if (const auto title = each->property("title"); title.typeId() == QMetaType::QString && (each->property("visible").toBool() || each->property("opened").toBool()))
				heard.add(title.toString(), qPrintable(QStringLiteral("a title, ") + each->objectName()));
		for (const auto* menu : {"fileViewerMenu", "fileTabMenu", "deviceFileMenu"})
			if (shown.menu(menu))
				for (const auto& each : shown.menuItems(menu))
					heard.add(each, menu);
		for (const auto& each : shown.root->property("told").toStringList())
			heard.add(each, "refused()");
	};
	const auto unsaved = [&]() -> QObject* {
		for (auto* each : shown.root->findChildren<QObject*>())
			if (each->inherits("QQuickDialog") && each->property("opened").toBool() && QString::fromLatin1(each->metaObject()->className()).contains(QStringLiteral("UnsavedChangesDialog")))
				return each;
		return nullptr;
	};
	const QStringList both{plan, otherPlan};
	const auto asks = [&](const char* button) { return await([&] { return shown.item(button) != nullptr; }); };
	CHECK(await([&] { return shown.files->list()->fileCount() > 0 && !shown.files->list()->loading(); }));
	checks::calm(shown.window);
	// Chosen in the list, and downloaded: the tool, the line under the list, the desktop's window; and the connection gone under that.
	for (const auto& path : both) {
		shown.press(shown.listed(path));
		hears();
		CHECK(shown.text("filesDownload").contains(path));
		shown.click("filesDownload");
		hears();
		CHECK(shown.root->findChild<QObject*>(QStringLiteral("filesSaveOne"))->property("title").toString().contains(path));
		shown.chooses("filesSaveOne", "selectedFile", shown.dir.filePath(QStringLiteral("bench") + path));
		CHECK(shown.idle());
		hears();
		shown.click("filesDownload");
		shown.session->close();
		CHECK(await([&] { return !shown.session->connected(); }));
		shown.chooses("filesSaveOne", "selectedFile", shown.dir.filePath(QStringLiteral("late") + path));
		hears();
		shown.connects();
	}
	for (const auto& path : both) {
		shown.open(path);
		hears();
	}
	CHECK(shown.tabNames() == QStringList({QStringLiteral("plan.csv cfg"), QStringLiteral("plan.csv old")}));
	// The device's for a changed copy; then it goes to the device, is cut, and is asked about again.
	for (const auto& path : both) {
		CHECK(shown.files->open(path) && shown.idle());
		auto bytes = files::read(copy(path));
		bytes[5] = '#';
		CHECK(files::write(copy(path), bytes));
		ux::DeviceBytes::changed();
		shown.files->opened()->contentFor(copy(path))->reload();
		hears();
		CHECK(shown.files->replaceCopy(path) && asks("filesQuestionReplace"));
		hears();
		shown.size(320, 700);
		shown.picture(QStringLiteral("twins-copy-") + path.mid(1, 3));
		shown.size(1300, 900);
		shown.click("filesQuestionCancel");
		shown.address.goesWrong(Wrong::LosesLater);
		CHECK(shown.files->write(path) && asks("filesQuestionWrite"));
		hears();
		shown.address.slow(40);
		shown.click("filesQuestionWrite");
		hears();
		shown.address.slow(0);
		CHECK(shown.idle() && await([&] { return !shown.files->troubleOf(copy(path)).isEmpty(); }));
		hears();
		shown.connects();
		(void)await([&] { return shown.files->troubleOf(copy(path)).value(QStringLiteral("words")).toString().contains(QStringLiteral("is part old")); }, 3000);
		hears();
		shown.picture(QStringLiteral("twins-") + path.mid(1, 3));
		shown.size(320, 700);
		shown.picture(QStringLiteral("twins-narrow-") + path.mid(1, 3));
		shown.size(1300, 900);
		CHECK(shown.files->goOn(shown.files->troubleOf(copy(path)).value(QStringLiteral("id")).toString(), QStringLiteral("write")) && asks("filesQuestionWrite"));
		hears();
		shown.size(320, 700);
		shown.picture(QStringLiteral("twins-write-") + path.mid(1, 3));
		shown.size(1300, 900);
		shown.click("filesQuestionWrite");
		CHECK(shown.idle() && await([&] { return shown.files->troubleOf(copy(path)).isEmpty(); }));
		hears();
	}
	// What is kept of each; and edits that a closed tab, or the window, would lose.
	for (const auto& path : both) {
		CHECK(shown.files->open(path) && shown.idle());
		checks::calm(shown.window);
		CHECK(shown.fileShown() && shown.fileShown()->devicePath() == path);
		QMetaObject::invokeMethod(shown.viewer(), "earlierRequested");
		CHECK(await([&] { return shown.item("filesEarlierList") != nullptr; }));
		hears();
		shown.key(Qt::Key_Escape);
		shown.fileShown()->setEditing(true);
		hears();
		CHECK(shown.fileShown()->overwrite(3, "*"));
		hears();
		QMetaObject::invokeMethod(shown.viewer()->findChild<QObject*>(QStringLiteral("fileViewerMenu")), "open");
		hears();
		shown.key(Qt::Key_Escape);
		QMetaObject::invokeMethod(shown.tabs()[both.indexOf(path)], "closeAsked");
		CHECK(await([&] { return unsaved() != nullptr; }, 3000));
		hears();
		QMetaObject::invokeMethod(unsaved(), "reject");
		CHECK(await([&] { return unsaved() == nullptr; }, 3000));
	}
	CHECK(!shown.window->close());
	CHECK(await([&] { return unsaved() != nullptr; }, 3000));
	hears();
	QMetaObject::invokeMethod(unsaved(), "reject");
	CHECK(await([&] { return unsaved() == nullptr; }, 3000));
	// It closes in the middle of a write.
	for (const auto& path : both)
		CHECK(shown.files->opened()->contentFor(copy(path))->save().isEmpty());
	shown.address.slow(60);
	CHECK(shown.files->write(otherPlan) && asks("filesQuestionWrite"));
	shown.click("filesQuestionWrite");
	CHECK(await([&] { return !shown.files->writing().isEmpty(); }) && !shown.window->close() && await([&] { return shown.item("filesCutNow") != nullptr; }, 3000));
	hears();
	shown.click("filesCutCancel");
	shown.address.slow(0);
	CHECK(shown.idle());
	hears();
	// Before it has said who it is.
	shown.session->close();
	CHECK(await([&] { return !shown.session->connected(); }));
	shown.address.slow(60);
	CHECK(shown.session->open() && await([&] { return shown.session->connected(); }) && shown.files->open(otherPlan));
	hears();
	shown.address.slow(0);
	CHECK(shown.idle() && heard.good(80) && shown.quiet());
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::twinScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"twins", twins}, {"panel-twins", panelTwins}};
	return all;
}
