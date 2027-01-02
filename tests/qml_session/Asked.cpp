// What the device wants a person asked about (ask() in its firmware) is asked about before a panel sends it, in one
// question with "it may have run already" where both are so. Cancel has the keys, and nothing is sent without Run. What a
// program sends itself is sent. MIT.
#include "KeptBench.hpp"
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtQml/QQmlComponent>
#include <QtTest/QSignalSpy>

namespace {
const auto detailsAsks = "detailsRepeatDialog";

void shot(Bench& bench, const char* name)
{
	if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty()) {
		const auto scale = bench.window->devicePixelRatio();
		CHECK(bench.window->grabWindow().save(QStringLiteral("%1/%2-%3.png").arg(shots, QLatin1String(name)).arg(qRound(scale * 100))));
	}
}
void press(Bench& bench, Qt::Key key, Qt::KeyboardModifiers with = Qt::NoModifier)
{
	QTest::keyClick(bench.window, key, with);
	calm(bench.window);
}

// A Command: whose it is, what the device says, and nothing sent until Run is pressed; each time anew. Its name is its
// firmware's, the same on every board of it, so its sign stands beside it: the wrong one of two is a slip, too.
void aCommand()
{
	Bench bench;
	bench.pick("pump/Reset");
	{
		Question asked{bench, bench.details, "executeButton", detailsAsks};
		CHECK(asked.title() == QStringLiteral("Run Reset on Bench KEPT-0001?") && asked.sentence() == QStringLiteral("All settings go back to the factory's.") && asked.words().isEmpty());
		// The easy key is no.
		CHECK(asked.keys() == QStringLiteral("Cancel") && bench.window->activeFocusItem()->property("visualFocus").toBool() && resets == 0);
		shot(bench, "asked-command");
		read();
		press(bench, Qt::Key_Space);
		CHECK(!asked.open());
	}
	for (const auto key : {Qt::Key_Escape, Qt::Key_Return}) {
		Question asked{bench, bench.details, "executeButton", detailsAsks};
		CHECK(asked.open());
		read();
		press(bench, key);
		CHECK(await([&] { return !asked.open(); }));
	}
	bench.settle();
	CHECK(resets == 0);
	for (unsigned sent = 1; sent < 3; ++sent) {
		Question asked{bench, bench.details, "executeButton", detailsAsks};
		CHECK(asked.open() && resets == sent - 1);
		asked.answer("Run");
		CHECK(resets == sent);
	}
	// One that does not ask goes at once.
	bench.pick("control/Start");
	CHECK(!Question(bench, bench.details, "executeButton", detailsAsks).open());
	bench.settle();
	CHECK(starts == 1);
}

// By the keys it is the same question.
void byKeys()
{
	Bench bench;
	bench.pick("pump/Reset");
	auto* dialog = bench.details->findChild<QObject*>(QLatin1String(detailsAsks));
	auto* button = visual(bench.details, "executeButton");
	CHECK(dialog && button);
	button->forceActiveFocus(Qt::TabFocusReason);
	press(bench, Qt::Key_Return, Qt::ControlModifier);
	CHECK(dialog->property("visible").toBool() && resets == 0);
	read();
	// To Run with the keys alone.
	press(bench, Qt::Key_Backtab, Qt::ShiftModifier);
	CHECK(bench.window->activeFocusItem() && bench.window->activeFocusItem()->property("text") == QStringLiteral("Run"));
	press(bench, Qt::Key_Return);
	CHECK(await([&] { return resets == 1; }));
	bench.settle();
	// Held down, the keys that asked are no answer, however long; nor does letting go of them answer. So for Run, where a
	// person went to it meanwhile.
	for (const auto& [key, with, text] : {std::tuple{Qt::Key_Return, Qt::KeyboardModifiers(Qt::ControlModifier), "\r"}, std::tuple{Qt::Key_Space, Qt::KeyboardModifiers(), " "}}) {
		button->forceActiveFocus(Qt::TabFocusReason);
		press(bench, key, with);
		read();
		for (int again = 0; again < 6; ++again) {
			if (again == 3)
				press(bench, Qt::Key_Backtab, Qt::ShiftModifier);
			for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
				QKeyEvent held(type, key, with, QString::fromLatin1(text), true);
				QCoreApplication::sendEvent(bench.window, &held);
			}
		}
		QKeyEvent let(QEvent::KeyRelease, key, with, QString::fromLatin1(text));
		QCoreApplication::sendEvent(bench.window, &let);
		calm(bench.window);
		CHECK(dialog->property("visible").toBool() && resets == 1);
		press(bench, Qt::Key_Escape);
		CHECK(await([&] { return !dialog->property("visible").toBool(); }) && resets == 1);
	}
	button->forceActiveFocus(Qt::TabFocusReason);
	press(bench, Qt::Key_Return, Qt::ControlModifier);
	read();
	press(bench, Qt::Key_Return);
	CHECK(await([&] { return !dialog->property("visible").toBool(); }) && resets == 1);
}

