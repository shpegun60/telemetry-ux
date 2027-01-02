// What the device wants a person asked about (ask() in its firmware) is asked about before a panel sends it, in one
// question with "it may have run already" where both are so. Cancel has the keys, and nothing is sent without Run. What a
// program sends itself is sent. MIT.
#include "KeptBench.hpp"
#include <Telemetry/UX/DeviceNames.hpp>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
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
		press(bench, Qt::Key_Space);
		CHECK(!asked.open());
	}
	for (const auto key : {Qt::Key_Escape, Qt::Key_Return}) {
		Question asked{bench, bench.details, "executeButton", detailsAsks};
		CHECK(asked.open());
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
	// To Run with the keys alone.
	press(bench, Qt::Key_Backtab, Qt::ShiftModifier);
	CHECK(bench.window->activeFocusItem() && bench.window->activeFocusItem()->property("text") == QStringLiteral("Run"));
	press(bench, Qt::Key_Return);
	CHECK(await([&] { return resets == 1; }));
	bench.settle();
	// Held down, the keys that asked are no answer.
	button->forceActiveFocus(Qt::TabFocusReason);
	press(bench, Qt::Key_Return, Qt::ControlModifier);
	for (int again = 0; again < 3; ++again) {
		QKeyEvent held(QEvent::KeyPress, Qt::Key_Return, Qt::ControlModifier, QStringLiteral("\r"), true);
		QCoreApplication::sendEvent(bench.window, &held);
	}
	calm(bench.window);
	CHECK(dialog->property("visible").toBool() && resets == 1);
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

// The question is of what was picked and of the device that was there: it goes with either.
void goesWithIt()
{
	Bench bench;
	bench.pick("pump/Reset");
	{
		Question asked{bench, bench.details, "executeButton", detailsAsks};
		CHECK(asked.open());
		bench.pick("pump/Trip");
		CHECK(await([&] { return !asked.open(); }));
	}
	bench.pick("pump/Reset");
	{
		Question asked{bench, bench.details, "executeButton", detailsAsks};
		CHECK(asked.open());
		bench.cut();
		CHECK(await([&] { return !asked.open(); }));
	}
	CHECK(resets == 0 && trips == 0);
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
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	return run("Asked", application.arguments().value(1), {
	    {"a-command", aCommand}, {"by-keys", byKeys}, {"what-it-says", whatItSays}, {"both-reasons", bothReasons},
	    {"called-now", calledNow}, {"goes-with-it", goesWithIt}, {"low-window", lowWindow}, {"a-batch", aBatch},
	    {"many-in-a-batch", manyInABatch}, {"from-an-item", fromAnItem}, {"by-itself", byItself}});
}