// Without a sentence of the device's it is asked all the same; of two that are called the same the path is said;
// a sentence does not turn what stands around it; a Service is asked about like a Command.
void whatItSays()
{
	Bench bench;
	const struct {
		const char *path, *button, *title, *sentence;
		const unsigned& count;
	} all[]{{"pump/Trip", "executeButton", "Run pump/Trip on Bench KEPT-0001?", "The device wants this confirmed first.", trips},
	        {"fan/Trip", "executeButton", "Run fan/Trip on Bench KEPT-0001?", "The fan stops.", trips},
	        {"pump/SelfTest", "callServiceButton", "Run SelfTest on Bench KEPT-0001?", "Ten seconds without readings.", tests}};
	for (const auto& [path, button, title, sentence, count] : all) {
		bench.pick(path);
		const auto before = count;
		Question asked{bench, bench.details, button, detailsAsks};
		std::printf("  %s %s\n", qPrintable(asked.title()), qPrintable(asked.sentence()));
		CHECK(asked.title() == QLatin1String(title) && asked.sentence() == QLatin1String(sentence) && count == before);
		asked.answer("Run");
		CHECK(count == before + 1);
	}
}

// Lost on the way, it is asked about once: with both reasons.
void bothReasons()
{
	Bench bench;
	bench.pick("pump/Reset");
	onCall = bench.cutter();
	{
		Question asked{bench, bench.details, "executeButton", detailsAsks};
		auto* box = asked.dialog->property("footer").value<QQuickItem*>();
		CHECK(box && QMetaObject::invokeMethod(asked.dialog, "accept"));
	}
	bench.gone();
	onCall = {};
	CHECK(resets == 1);
	bench.open(bench.address);
	bench.provider->setAllowMutations(true);
	bench.pick("pump/Reset");
	calm(bench.window);
	Question asked{bench, bench.details, "executeButton", detailsAsks};
	CHECK(asked.title() == QStringLiteral("Run Reset on Bench KEPT-0001?") && asked.sentence() == QStringLiteral("All settings go back to the factory's.") &&
	      asked.words() == QStringLiteral("pump/Reset was sent to Bench (127.0.0.1:%1) at HH:MM and had no reply: it may have run already.").arg(bench.address));
	// The device's own sentence first.
	auto* words = asked.dialog->property("contentItem").value<QQuickItem*>();
	auto *first = visual(words, "detailsRepeatWordsSentence"), *second = visual(words, "detailsRepeatWords");
	CHECK(first && second && first->mapToScene(QPointF(0, first->height())).y() <= second->mapToScene(QPointF{}).y());
	shot(bench, "asked-both");
	asked.answer("Run");
	CHECK(resets == 2);
	// Answered: one reason is left.
	Question again{bench, bench.details, "executeButton", detailsAsks};
	CHECK(again.open() && again.words().isEmpty());
	again.answer("Cancel");
}

// The device by what a person calls it, now.
void calledNow()
{
	QTemporaryDir folder;
	auto& names = ux::DeviceNames::instance();
	const auto was = names.file();
	names.setFile(folder.filePath(QStringLiteral("names.json")));
	const auto back = qScopeGuard([&] { names.setFile(was); });
	Bench bench;
	bench.pick("pump/Reset");
	CHECK(names.setName(QStringLiteral("KEPT-0001"), QStringLiteral("Pump 3")).isEmpty());
	Question asked{bench, bench.details, "executeButton", detailsAsks};
	std::printf("  %s\n", qPrintable(asked.title()));
	CHECK(asked.title() == QStringLiteral("Run Reset on Pump 3?"));
	shot(bench, "asked-pump-3");
	asked.answer("Cancel");
	// The longest name there is, in a narrow window: whole, in lines.
	const auto longest = QStringLiteral("Pump three, third hall, the back wall beside the second doorway.");
	CHECK(longest.size() == 64 && names.setName(QStringLiteral("KEPT-0001"), longest).isEmpty());
	bench.window->resize(320, 500);
	bench.pick("pump/Trip");
	calm(bench.window);
	Question wide{bench, bench.details, "executeButton", detailsAsks};
	auto* title = wide.dialog->property("header").value<QQuickItem*>();
	CHECK(title && title->property("text") == QStringLiteral("Run pump/Trip on %1?").arg(longest) && !title->property("truncated").toBool() && title->property("lineCount").toInt() > 1);
	CHECK(title->property("contentWidth").toDouble() <= title->width());
	shot(bench, "asked-long");
	wide.answer("Cancel");
	// One that has no name and does not say which one it is.
	Device<model> nameless(nullptr);
	bench.go(nameless.listener.port());
	bench.provider->setAllowMutations(true);
	bench.pick("pump/Reset");
	calm(bench.window);
	Question of{bench, bench.details, "executeButton", detailsAsks};
	CHECK(of.title() == QStringLiteral("Run Reset?"));
	of.answer("Cancel");
	CHECK(resets == 0);
}

QString line(Bench& bench, QQuickItem* panel)
{
	return panel == bench.batch ? visual(bench.batch, "batchOutcomeLabel")->property("text").toString() : bench.status();
}
// It has gone by itself, nothing was sent, and the panel says why.
bool notRun(const Question& asked, QQuickItem* panel, const char* why)
{
	// The Batch says what it is after that.
	const auto all = panel == asked.bench.batch ? QByteArray(why) + " *" : QByteArray(why);
	return await([&] { return !asked.open(); }) && (calm(asked.bench.window), says(line(asked.bench, panel), all.constData())) && resets == 0 && trips == 0;
}

// The question is of what was picked and of the device that was there: it goes with either, and the line says why until
// there is something newer to say.
void goesWithIt()
{
	Bench bench;
	bench.pick("pump/Reset");
	{
		Question asked{bench, bench.details, "executeButton", detailsAsks};
		CHECK(asked.open());
		bench.pick("pump/Trip");
		CHECK(notRun(asked, bench.details, "Not run: another one was picked while it was asked about."));
	}
	bench.pick("fan/Trip");
	CHECK(bench.status() == QStringLiteral("Not executed yet"));
	bench.pick("pump/Reset");
	{
		Question asked{bench, bench.details, "executeButton", detailsAsks};
		CHECK(asked.open());
		bench.cut();
		CHECK(notRun(asked, bench.details, "Not run: the connection was lost while it was asked about."));
	}
}

// In the smallest window the words are scrolled and both buttons are there.
void lowWindow()
{
	Bench bench;
	bench.pick("pump/Reset");
	onCall = bench.cutter();
	CHECK(bench.provider->executeCommand());
	bench.gone();
	onCall = {};
	bench.open(bench.address);
	bench.provider->setAllowMutations(true);
	bench.pick("pump/Reset");
	auto* dialog = bench.details->findChild<QObject*>(QLatin1String(detailsAsks));
	CHECK(dialog);
	bench.window->resize(300, 130);
	calm(bench.window);
	QMetaObject::invokeMethod(dialog, "ask", Q_ARG(QVariant, bench.provider->callQuestion()), Q_ARG(QVariant, QString{}));
	calm(bench.window);
	CHECK(dialog->property("visible").toBool());
	auto* footer = dialog->property("footer").value<QQuickItem*>();
	const auto bottom = footer->mapToScene(QPointF(0, footer->height())).y();
	std::printf("  the buttons end at %g of %d, the words have %g of %g\n", bottom, bench.window->height(), dialog->property("contentItem").value<QQuickItem*>()->height(),
	            dialog->property("contentItem").value<QQuickItem*>()->property("contentHeight").toDouble());
	CHECK(bottom <= bench.window->height() && footer->mapToScene(QPointF{}).y() >= 0 && dialog->property("contentItem").value<QQuickItem*>()->property("interactive").toBool());
	shot(bench, "asked-low");
	CHECK(QMetaObject::invokeMethod(dialog, "reject"));
}

const auto batchAsks = "batchRepeatDialog";
void fill(Bench& bench, const QStringList& lines)
{
	CHECK(await([&] { return bench.provider->batchSupported(); }));
	bench.provider->setAllowMutations(true);
	CHECK(bench.provider->batchCount() == 0 || bench.provider->clearBatch());
	CHECK(bench.provider->addBatchPaths(lines).value(QStringLiteral("refused")).toList().isEmpty() && bench.provider->batchCount() == lines.size());
	calm(bench.window);
}
QString path(const char* text) { return QLatin1String(text); }

// A Batch is asked about once, before it starts: each Command of it that asks, by its path, with what the device says.
void aBatch()
{
	Bench bench;
	auto* dialog = bench.batch->findChild<QObject*>(QLatin1String(batchAsks));
	CHECK(dialog);
	fill(bench, {path("control/Setpoint"), path("pump/Reset"), path("control/Start rate=5 times=1"), path("pump/Trip"), path("pump/Reset")});
	{
		Question asked{bench, bench.batch, "executeBatchButton", batchAsks};
		std::printf("  %s\n  %s\n", qPrintable(asked.title()), qPrintable(asked.sentence().replace(QLatin1Char('\n'), QStringLiteral(" / "))));
		CHECK(asked.title() == QStringLiteral("Run the Batch on Bench KEPT-0001?") && asked.words().isEmpty() && asked.keys() == QStringLiteral("Cancel"));
		CHECK(asked.sentence() == QStringLiteral("The device wants these confirmed first:\npump/Reset: All settings go back to the factory's.\npump/Trip"));
		shot(bench, "asked-batch");
		asked.answer("Cancel");
		CHECK(resets == 0 && starts == 0 && trips == 0);
	}
	{
		Question asked{bench, bench.batch, "executeBatchButton", batchAsks};
		asked.answer("Run");
		CHECK(resets == 2 && starts == 1 && trips == 1 && !asked.open());
	}
	// One that asks is said by itself, with its sentence or without.
	fill(bench, {path("control/Setpoint"), path("pump/Reset")});
	{
		Question asked{bench, bench.batch, "executeBatchButton", batchAsks};
		CHECK(asked.sentence() == QStringLiteral("pump/Reset: All settings go back to the factory's."));
		asked.answer("Cancel");
	}
	fill(bench, {path("pump/Trip"), path("control/Setpoint")});
	{
		Question asked{bench, bench.batch, "executeBatchButton", batchAsks};
		CHECK(asked.sentence() == QStringLiteral("pump/Trip: the device wants this confirmed first."));
		asked.answer("Cancel");
	}
	// None in it: it goes at once.
	fill(bench, {path("control/Setpoint"), path("control/Start rate=5 times=1")});
	CHECK(!Question(bench, bench.batch, "executeBatchButton", batchAsks).open());
	bench.settle();
	CHECK(starts == 2);
}

// The first five by name; and in as many transfers as it takes there is one question, and none in the middle.
void manyInABatch()
{
	Bench bench;
	auto* dialog = bench.batch->findChild<QObject*>(QLatin1String(batchAsks));
	CHECK(dialog);
	QStringList lines;
	for (const char* name : {"pump/Reset", "pump/Trip", "fan/Trip", "valve/North", "valve/East", "valve/South", "valve/West"})
		lines << path(name);
	while (lines.size() < 70)
		lines << path("valve/Main");
	fill(bench, lines);
	QSignalSpy asks(dialog, SIGNAL(opened()));
	Question asked{bench, bench.batch, "executeBatchButton", batchAsks};
	const auto said = asked.sentence().split(QLatin1Char('\n'));
	CHECK(said == QStringList({path("The device wants these confirmed first:"), path("pump/Reset: All settings go back to the factory's."), path("pump/Trip"), path("fan/Trip: The fan stops."),
	                           path("valve/North: It closes."), path("valve/East"), path("and 3 more")}));
	shot(bench, "asked-batch-many");
	asked.answer("Run");
	CHECK(await([&] { return resets == 1 && trips == 69; }) && !asked.open() && asks.count() == 1);
}

// From an item on: only what goes is asked about; and with what was lost of it, in one question.
void fromAnItem()
{
	Bench bench;
	fill(bench, {path("pump/Reset"), path("pump/Trip"), path("control/Setpoint"), path("control/Start rate=5 times=1")});
	auto* dialog = bench.batch->findChild<QObject*>(QLatin1String(batchAsks));
	const auto from = [&](int row) {
		CHECK(QMetaObject::invokeMethod(bench.batch, "executeFromAfterAsking", Q_ARG(QVariant, row)));
		calm(bench.window);
	};
	CHECK(dialog);
	from(1);
	CHECK(dialog->property("visible").toBool() && dialog->property("title") == QStringLiteral("Run the Batch from item 2 on Bench KEPT-0001?") &&
	      dialog->property("sentence") == QStringLiteral("pump/Trip: the device wants this confirmed first."));
	CHECK(QMetaObject::invokeMethod(dialog, "accept"));
	bench.settle();
	CHECK(resets == 0 && trips == 1 && starts == 1);
	// None of these asks, and the device has said that they ran.
	from(3);
	CHECK(dialog->property("visible").toBool() && dialog->property("sentence").toString().isEmpty() &&
	      dialog->property("reason") == QStringLiteral("Item 4 already ran; executing from item 4 runs it again."));
	CHECK(QMetaObject::invokeMethod(dialog, "reject"));
	// Lost in the middle of it.
	fill(bench, {path("pump/Reset")});
	onCall = bench.cutter();
	CHECK(bench.provider->executeBatch());
	bench.gone();
	onCall = {};
	CHECK(resets == 1);
	bench.open(bench.address);
	fill(bench, {path("pump/Reset"), path("pump/Trip")});
	Question both{bench, bench.batch, "executeBatchButton", batchAsks};
	std::printf("  %s\n", qPrintable(both.words()));
	CHECK(both.sentence().startsWith(QStringLiteral("The device wants these confirmed first:")) &&
	      both.words() == QStringLiteral("pump/Reset was sent to Bench (127.0.0.1:%1) at HH:MM and had no reply: it may have run already.").arg(bench.address));
	shot(bench, "asked-batch-both");
	// The device goes, and the question with it.
	bench.cut();
	CHECK(await([&] { return !both.open(); }) && resets == 1);
}

// A Command or a Service of a program's own, in the bench's window.
struct Own {
	Bench& bench;
	QPointer<QQuickItem> page;
	ux::TelemetryCall* call = nullptr;
	Own(Bench& where, const char* type, const char* path) : bench(where)
	{
		QQmlComponent component(&bench.engine);
		component.setData(QByteArray("import QtQuick\nimport Telemetry\nItem { property alias call: one; ") + type + " { id: one; path: \"" + path + "\" } }", QUrl{});
		page = qobject_cast<QQuickItem*>(component.create());
		CHECK(page);
		page->setParentItem(bench.window->contentItem());
		page->setParent(bench.window->contentItem());
		call = page->property("call").value<ux::TelemetryCall*>();
		CHECK(call);
		call->setSession(bench.session);
		CHECK(await([&] { return call->available(); }));
	}
	// The dialog in the window; null when nobody is asked.
	QObject* dialog() const { return bench.window->contentItem()->findChild<QObject*>(QStringLiteral("callQuestionDialog")); }
	Question asked() const
	{
		auto* box = dialog();
		CHECK(box && box->property("visible").toBool());
		return Question{bench, box};
	}
	// Nobody is asked any more, and nothing is left of it.
	bool gone() const { return await([&] { return !dialog(); }); }
};

// A button of a program's own asks as the panels do, with press(): the same question, in the window where it is, and
// execute() and call() ask nobody.
void ownButton()
{
	Bench bench;
	Own reset(bench, "TelemetryCommand", "pump/Reset");
	QSignalSpy finished(reset.call, &ux::TelemetryCall::finished);
	CHECK(reset.call->askText() == QStringLiteral("All settings go back to the factory's."));
	CHECK(reset.call->press());
	calm(bench.window);
	{
		auto asked = reset.asked();
		CHECK(asked.title() == QStringLiteral("Run Reset on Bench KEPT-0001?") && asked.sentence() == reset.call->askText() && asked.words().isEmpty() && asked.keys() == QStringLiteral("Cancel"));
		shot(bench, "asked-own");
		// One question at a time.
		CHECK(!reset.call->press() && bench.window->contentItem()->findChildren<QObject*>(QStringLiteral("callQuestionDialog")).size() == 1);
		asked.answer("Cancel");
	}
	CHECK(reset.gone() && resets == 0 && finished.isEmpty() && reset.call->outcome() == ux::Outcome::None && !reset.call->busy());
	CHECK(reset.call->press());
	calm(bench.window);
	reset.asked().answer("Run");
	CHECK(await([&] { return finished.size() == 1; }) && resets == 1 && reset.call->outcome() == ux::Outcome::Done && reset.gone());
	CHECK(qobject_cast<ux::TelemetryCommand*>(reset.call)->execute());
	CHECK(!reset.dialog() && await([&] { return finished.size() == 2; }) && resets == 2);

	// A Service, with its answer.
	Own test(bench, "TelemetryService", "pump/SelfTest");
	CHECK(test.call->press() && tests == 0);
	calm(bench.window);
	test.asked().answer("Run");
	CHECK(await([&] { return tests == 1 && !test.call->busy(); }) && test.call->property("response").toMap().value(QStringLiteral("result")).toDouble() == 1);

	// One that does not ask goes at once; and what does not fit is refused, with nobody asked.
	Own start(bench, "TelemetryCommand", "control/Start");
	CHECK(start.call->askText().isEmpty());
	CHECK(start.call->press(QVariantMap{{QStringLiteral("rate"), 2.5}, {QStringLiteral("times"), 1}}) && !start.dialog());
	CHECK(await([&] { return starts == 1 && !start.call->busy(); }) && startedAt == 2.5F);
	CHECK(!reset.call->press(QVariantMap{{QStringLiteral("hard"), true}}) && !reset.dialog());
	CHECK(await([&] { return reset.call->outcome() == ux::Outcome::Refused; }) && !reset.call->outcomeText().isEmpty() && resets == 2);
}

// What may have run already is asked about here, too: with the device's sentence, and alone.
void ownLost()
{
	Bench bench;
	Own reset(bench, "TelemetryCommand", "pump/Reset"), start(bench, "TelemetryCommand", "control/Start");
	const QVariantMap how{{QStringLiteral("rate"), 2.5}, {QStringLiteral("times"), 1}};
	onCall = bench.cutter();
	CHECK(qobject_cast<ux::TelemetryCommand*>(reset.call)->execute());
	bench.gone();
	bench.open(bench.address);
	CHECK(await([&] { return start.call->available(); }) && start.call->press(how));
	bench.gone();
	onCall = {};
	CHECK(resets == 1 && starts == 1 && reset.call->outcome() == ux::Outcome::Unknown);
	bench.open(bench.address);
	CHECK(await([&] { return start.call->available() && reset.call->available(); }));
	CHECK(reset.call->press());
	calm(bench.window);
	{
		auto both = reset.asked();
		CHECK(both.sentence() == reset.call->askText() &&
		      both.words() == QStringLiteral("pump/Reset was sent to Bench (127.0.0.1:%1) at HH:MM and had no reply: it may have run already.").arg(bench.address));
		both.answer("Run");
	}
	CHECK(await([&] { return resets == 2 && !reset.call->busy(); }) && reset.gone());
	CHECK(start.call->press(how));
	calm(bench.window);
	{
		auto one = start.asked();
		CHECK(one.title() == QStringLiteral("Run Start on Bench KEPT-0001?") && one.sentence().isEmpty() && one.words().startsWith(QStringLiteral("control/Start")));
		one.answer("Run");
	}
	CHECK(await([&] { return starts == 2 && !start.call->busy(); }) && start.gone());
	// Both are answered now.
	CHECK(start.call->press(how) && !start.dialog() && await([&] { return starts == 3 && !start.call->busy(); }));
	CHECK(reset.call->press());
	calm(bench.window);
	CHECK(reset.asked().words().isEmpty());
}

// The question goes with what it is about, and nothing is sent: another path, the device gone, changes forbidden, the
// button gone, the device called otherwise. Nobody is asked in a window that nobody sees.
void ownGoesWithIt()
{
	QTemporaryDir folder;
	auto& names = ux::DeviceNames::instance();
	const auto was = names.file();
	names.setFile(folder.filePath(QStringLiteral("names.json")));
	const auto back = qScopeGuard([&] { names.setFile(was); });
	Bench bench;
	Own reset(bench, "TelemetryCommand", "pump/Reset");
	const auto ask = [&] {
		CHECK(await([&] { return reset.call->available(); }) && reset.call->press());
		calm(bench.window);
		return reset.asked();
	};
	// It ended so, and says why.
	const auto refused = [&](const char* why) {
		return reset.gone() && await([&] { return reset.call->outcome() == ux::Outcome::Refused; }) && says(reset.call->outcomeText(), why) && resets == 0;
	};
	ask();
	reset.call->setPath(QStringLiteral("fan/Trip"));
	CHECK(refused("Not run: another one was picked while it was asked about."));
	CHECK(await([&] { return reset.call->askText() == QStringLiteral("The fan stops."); }));
	reset.call->setPath(QStringLiteral("pump/Reset"));
	CHECK(reset.call->outcome() == ux::Outcome::None && reset.call->outcomeText().isEmpty());
	ask();
	bench.session->setAllowChanges(false);
	CHECK(refused("Not run: changes were turned off while it was asked about."));
	bench.session->setAllowChanges(true);
	ask();
	bench.cut();
	CHECK(refused("Not run: the connection was lost while it was asked about."));
	CHECK(reset.call->askText().isEmpty() && !reset.call->press() && !reset.dialog());
	bench.open(bench.address);
	{
		// Another session, and it is another device's.
		Device<model> beside("KEPT-0002");
		ux::TelemetrySession other;
		other.setPort(int(beside.listener.port()));
		other.setAllowChanges(true);
		CHECK(other.open() && await([&] { return other.connected(); }));
		ask();
		reset.call->setSession(&other);
		CHECK(refused("Not run: this is another device now."));
		reset.call->setSession(bench.session);
	}
	{
		auto first = ask();
		CHECK(names.setName(QStringLiteral("KEPT-0001"), QStringLiteral("Pump 3")).isEmpty());
		first.answer("Run");
		CHECK(refused("Not run: the question is another one now."));
		auto second = ask();
		CHECK(second.title() == QStringLiteral("Run Reset on Pump 3?"));
		second.answer("Run");
		CHECK(await([&] { return resets == 1 && !reset.call->busy(); }));
	}
	ask();
	delete reset.page;
	CHECK(reset.gone());
	Own last(bench, "TelemetryCommand", "pump/Reset");
	QGuiApplication::setQuitOnLastWindowClosed(false);
	CHECK(last.call->press());
	calm(bench.window);
	last.asked();
	bench.window->hide();
	CHECK(last.gone() && !last.call->press() && !last.dialog());
	CHECK(await([&] { return last.call->outcome() == ux::Outcome::Refused; }) && last.call->outcomeText().contains(QStringLiteral("no window")) && resets == 1);
}

// ---- What is asked about is what goes, on the device that was named, or nothing ----

// Another window, or the program, changes the Batch meanwhile: it does not go by the answer to the old one. Nor in the
// very moment of the answer.
void changedMeanwhile()
{
	const auto why = "Not run: the Batch changed while it was asked about.";
	Bench bench;
	for (const bool atOnce : {false, true}) {
		fill(bench, {path("pump/Trip")});
		Question asked{bench, bench.batch, "executeBatchButton", batchAsks};
		CHECK(asked.sentence().startsWith(QStringLiteral("pump/Trip")));
		CHECK(bench.provider->addBatchPaths({path("pump/Reset")}).value(QStringLiteral("refused")).toList().isEmpty());
		if (atOnce)
			CHECK(QMetaObject::invokeMethod(asked.dialog, "accept"));
		CHECK(notRun(asked, bench.batch, why));
	}
	// A value of it, which the words do not have.
	fill(bench, {path("pump/Trip"), path("control/Start rate=5 times=1")});
	{
		Question asked{bench, bench.batch, "executeBatchButton", batchAsks};
		CHECK(bench.provider->selectBatch(1));
		auto* values = bench.provider->batchItem()->property("values").value<QAbstractItemModel*>();
		QModelIndex rate;
		CHECK(QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, rate), Q_ARG(QString, path("rate"))));
		CHECK(qobject_cast<ux::EndpointDetails*>(bench.provider->batchItem())->setScalarText(rate, path("7")));
		CHECK(notRun(asked, bench.batch, why) && starts == 0);
	}
	// It says so until the next time.
	{
		Question asked{bench, bench.batch, "executeBatchButton", batchAsks};
		CHECK(asked.open() && !line(bench, bench.batch).startsWith(QStringLiteral("Not run")));
		asked.answer("Run");
		CHECK(trips == 1 && startedAt == 7 && !line(bench, bench.batch).startsWith(QStringLiteral("Not run")));
	}
}

// From an item on it is that item, wherever it stands by now, and all that came after it; or nothing.
void theItemItself()
{
	Bench bench;
	const auto from = [&](int row) {
		CHECK(QMetaObject::invokeMethod(bench.batch, "executeFromAfterAsking", Q_ARG(QVariant, row)));
		calm(bench.window);
		Question asked{bench, bench.batch->findChild<QObject*>(QLatin1String(batchAsks))};
		CHECK(asked.open());
		return asked;
	};
	const auto why = "Not run: the Batch changed while it was asked about.";
	const QStringList lines{path("pump/Trip"), path("control/Setpoint"), path("pump/Reset")};
	fill(bench, lines);
	{
		auto asked = from(2);
		CHECK(asked.sentence().startsWith(QStringLiteral("pump/Reset")) && bench.provider->moveBatchTo(0, 2));
		CHECK(notRun(asked, bench.batch, why));
	}
	fill(bench, lines);
	{
		auto asked = from(2);
		CHECK(bench.provider->removeBatch(2));
		CHECK(notRun(asked, bench.batch, why));
	}
	// What stands before it is nothing to it.
	fill(bench, lines);
	{
		auto asked = from(2);
		CHECK(bench.provider->moveBatchTo(0, 1) && bench.provider->removeBatch(0));
		calm(bench.window);
		CHECK(asked.open());
		asked.answer("Run");
		CHECK(resets == 1 && trips == 0);
	}
	// Nor is a menu left open over a row that is another item's by now.
	CHECK(QMetaObject::invokeMethod(bench.batch, "openRowMenu", Q_ARG(QVariant, 1), Q_ARG(QVariant, QVariant{}), Q_ARG(QVariant, 20), Q_ARG(QVariant, 20)));
	auto* menu = bench.batch->findChild<QObject*>(QStringLiteral("batchRowMenu"));
	CHECK(menu && await([&] { return menu->property("visible").toBool(); }) && bench.provider->moveBatchTo(0, 1));
	CHECK(await([&] { return !menu->property("visible").toBool(); }));
}

// The values of a Command change under the question, which says nothing of them.
void anotherValue()
{
	Bench bench;
	bench.pick("control/Start");
	bench.type("rate", "2.5");
	onCall = bench.cutter();
	CHECK(bench.provider->executeCommand());
	bench.gone();
	onCall = {};
	bench.open(bench.address);
	bench.provider->setAllowMutations(true);
	bench.pick("control/Start");
	CHECK(starts == 1);
	Question asked{bench, bench.details, "executeButton", detailsAsks};
	CHECK(asked.open() && !asked.words().isEmpty());
	bench.type("rate", "50");
	CHECK(QMetaObject::invokeMethod(asked.dialog, "accept"));
	CHECK(notRun(asked, bench.details, "Not run: its values changed while it was asked about.") && starts == 1);
	Question again{bench, bench.details, "executeButton", detailsAsks};
	again.answer("Run");
	CHECK(starts == 2 && startedAt == 50);
}

// The panels show another device of the program's by now, with the same Command picked and the same Batch. Of two
// boards without an ID the words are the same.
void anotherProvider()
{
	for (const bool nameless : {false, true}) {
		Bench bench(nameless ? nullptr : "KEPT-0001");
		Device<model> second(nameless ? nullptr : "KEPT-0002");
		ux::TelemetrySession other;
		other.setPort(int(second.listener.port()));
		other.setAllowChanges(true);
		auto* provider = other.provider();
		const auto there = [&] { return endpoint(provider->endpoints(), path("pump/Reset")); };
		CHECK(other.open() && await([&] { return provider->connected() && there().isValid(); }) && provider->selectEndpoint(there()));
		provider->setAllowMutations(true);
		CHECK(await([&] { return provider->batchSupported(); }) && provider->addBatchPaths({path("pump/Reset")}).value(QStringLiteral("refused")).toList().isEmpty());
		bench.pick("pump/Reset");
		fill(bench, {path("pump/Reset")});
		for (auto* panel : {bench.details, bench.batch}) {
			const bool batch = panel == bench.batch;
			Question asked{bench, panel, batch ? "executeBatchButton" : "executeButton", batch ? batchAsks : detailsAsks};
			CHECK(nameless ? asked.title() == (batch ? QStringLiteral("Run the Batch?") : QStringLiteral("Run Reset?")) : asked.title().endsWith(QStringLiteral("KEPT-0001?")));
			panel->setProperty("provider", QVariant::fromValue(provider));
			CHECK(notRun(asked, panel, "Not run: this is another device now."));
		}
		// A program's own button, whose session is another one by now.
		Own own(bench, "TelemetryCommand", "pump/Reset");
		CHECK(own.call->press());
		calm(bench.window);
		own.asked();
		own.call->setSession(&other);
		CHECK(own.gone() && await([&] { return own.call->outcome() == ux::Outcome::Refused; }) && says(own.call->outcomeText(), "Not run: this is another device now.") && resets == 0);
	}
}

// The cable goes to another board of one kind while it is asked, or the same one comes back with another firmware.
void anotherBoard()
{
	const auto why = "Not run: the connection was lost while it was asked about.";
	const auto swap = [&](Bench& bench, quint16 port) {
		bench.pick("pump/Reset");
		fill(bench, {path("pump/Reset")});
		bench.session->setReconnectInterval(20);
		for (auto* panel : {bench.details, bench.batch}) {
			bench.go(bench.address);
			bench.provider->setAllowMutations(true);
			bench.pick("pump/Reset");
			fill(bench, {path("pump/Reset")});
			const bool batch = panel == bench.batch;
			Question asked{bench, panel, batch ? "executeBatchButton" : "executeButton", batch ? batchAsks : detailsAsks};
			CHECK(asked.open());
			// As fast as it goes, with no time for the panels to see the break.
			bench.session->close();
			bench.session->setPort(int(port));
			CHECK(bench.session->open());
			bench.connected();
			bench.provider->setAllowMutations(true);
			CHECK(!asked.open() && resets == 0 && says(asked.dialog->property("notRun").toString(), why));
		}
	};
	{
		Bench bench;
		Device<model> second("KEPT-0002");
		swap(bench, second.listener.port());
	}
	{
		Bench bench(nullptr);
		Device<model> second(nullptr);
		swap(bench, second.listener.port());
	}
	{
		Bench bench;
		Device<reflashed> same("KEPT-0001");
		swap(bench, same.listener.port());
	}
}

// Changes are locked while it is asked: it goes, and says so, as what may be changed again is another question.
void lockedMeanwhile()
{
	Bench bench;
	bench.pick("pump/Reset");
	fill(bench, {path("pump/Reset")});
	for (auto* panel : {bench.details, bench.batch}) {
		const bool batch = panel == bench.batch;
		bench.provider->setAllowMutations(true);
		calm(bench.window);
		Question asked{bench, panel, batch ? "executeBatchButton" : "executeButton", batch ? batchAsks : detailsAsks};
		CHECK(asked.open());
		bench.provider->setAllowMutations(false);
		CHECK(notRun(asked, panel, "Not run: changes were turned off while it was asked about."));
		shot(bench, batch ? "asked-locked-batch" : "asked-locked");
	}
}

// The second press of a double click is no answer, wherever it lands: it opens under the pointer, and nobody has read a
// word. Nor one that began then and is let go later, nor a key.
void twoPresses()
{
	QGuiApplication::styleHints()->setMouseDoubleClickInterval(400);
	const auto back = qScopeGuard([] { QGuiApplication::styleHints()->setMouseDoubleClickInterval(120); });
	Bench bench;
	fill(bench, {path("pump/Reset")});
	bench.window->resize(420, 420);
	calm(bench.window);
	auto* button = visual(bench.batch, "executeBatchButton");
	auto* dialog = bench.batch->findChild<QObject*>(QLatin1String(batchAsks));
	// On its left part Run comes to stand, on its right one Cancel.
	for (const auto x : {12., button->width() - 12}) {
		const auto at = button->mapToScene(QPointF(x, button->height() / 2)).toPoint();
		QTest::mouseClick(bench.window, Qt::LeftButton, {}, at);
		QTest::qWait(90);
		QTest::mouseClick(bench.window, Qt::LeftButton, {}, at);
		QTest::qWait(200);
		CHECK(resets == 0 && dialog->property("visible").toBool());
		// And a third, which is let go when it may be answered.
		const Question asked{bench, dialog};
		const auto run = asked.button("Run")->mapToScene(QPointF(8, 8)).toPoint();
		QTest::mousePress(bench.window, Qt::LeftButton, {}, run);
		read();
		QTest::mouseRelease(bench.window, Qt::LeftButton, {}, run);
		calm(bench.window);
		CHECK(resets == 0 && asked.open());
		Question(bench, dialog).answer("Cancel");
	}
	// Beside the dialog.
	bench.window->resize(900, 900);
	bench.pick("pump/Reset");
	calm(bench.window);
	auto* execute = visual(bench.details, "executeButton");
	dialog = bench.details->findChild<QObject*>(QLatin1String(detailsAsks));
	const auto at = execute->mapToScene(QPointF(execute->width() / 2, execute->height() / 2)).toPoint();
	QTest::mouseClick(bench.window, Qt::LeftButton, {}, at);
	QTest::qWait(90);
	QTest::mouseClick(bench.window, Qt::LeftButton, {}, at);
	QTest::qWait(100);
	CHECK(dialog->property("visible").toBool());
	// The keys: each of them was for the button that asked.
	for (const auto key : {Qt::Key_Space, Qt::Key_Return, Qt::Key_Enter})
		QTest::keyClick(bench.window, key);
	QTest::qWait(30);
	CHECK(dialog->property("visible").toBool() && resets == 0);
	Question(bench, dialog).answer("Cancel");
	// A button of the program's own that stands where Run comes to stand.
	Own own(bench, "TelemetryCommand", "pump/Reset");
	CHECK(own.call->press());
	calm(bench.window);
	auto asked = own.asked();
	click(bench, asked.button("Run"));
	CHECK(asked.open() && resets == 0);
	asked.answer("Run");
	CHECK(await([&] { return resets == 1; }));
}

// What a program sends itself is sent: it is the program's to ask.
void byItself()
{
	Bench bench;
	bench.pick("pump/Reset");
	CHECK(bench.provider->callQuestion().value(QStringLiteral("title")) == QStringLiteral("Run Reset on Bench KEPT-0001?"));
	CHECK(bench.provider->executeCommand());
	bench.settle();
	CHECK(resets == 1);
	bench.pick("control/Setpoint");
	CHECK(bench.provider->callQuestion().isEmpty());
	CHECK(bench.provider->batchQuestion(-1).isEmpty());
	fill(bench, {path("pump/Reset")});
	CHECK(!bench.provider->batchQuestion(-1).isEmpty() && bench.provider->batchQuestion(1).isEmpty());
	CHECK(bench.provider->executeBatch());
	bench.settle();
	CHECK(resets == 2);
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	QGuiApplication::styleHints()->setMouseDoubleClickInterval(120); // each question waits for that long
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	return run("Asked", application.arguments().value(1), {
	    {"a-command", aCommand}, {"by-keys", byKeys}, {"what-it-says", whatItSays}, {"both-reasons", bothReasons},
	    {"called-now", calledNow}, {"goes-with-it", goesWithIt}, {"low-window", lowWindow}, {"a-batch", aBatch},
	    {"many-in-a-batch", manyInABatch}, {"from-an-item", fromAnItem}, {"by-itself", byItself},
	    {"own-button", ownButton}, {"own-lost", ownLost}, {"own-goes-with-it", ownGoesWithIt},
	    {"changed-meanwhile", changedMeanwhile}, {"the-item-itself", theItemItself}, {"another-value", anotherValue},
	    {"another-provider", anotherProvider}, {"another-board", anotherBoard}, {"locked-meanwhile", lockedMeanwhile},
	    {"two-presses", twoPresses}});
}
