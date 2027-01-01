// What Details and the Batch keep when the link ends, and say about it (DE-5):
// real devices in this process, a real session made in QML, both panels. The
// link is cut under a value read, an edit, an open editor, a write, a Command,
// a Service and a Batch; then the same device comes back, or another one does.
// Every scenario runs by itself and says its name, so one run tells all that
// fail; a name as the argument runs that one alone. MIT.
#include "KeptBench.hpp"
#include <Telemetry/TelemetryTraces.hpp>
#include <Telemetry/UX/DynamicConfiguratorBinding.hpp>
#include <Telemetry/UX/WatchTraces.hpp>

namespace {
const auto Note = int(ux::ValueModel::NoteRole);
const auto Unsent = int(ux::ValueModel::UnsentRole);
const auto Stale = int(ux::ValueModel::StaleRole);
const auto PutsBack = QStringLiteral("Put back the values read; nothing is written");
const auto ClearsTyped = QStringLiteral("Clears the typed value. The write was already sent and cannot be undone");

// Values, title and facts outlive the link, as last read; on the same device
// again the Field is picked and read once.
void valuesStay()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	CHECK(bench.text("") == QStringLiteral("1000") && !bench.at("", Stale).toBool());
	bench.cut();
	CHECK(provider.selection() == QStringLiteral("control/Setpoint"));
	CHECK(bench.text("") == QStringLiteral("1000") && bench.at("", Stale).toBool());
	CHECK(says(provider.values()->property("staleNote").toString(), "From the read at #."));
	CHECK(says(bench.status(), "Connection dropped #") && provider.detailsStatus().value(QStringLiteral("warning")).toBool());
	CHECK(provider.selectionInfo().value(QStringLiteral("typeText")).toString() == QStringLiteral("u32"));
	CHECK(bench.shows(QStringLiteral("4 bytes")) && !bench.shows(QStringLiteral("Select a Field")));
	for (const char* button : {"refreshButton", "applyButton", "executeButton", "callServiceButton"})
		CHECK(!bench.pressable(button));
	CHECK(bench.plain());
	// The same device: read once, live again.
	setpoint = 1200;
	const auto before = reads;
	bench.open(bench.device.listener.port());
	CHECK(provider.selection() == QStringLiteral("control/Setpoint") && reads == before + 1);
	CHECK(bench.text("") == QStringLiteral("1200") && !bench.at("", Stale).toBool() && says(bench.status(), "Read #*"));
}

// (a) A write sent and never answered.
void writeUnanswered()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	onWrite = bench.cutter();
	CHECK(provider.apply());
	bench.gone();
	onWrite = {};
	CHECK(writes == 1);
	// Read is grey, so nobody is sent to it; and Cancel promises no more than it does.
	CHECK(says(bench.status(), "Unknown: sent #, no answer. Connection dropped") && !bench.pressable("refreshButton"));
	CHECK(bench.pressable("cancelEditButton") && bench.tip("cancelEditButton") == ClearsTyped);
	CHECK(provider.detailsStatus().value(QStringLiteral("warning")).toBool() && bench.plain());
	// The number typed is in sight, marked, and is not said to be the device's.
	CHECK(bench.text("") == QStringLiteral("2000") && bench.at("", Unsent).toBool());
	CHECK(says(bench.text("", Note), "Sent #, no answer \u00b7 last read 1000 Hz"));
	// The same device: only reads go out, and the read says what it holds.
	const auto before = reads;
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	// One of Details', and one for its line in Problems (Unanswered.cpp).
	CHECK(writes == 1 && reads == before + 2 && !provider.allowMutations());
	CHECK(bench.text("") == QStringLiteral("2000") && !bench.at("", Unsent).toBool());
	CHECK(says(bench.status(), "No answer to the write sent #. Read again #: the device holds it"));
}

// ... and Cancel while the link is gone: the typed value goes, what became of
// the write is still not known and still said.
void unansweredCleared()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	CHECK(bench.tip("cancelEditButton") == PutsBack);
	onWrite = bench.cutter();
	CHECK(provider.apply());
	bench.gone();
	onWrite = {};
	provider.cancelEdit();
	QTest::qWait(30);
	CHECK(bench.text("") == QStringLiteral("1000") && bench.at("", Stale).toBool() && !bench.at("", Unsent).toBool());
	CHECK(says(bench.status(), "Unknown: sent #, no answer. Connection dropped") && !bench.pressable("cancelEditButton"));
	// The device took it: the read after the link is back shows that.
	bench.open(bench.device.listener.port());
	CHECK(writes == 1 && bench.text("") == QStringLiteral("2000") && !provider.editing() && says(bench.status(), "Read #*"));
	// The next edit is one never sent.
	provider.setAllowMutations(true);
	bench.type("", "3000");
	QTest::qWait(30);
	CHECK(bench.tip("cancelEditButton") == PutsBack);
}

// (b) An edit not applied waits: it is not lost, and is not sent by itself.
void editWaits()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("device/Config");
	bench.type("gain", "4.25");
	CHECK(provider.editing());
	bench.cut();
	CHECK(bench.text("gain") == QStringLiteral("4.25") && bench.at("gain", Unsent).toBool() && provider.editing());
	CHECK(bench.text("gain", Note) == QStringLiteral("Not applied \u00b7 last read 1.5"));
	CHECK(bench.text("enabled") == QStringLiteral("true") && bench.at("enabled", Stale).toBool());
	CHECK(says(bench.status(), "Connection dropped #") && !provider.canApply());
	const auto before = reads;
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	CHECK(!provider.allowMutations() && writes == 0 && reads == before + 1);
	CHECK(provider.editing() && bench.text("gain", ux::ValueModel::EditorTextRole) == QStringLiteral("4.25") && bench.at("gain", Unsent).toBool());
	CHECK(bench.status() == QStringLiteral("Edited, not applied \u00b7 1 change \u00b7 changes are off"));
	CHECK(!bench.pressable("applyButton"));
	provider.setAllowMutations(true);
	QTest::qWait(30);
	CHECK(bench.status() == QStringLiteral("Edited, not applied \u00b7 1 change") && bench.pressable("applyButton") && writes == 0);
	CHECK(provider.apply());
	bench.settle();
	CHECK(writes == 1 && config.gain == 4.25F && !provider.editing() && bench.text("gain") == QStringLiteral("4.25"));
}

// ... or the operator cancels it, away from the device or with it back.
void editCancelled()
{
	for (const bool away : {true, false}) {
		Bench bench;
		auto& provider = *bench.provider;
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		bench.cut();
		CHECK(provider.editing());
		if (!away)
			bench.open(bench.device.listener.port());
		CHECK(bench.pressable("cancelEditButton") && bench.tip("cancelEditButton") == PutsBack);
		provider.cancelEdit();
		QTest::qWait(30);
		CHECK(!provider.editing() && bench.text("gain") == QStringLiteral("1.5") && bench.text("gain", Note).isEmpty() &&
		      !bench.at("gain", Unsent).toBool());
		if (away)
			bench.open(bench.device.listener.port());
		CHECK(!provider.editing() && bench.text("gain") == QStringLiteral("1.5") && writes == 0 && says(bench.status(), "Read #*"));
	}
}

// (c) "device holds N" is said of a read that followed; else "last read N".
void lastReadNotHeld()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	bench.type("", "7777");
	CHECK(provider.apply());
	bench.settle();
	CHECK(bench.text("", Note) == QStringLiteral("Not applied \u00b7 device holds 1000 Hz"));
	// The read after the refusal never comes back.
	setpoint = 1500;
	provider.cancelEdit();
	bench.type("", "7777");
	onRead = bench.cutter();
	CHECK(provider.apply());
	bench.gone();
	onRead = {};
	CHECK(bench.text("") == QStringLiteral("7777") && bench.text("", Note) == QStringLiteral("Not applied \u00b7 last read 1000 Hz"));
	bench.open(bench.device.listener.port());
	CHECK(bench.text("", Note) == QStringLiteral("Not applied \u00b7 device holds 1500 Hz") && provider.editing());
}

// (d) A Batch's items say whether they were sent.
void batchItems()
{
	Bench bench;
	auto& provider = *bench.provider;
	const auto add = [&](const char* line) {
		CHECK(provider.addBatchPaths({QLatin1String(line)}).value(QStringLiteral("refused")).toList().isEmpty());
	};
	const auto text = [&](int row) { return bench.itemStatus(row).value(QStringLiteral("text")).toString(); };
	CHECK(await([&] { return provider.batchSupported(); }));
	add("control/Setpoint");
	add("control/Scale value=2 factor=3");
	add("device/Config");
	CHECK(provider.executeBatch());
	bench.settle();
	add("control/Setpoint = 2500");
	const auto mode = bench.itemText(2, "mode");
	CHECK(mode.endsWith(QStringLiteral(" (0)")));
	bench.cut();
	// As the table showed it: an enum by its name.
	CHECK(bench.itemText(2, "mode") == mode && bench.itemText(2, "enabled") == QStringLiteral("true"));
	CHECK(says(text(0), "Read #, before the connection dropped"));
	CHECK(says(bench.status(bench.batch), "Read #, before the connection dropped"));
	CHECK(bench.itemText(0, "") == QStringLiteral("1000") && bench.shows(QStringLiteral("4 bytes"), bench.batch));
	CHECK(says(text(1), "Called #, before the connection dropped"));
	auto* responses = provider.batchItem()->property("responses").value<QAbstractItemModel*>();
	QModelIndex result;
	QMetaObject::invokeMethod(responses, "indexOfPath", Q_RETURN_ARG(QModelIndex, result), Q_ARG(QString, QStringLiteral("result")));
	CHECK(result.data(ux::ValueModel::ValueRole).toString().startsWith(QLatin1Char('6')));
	CHECK(says(text(3), "Not sent before the connection dropped") && bench.itemText(3, "") == QStringLiteral("2500"));
	// Read and Write stay in their place, with nothing to press.
	auto* write = visual(bench.batch, "batchWriteButton");
	CHECK(write && !write->isEnabled() && write->property("checked").toBool());
	CHECK(bench.plain());
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	CHECK(writes == 0 && !provider.canExecuteBatch() && says(text(3), "Not sent before the connection dropped"));
}

// ... and a Batch cut in the middle: sent, and not answered.
void batchUnanswered()
{
	Bench bench;
	auto& provider = *bench.provider;
	CHECK(await([&] { return provider.batchSupported(); }));
	for (const char* line : {"control/Setpoint = 2500", "device/Config", "control/Start rate=2 times=3"})
		CHECK(provider.addBatchPaths({QLatin1String(line)}).value(QStringLiteral("refused")).toList().isEmpty());
	onWrite = bench.cutter();
	CHECK(provider.executeBatch());
	bench.gone();
	onWrite = {};
	CHECK(await([&] { return !provider.batchPending(); }) && writes == 1);
	const auto said = [&](int row, const char* pattern) {
		const auto status = bench.itemStatus(row);
		return says(status.value(QStringLiteral("text")).toString(), pattern) && status.value(QStringLiteral("warning")).toBool();
	};
	CHECK(said(0, "Unknown: sent #, no answer. The device may have done it"));
	CHECK(bench.itemText(0, "") == QStringLiteral("2500"));
	CHECK(said(1, "Sent #, no answer"));
	CHECK(said(2, "Unknown: sent #, no answer. The device may have done it"));
	CHECK(bench.itemText(2, "times") == QStringLiteral("3") && bench.plain());
	const auto ran = starts;
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	CHECK(writes == 1 && starts == ran && said(0, "Unknown: sent #, no answer. The device may have done it"));
}

// (e) Nothing is sent while an open editor holds what the device does not take.
void applyGreys()
{
	Bench bench;
	bench.pick("control/Setpoint");
	auto* cell = bench.openCell("");
	bench.keys("70000");
	// The draft holds "7000", the last text that was a value.
	CHECK(cell->property("open").toBool() && cell->property("invalid").toBool());
	auto* apply = visual(bench.details, "applyButton");
	CHECK(apply && !apply->isEnabled());
	QTest::keyClick(bench.window, Qt::Key_Return, Qt::ControlModifier);
	bench.settle();
	CHECK(writes == 0);
	QTest::keyClick(bench.window, Qt::Key_Backspace);
	QTest::qWait(10);
	CHECK(!cell->property("invalid").toBool() && apply->isEnabled());
	// A Command's arguments the same.
	bench.provider->cancelEdit();
	bench.pick("control/Start");
	cell = bench.openCell("times");
	bench.keys("300");
	auto* execute = visual(bench.details, "executeButton");
	CHECK(cell->property("invalid").toBool() && execute && !execute->isEnabled() && starts == 0);
}

// The link ends under an open editor: a value typed waits as an edit does, and
// text that is no value is said under the cell, never kept as a value.
void editorOpen()
{
	{
		Bench bench;
		bench.pick("control/Setpoint");
		bench.openCell("");
		bench.keys("1234");
		bench.cut();
		CHECK(bench.text("") == QStringLiteral("1234") && bench.at("", Unsent).toBool() && bench.provider->editing());
		CHECK(bench.text("", Note) == QStringLiteral("Not applied \u00b7 last read 1000 Hz"));
		bench.open(bench.device.listener.port());
		CHECK(bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("1234") && bench.provider->editing() && writes == 0);
	}
	Bench bench;
	bench.pick("control/Setpoint");
	bench.openCell("");
	bench.keys("70000");
	bench.cut();
	CHECK(bench.text("") == QStringLiteral("1000") && !bench.at("", Unsent).toBool());
	CHECK(bench.shows(QStringLiteral("Not changed: \u201c70000\u201d")));
	bench.open(bench.device.listener.port());
	CHECK(bench.text("") == QStringLiteral("1000") && writes == 0 && !bench.provider->editing());
}

// A Command, then a Service, sent and never answered; what was typed stays.
void callsUnanswered()
{
	for (const bool service : {false, true}) {
		Bench bench;
		auto& provider = *bench.provider;
		bench.pick(service ? "control/Scale" : "control/Start");
		bench.type(service ? "value" : "rate", "2.5");
		onCall = bench.cutter();
		CHECK(service ? provider.callService() : provider.executeCommand());
		bench.gone();
		onCall = {};
		const auto ran = [&] { return service ? calls : starts; };
		CHECK(ran() == 1 && provider.selection() == (service ? QStringLiteral("control/Scale") : QStringLiteral("control/Start")));
		CHECK(says(bench.status(), service ? "Unknown: sent #, no answer. The device may have run it"
		                                   : "Unknown: sent #, no answer. The device may have executed it"));
		CHECK(bench.text(service ? "value" : "rate") == QStringLiteral("2.5") && bench.plain());
		CHECK(!bench.pressable(service ? "callServiceButton" : "executeButton"));
		bench.open(bench.device.listener.port());
		QTest::qWait(200);
		CHECK(ran() == 1 && bench.text(service ? "value" : "rate", ux::ValueModel::EditorTextRole) == QStringLiteral("2.5"));
		provider.setAllowMutations(true);
		QTest::qWait(30);
		CHECK(bench.pressable(service ? "callServiceButton" : "executeButton") && ran() == 1);
	}
}

// A Service's answer stays with the request that brought it.
void answerStays()
{
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Scale");
	bench.type("value", "2");
	bench.type("factor", "3");
	CHECK(provider.callService());
	bench.settle();
	const auto result = [&] {
		QModelIndex index;
		QMetaObject::invokeMethod(provider.responses(), "indexOfPath", Q_RETURN_ARG(QModelIndex, index), Q_ARG(QString, QStringLiteral("result")));
		return index;
	};
	CHECK(result().data(ux::ValueModel::ValueRole).toString().startsWith(QLatin1Char('6')));
	bench.cut();
	CHECK(bench.text("factor") == QStringLiteral("3") && result().data(ux::ValueModel::ValueRole).toString().startsWith(QLatin1Char('6')) &&
	      result().data(Stale).toBool());
	bench.open(bench.device.listener.port());
	CHECK(calls == 1 && result().data(ux::ValueModel::ValueRole).toString().startsWith(QLatin1Char('6')) && result().data(Stale).toBool());
}

// Another device: nothing of the one before stands there as its.
void anotherDevice()
{
	Device<strange> other;
	Bench bench;
	auto& provider = *bench.provider;
	bench.pick("control/Setpoint");
	bench.type("", "2222");
	bench.cut();
	CHECK(bench.text("") == QStringLiteral("2222"));
	setpoint = 3000;
	const auto before = reads;
	bench.open(other.listener.port());
	CHECK(provider.selection().isEmpty() && provider.values()->rowCount() == 0 && !provider.editing() && reads == before && writes == 0);
	CHECK(!bench.shows(QStringLiteral("2222")) && !bench.shows(QStringLiteral("1000")) && !bench.shows(QStringLiteral("Connection dropped")));
	bench.pick("control/Setpoint");
	CHECK(bench.text("") == QStringLiteral("3000") && bench.text("", Note).isEmpty() && !provider.editing());
}

// Closed by the operator, it is kept the same.
void closedByHand()
{
	Bench bench;
	bench.pick("control/Setpoint");
	bench.type("", "2222");
	bench.session->close();
	bench.gone();
	CHECK(bench.text("") == QStringLiteral("2222") && says(bench.status(), "Connection dropped #") && writes == 0);
	bench.open(bench.device.listener.port());
	CHECK(bench.provider->editing() && bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("2222") && writes == 0);
}
// Two devices of one kind with one firmware: what they are differs by their IDs alone.
const auto Setpoint = QStringLiteral("control/Setpoint");
struct Left {
	const char* what;
	// Left at the first device, before the link goes or as it goes.
	std::function<void(Bench&)> at;
	// Its line in the Log once another device is there; "" for one that has a line already.
	const char* line;
};
const Left left[]{
    {"an edit not applied", [](Bench& bench) { bench.pick("control/Setpoint"); bench.type("", "2000"); bench.cut(); }, "= 2000"},
    {"a write unanswered", [](Bench& bench) {
	     bench.pick("control/Setpoint");
	     bench.type("", "2000");
	     onWrite = bench.cutter();
	     CHECK(bench.provider->apply());
	     bench.gone();
	     onWrite = {};
	     setpoint = 1000;
     }, ""},
    {"polling", [](Bench& bench) {
	     bench.provider->startWatch();
	     CHECK(await([&] { return bench.provider->watchActive() && reads > 3; }));
	     bench.cut();
     }, ""},
    {"a text held in a row", [](Bench& bench) {
	     CHECK(bench.provider->holdWatchText(0, QStringLiteral("2000"), QStringLiteral("no number")));
	     bench.cut();
     }, "= 2000"},
    // Its line in the Log says already what became of it; in the row it is the first one's.
    {"a row's write unanswered", [](Bench& bench) {
	     bench.provider->setAllowMutations(true);
	     onWrite = bench.cutter();
	     CHECK(bench.provider->writeWatch(0, QStringLiteral("2000")));
	     CHECK(await([&] { return writes == 1; }));
	     bench.gone();
	     onWrite = {};
	     setpoint = 1000;
     }, ""},
    {"a Command's arguments", [](Bench& bench) { bench.pick("control/Start"); bench.type("rate", "2000"); bench.cut(); }, "2000"},
};

void onTheList(Bench& bench)
{
	CHECK(bench.provider->addWatchPaths({Setpoint}).value(QStringLiteral("status")) == QStringLiteral("ok"));
	bench.settle();
}
// What its row has of the device before: a text, or a write that is not known.
QString heldIn(Bench& bench)
{
	const auto row = bench.provider->watchlist()->index(0, 0);
	const auto held = row.data(ux::WatchlistModel::HeldTextRole).toString();
	return held.isEmpty() && row.data(ux::WatchlistModel::WriteOutcomeRole).toInt() != 0 ? QStringLiteral("a write") : held;
}
// The one press there is at what Details shows, Apply or Execute, and whether the device
// has what was typed for the first one by it. (A Command runs with its own start values.)
bool press(Bench& bench)
{
	const auto before = writes;
	startedAt = 0;
	bench.provider->setAllowMutations(true);
	calm(bench.window);
	for (const char* name : {"applyButton", "executeButton"})
		if (auto* button = visual(bench.details, name); button && button->isVisible() && button->isEnabled())
			QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier,
			                  button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
	bench.settle();
	return writes != before || startedAt == 2000;
}
QStringList logged(Bench& bench)
{
	QStringList out;
	auto* lines = bench.session->log()->lines();
	for (int row = 0; row < lines->rowCount(); ++row)
		out << lines->index(row, 0).data(ux::LogModel::LineRole).toString();
	return out;
}

// What was meant for the first is nothing for the second, at another address or at the
// same, and what was typed for it is in the Log, with whose it was.
void twoOfOneKind()
{
	unsigned wrong = 0;
	for (const bool sameAddress : {false, true})
		for (const auto& [what, at, line] : left) {
			Bench bench;
			onTheList(bench);
			at(bench);
			if (sameAddress)
				bench.device.listener.close();
			Device<model> second("KEPT-0002", "Second", sameAddress ? bench.address : quint16(0));
			bench.session->setPort(int(second.listener.port()));
			std::printf("%s, the second at %s\n", what, sameAddress ? "the same address" : "another address");
			// After a request without an answer, too.
			if (!bench.session->open()) {
				std::printf("  not connected: %s\n", qPrintable(bench.session->problem()));
				++wrong;
				continue;
			}
			bench.connected();
			QTest::qWait(300);
			const auto field = bench.provider->selection();
			const bool polls = bench.provider->watchActive(), holds = !heldIn(bench).isEmpty(), told = !bench.shows(QStringLiteral("2000"));
			const bool sent = press(bench);
			const auto log = logged(bench).filter(QStringLiteral("typed for Bench and not sent; this is Second"));
			std::printf("  Details \"%s\", polling %d, held %d, one press writes %d; Log: %s\n", qPrintable(field), polls, holds, sent,
			            qPrintable(log.join(QStringLiteral(" | "))));
			wrong += !field.isEmpty() || polls || holds || !told || sent ||
			         (*line ? log.size() != 1 || !log[0].contains(QLatin1String(line)) : !log.isEmpty());
		}
	CHECK(wrong == 0);
}

// The same one is back: polling begins again beside a Field in Details, too.
void theSameOne()
{
	for (const bool picked : {false, true}) {
		Bench bench;
		onTheList(bench);
		if (picked)
			bench.pick("control/Setpoint");
		bench.provider->startWatch();
		CHECK(await([&] { return bench.provider->watchActive() && reads > 3; }));
		bench.cut();
		CHECK(bench.provider->watchStatus().contains(QStringLiteral("polling resumes when this device is back")));
		bench.open(bench.address);
		CHECK(await([&] { return bench.provider->watchActive(); }, 2000));
		CHECK(bench.provider->selection() == (picked ? Setpoint : QString{}));
	}
}

// Devices that do not say which one they are, as many on a bench: it may be the same one
// and may not. What was typed stands beside what this one holds, and takes one step more.
void doesNotSay()
{
	unsigned wrong = 0;
	int pictures = 0;
	for (const auto& [what, at, line] : left) {
		Bench bench(nullptr);
		onTheList(bench);
		at(bench);
		bench.open(bench.address);
		QTest::qWait(200);
		const auto status = bench.status();
		const bool polls = bench.provider->watchActive(), sent = press(bench);
		std::printf("%s\n  \"%s\", polling %d, one press writes %d\n", what, qPrintable(status), polls, sent);
		wrong += polls || sent || !logged(bench).filter(QStringLiteral("not sent")).isEmpty();
		if (qstrcmp(what, "a row's write unanswered") == 0) {
			wrong += !heldIn(bench).isEmpty();
			continue;
		}
		if (qstrcmp(what, "polling") == 0) {
			wrong += !bench.provider->watchStatus().contains(QStringLiteral("Start polls it"));
			bench.provider->startWatch();
			wrong += !bench.provider->watchActive();
			continue;
		}
		if (*line && heldIn(bench) == QStringLiteral("2000")) {
			wrong += !bench.provider->watchlist()->index(0, 0).data(ux::WatchlistModel::HeldReasonRole).toString().contains(QStringLiteral("does not say which one"));
			continue;
		}
		wrong += !status.contains(QStringLiteral("2000")) || !status.contains(QStringLiteral("does not say which one it is"));
		// Another break before anybody has taken it: it is still there.
		bench.cut();
		bench.open(bench.address);
		wrong += !bench.status().contains(QStringLiteral("2000"));
		auto* put = visual(bench.details, "useTypedButton");
		CHECK(put);
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			CHECK(bench.window->grabWindow().save(shots + QStringLiteral("/typed-before-%1.png").arg(++pictures)));
		QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, put->mapToScene(QPointF(put->width() / 2, put->height() / 2)).toPoint());
		calm(bench.window);
		std::printf("  put in: \"%s\"\n", qPrintable(bench.status()));
		wrong += !press(bench);
	}
	CHECK(wrong == 0);
}

// A curve goes on over the break, and the band in it says when it is another device's from there,
// or may be; one element's as the panels'.
void theCurve()
{
	struct {
		const char* what;
		const char *before, *after;
		ux::SameDevice next;
	} const all[]{{"the same one", "KEPT-0001", "KEPT-0001", ux::SameDevice::Yes},
	              {"another one", "KEPT-0001", "KEPT-0002", ux::SameDevice::No},
	              {"none says which it is", nullptr, nullptr, ux::SameDevice::NotSaid}};
	unsigned wrong = 0;
	for (const auto& [what, before, after, next] : all) {
		Bench bench(before);
		onTheList(bench);
		ux::TelemetryTraces element;
		element.setSession(bench.session);
		element.setPaths({Setpoint});
		const auto& panels = *qobject_cast<ux::WatchTraces*>(bench.provider->watchTraces());
		const auto& elements = *element.traces();
		const auto readings = [&](const ux::WatchTraces& of) { return of.count(Setpoint); };
		bench.provider->startWatch();
		CHECK(await([&] { return readings(panels) > 2 && readings(elements) > 2; }));
		bench.device.listener.close();
		bench.gone();
		Device<model> second(after, "Second", bench.address);
		CHECK(bench.session->open());
		bench.connected();
		CHECK(await([&] { return bench.provider->batchSupported(); }));
		if (!bench.provider->watchActive())
			bench.provider->startWatch();
		for (const auto* of : {&panels, &elements}) {
			CHECK(await([&] { return of->pauses().size() == 1 && of->pauses().back().toNs; }));
			std::printf("%s, %s: %d\n", what, of == &panels ? "the panels' curve" : "an element's", int(of->pauses().back().next));
			wrong += of->pauses().back().next != next || of->pauses().back().reason != ux::WatchTraces::PauseReason::Disconnected;
		}
	}
	CHECK(wrong == 0);
}

// A loose plug: the link goes again and again. What was typed is offered each time, with the
// newer text of a value, or it is in the Log.
void breaksAgain()
{
	unsigned wrong = 0;
	const auto check = [&](const char* what, bool right, Bench& bench) {
		std::printf("%s: \"%s\"; Log: %s\n", right ? "ok " : "BAD", qPrintable(bench.status()),
		            qPrintable(logged(bench).filter(QStringLiteral("not sent")).join(QStringLiteral(" | "))));
		if (!right)
			std::printf("    %s\n", what);
		wrong += !right;
	};
	const auto put = [](Bench& bench) {
		CHECK(bench.provider->useTyped());
		calm(bench.window);
	};
	// Changes are off after a break until a person allows them again.
	const auto back = [](Bench& bench) {
		bench.open(bench.address);
		bench.provider->setAllowMutations(true);
	};
	const auto editor = [](Bench& bench, const char* path) { return bench.text(path, ux::ValueModel::EditorTextRole); };
	// In the read that follows the return, with an ID and without one.
	for (const char* id : {"KEPT-0001", static_cast<const char*>(nullptr)}) {
		Bench bench(id);
		bench.pick("control/Setpoint");
		bench.type("", "2000");
		bench.cut();
		onRead = bench.cutter();
		bench.session->setPort(int(bench.address));
		const auto before = reads;
		CHECK(bench.session->open() && await([&] { return reads > before; }));
		onRead = {};
		bench.gone();
		check("shown while there is no device", bench.text("") == QStringLiteral("2000") && bench.provider->editing(), bench);
		bench.open(bench.address);
		QTest::qWait(100);
		if (!id)
			put(bench);
		check("back after a break in the read", editor(bench, "") == QStringLiteral("2000") && bench.provider->editing(), bench);
	}
	// Another value is typed beside it, and the same one anew.
	{
		Bench bench(nullptr);
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		bench.cut();
		back(bench);
		bench.type("enabled", "false");
		bench.cut();
		back(bench);
		check("two values", bench.status().contains(QStringLiteral("2 values")), bench);
		bench.type("gain", "8.5");
		bench.cut();
		back(bench);
		put(bench);
		check("the newer text", editor(bench, "gain") == QStringLiteral("8.5") && editor(bench, "enabled") == QStringLiteral("false"), bench);
	}
	// A Command's arguments the same.
	{
		Bench bench(nullptr);
		bench.pick("control/Start");
		bench.type("rate", "2000");
		bench.cut();
		back(bench);
		bench.type("times", "7");
		bench.cut();
		back(bench);
		check("two arguments", bench.status().contains(QStringLiteral("2000")) && bench.status().contains(QLatin1Char('7')), bench);
		bench.type("rate", "3000");
		bench.cut();
		back(bench);
		put(bench);
		check("the newer argument", editor(bench, "rate") == QStringLiteral("3000") && editor(bench, "times") == QStringLiteral("7"), bench);
	}
	// Something else is sent, or Cancel is pressed: the line is of that, and what was typed
	// before is in the Log, once.
	{
		Bench bench(nullptr);
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		bench.cut();
		back(bench);
		bench.type("enabled", "false");
		CHECK(bench.provider->apply());
		bench.settle();
		check("applied beside it", bench.status().startsWith(QStringLiteral("Applied")) && !bench.provider->useTyped() &&
		                               logged(bench).filter(QStringLiteral("4.25")).size() == 1, bench);
	}
	{
		Bench bench(nullptr);
		bench.pick("control/Setpoint");
		bench.type("", "2000");
		bench.cut();
		back(bench);
		bench.type("", "3000");
		bench.provider->cancelEdit();
		calm(bench.window);
		check("cancelled", !bench.status().contains(QStringLiteral("before the break")) && editor(bench, "") == QStringLiteral("1000") &&
		                       logged(bench).filter(QStringLiteral("= 2000")).size() == 1, bench);
	}
	{
		Bench bench(nullptr);
		bench.pick("control/Start");
		bench.type("rate", "2000");
		bench.cut();
		back(bench);
		// Not with its start values, by one press.
		const auto before = starts;
		check("at its start values", !press(bench) && starts == before && !bench.provider->executeCommand() &&
		                                 bench.status().contains(QStringLiteral("2000")), bench);
		bench.type("times", "7");
		CHECK(bench.provider->executeCommand());
		bench.settle();
		check("executed with another", bench.status().startsWith(QStringLiteral("Executed")) && starts == before + 1 &&
		                                   logged(bench).filter(QStringLiteral("not sent")).size() == 1, bench);
	}
	CHECK(wrong == 0);
}

// What has no place any more is in the Log with its value, whichever way it went.
void leftInTheLog()
{
	const auto said = [](Bench& bench, const char* path, const char* text) {
		const auto lines = logged(bench).filter(QLatin1String(path)).filter(QLatin1String(text));
		std::printf("%s\n", qPrintable(lines.join(QStringLiteral(" | "))));
		return lines.size() == 1;
	};
	const auto editor = [](Bench& bench, const char* path) { return bench.text(path, ux::ValueModel::EditorTextRole); };
	// Another endpoint is picked while it is offered.
	{
		Bench bench(nullptr);
		bench.pick("control/Setpoint");
		bench.type("", "2000");
		bench.cut();
		bench.open(bench.address);
		CHECK(bench.status().contains(QStringLiteral("2000")) && bench.provider->selectionRequiresDiscard());
		bench.pick("device/Config");
		CHECK(!bench.status().contains(QStringLiteral("before the break")) && said(bench, "control/Setpoint", "= 2000"));
	}
	// A Batch outdates the request it stands beside: nothing to put it into until the Command
	// is picked again, and it is there then.
	{
		Bench bench(nullptr);
		auto& provider = *bench.provider;
		bench.pick("control/Start");
		bench.type("rate", "2000");
		bench.cut();
		bench.open(bench.address);
		CHECK(await([&] { return provider.batchSupported(); }));
		provider.setAllowMutations(true);
		CHECK(provider.addBatchPaths({QStringLiteral("control/Setpoint = 2500")}).value(QStringLiteral("refused")).toList().isEmpty());
		CHECK(provider.executeBatch());
		bench.settle();
		CHECK(await([&] { return !provider.batchPending(); }) && writes == 1);
		calm(bench.window);
		if (!provider.useTyped()) {
			CHECK(bench.status().contains(QStringLiteral("2000")));
			bench.pick("control/Start");
			CHECK(!provider.canExecute() && provider.useTyped());
		}
		CHECK(editor(bench, "rate") == QStringLiteral("2000") && provider.canExecute() && logged(bench).filter(QStringLiteral("not sent")).isEmpty());
	}
	// Arguments in a struct and in an array, for another device and for one that does not say.
	for (const char* id : {"KEPT-0001", static_cast<const char*>(nullptr)}) {
		Bench bench(id);
		bench.pick("device/Load");
		bench.type("inner.gain", "4.25");
		bench.type("samples[15]", "77");
		bench.cut();
		if (id) {
			Device<model> second("KEPT-0002", "Second");
			bench.open(second.listener.port());
			CHECK(said(bench, "device/Load.inner.gain", "= 4.25") && said(bench, "device/Load.samples[15]", "= 77"));
			continue;
		}
		bench.open(bench.address);
		CHECK(bench.status().contains(QStringLiteral("2 values")) && bench.provider->useTyped());
		CHECK(editor(bench, "inner.gain") == QStringLiteral("4.25") && editor(bench, "samples[15]") == QStringLiteral("77"));
	}
	// One that was executed is not told as not sent, though more of its rows are on show by now.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("device/Load");
		bench.type("inner.gain", "4.25");
		CHECK(bench.provider->executeCommand());
		bench.settle();
		CHECK(!editor(bench, "samples[15]").isEmpty());
		bench.cut();
		Device<model> second("KEPT-0002", "Second");
		bench.open(second.listener.port());
		CHECK(logged(bench).filter(QStringLiteral("not sent")).isEmpty());
	}
	// Two sent without an answer, one of them typed anew: the other is not lost at the next break.
	{
		Bench bench(nullptr);
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		bench.type("enabled", "false");
		onWrite = bench.cutter();
		CHECK(bench.provider->apply());
		bench.gone();
		onWrite = {};
		config = {};
		bench.open(bench.address);
		bench.provider->setAllowMutations(true);
		CHECK(says(bench.status(), "Sent # before the break, no answer: 2 values*"));
		bench.type("gain", "8.5");
		bench.cut();
		CHECK(said(bench, "device/Config.enabled", "no answer"));
		bench.open(bench.address);
		CHECK(bench.status().contains(QStringLiteral("8.5")));
	}
}

// The same one, in a program that picks its Field as soon as it is connected.
void pickedOnConnect()
{
	Bench bench;
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	QObject::connect(bench.provider, &ux::DynamicConfiguratorProvider::stateChanged, bench.window, [&] {
		if (bench.provider->connected() && bench.provider->selection().isEmpty())
			bench.provider->selectEndpoint(endpoint(bench.provider->endpoints(), Setpoint));
	});
	bench.cut();
	bench.open(bench.address);
	QTest::qWait(200);
	CHECK(bench.provider->editing() && bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("2000"));
	CHECK(logged(bench).filter(QStringLiteral("not sent")).isEmpty() && writes == 0);
}

// Two boards with the name their firmware gives them: their IDs are in the Log.
void sameName()
{
	Bench bench;
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	bench.cut();
	Device<model> second("KEPT-0002", "Bench");
	bench.open(second.listener.port());
	CHECK(logged(bench).filter(QStringLiteral("typed for Bench (KEPT-0001) and not sent; this is Bench (KEPT-0002)")).size() == 1);
}

// The calls of 1.9 with the fingerprint alone: they compile, and do as they did.
void oldCalls()
{
	Bench bench(nullptr);
	onTheList(bench);
	auto* list = qobject_cast<ux::WatchlistModel*>(bench.provider->watchlist());
	const auto one = QStringLiteral("one"), another = QStringLiteral("another");
	CHECK(list && list->setHeld(0, QStringLiteral("2000"), QStringLiteral("why"), QStringLiteral("invalid"), one));
	list->dropHeldExcept(one);
	CHECK(heldIn(bench) == QStringLiteral("2000"));
	list->dropHeldExcept(another);
	CHECK(heldIn(bench).isEmpty());
}

// A host with bindings of its own: an identity is of one binding, in whatever order the two
// are told. In no order one press writes what was typed for the first into the second.
void hostSwaps()
{
	static const char* const names[]{"identity, binding", "binding, identity", "none, identity, binding", "none, binding, identity"};
	for (int order = 0; order < 4; ++order) {
		Bench bench;
		Device<model> second("KEPT-0002", "Second");
		ux::TelemetrySession other;
		other.setReconnectInterval(0);
		other.setPort(int(second.listener.port()));
		CHECK(other.open());
		CHECK(await([&] { return other.connected() && !other.connection()->deviceId().isEmpty(); }));
		const auto a = bench.session->connection()->storage(), b = other.connection()->storage();
		const auto print = [](const auto& s) { return QStringLiteral("0x%1").arg(s->schema.fingerprint(), 16, 16, QLatin1Char('0')); };
		ux::DynamicConfiguratorBinding first(a->inspector, a, nullptr, print(a)), next(b->inspector, b, nullptr, print(b));
		first.setSchemaSource([a] { return a->schema; });
		next.setSchemaSource([b] { return b->schema; });
		QObject::connect(bench.session->connection(), &qt::ConnectionSession::progressed, &first, [&] { first.poll(); });
		QObject::connect(other.connection(), &qt::ConnectionSession::progressed, &next, [&] { next.poll(); });
		QObject::connect(&first, &ux::DynamicConfiguratorBinding::submitted, bench.session->connection(), [&] { bench.session->connection()->wake(); });
		QObject::connect(&next, &ux::DynamicConfiguratorBinding::submitted, other.connection(), [&] { other.connection()->wake(); });
		ux::DynamicConfiguratorProvider panel;
		const auto tell = [&](const char* id, const char* name) { panel.setDeviceIdentity(QLatin1String(id), QLatin1String(name), false); };
		tell("KEPT-0001", "Bench");
		panel.setBinding(&first);
		first.setMutationsAllowed(true);
		next.setMutationsAllowed(true);
		CHECK(panel.connected() && panel.selectEndpoint(endpoint(panel.endpoints(), Setpoint)));
		CHECK(panel.refresh() && await([&] { return !panel.busy(); }));
		panel.setAllowMutations(true);
		auto* values = qobject_cast<ux::ValueModel*>(panel.values());
		CHECK(panel.setScalarText(values->index(0, 0), QStringLiteral("2000")));
		if (order >= 2)
			panel.setBinding(nullptr);
		if (order % 2 == 0)
			tell("KEPT-0002", "Second");
		panel.setBinding(&next);
		if (order % 2)
			tell("KEPT-0002", "Second");
		CHECK(await([&] { return !panel.busy(); }));
		QTest::qWait(50);
		panel.setAllowMutations(true);
		const auto before = writes;
		const bool applied = panel.apply();
		CHECK(await([&] { return !panel.busy(); }));
		std::printf("%s: selection \"%s\", one press %d\n", names[order], qPrintable(panel.selection()), applied);
		CHECK(!applied && writes == before && panel.selection().isEmpty());
		panel.setBinding(nullptr);
		first.retire();
		next.retire();
	}
}

// An element's curve hears of a device it reads nothing of, too: its page is not shown while the second one is there,
// or that one has not the value.
void theCurveNotRead()
{
	const auto next = [](const ux::TelemetryTraces& element) {
		QList<ux::SameDevice> out;
		for (const auto& pause : const_cast<ux::TelemetryTraces&>(element).traces()->pauses())
			out << pause.next;
		return out;
	};
	const auto Same = ux::SameDevice::Yes, Other = ux::SameDevice::No;
	const auto read = [](ux::TelemetryTraces& element, const QString& path) {
		const auto before = element.traces()->count(path);
		CHECK(await([&] { return element.traces()->count(path) > before + 3; }));
	};
	Bench bench;
	Device<model> second("KEPT-0002", "Second");
	Device<strange> kind("KEPT-0003", "Other kind");
	const auto Gain = QStringLiteral("device/Config.gain");
	{
		ux::TelemetryTraces element;
		element.setSession(bench.session);
		element.setInterval(30);
		element.setPaths({Setpoint});
		read(element, Setpoint);
		element.setPaths({});
		QTest::qWait(50);
		bench.go(second.listener.port());
		bench.go(bench.address);
		element.setPaths({Setpoint});
		read(element, Setpoint);
		CHECK(next(element) == QList({Same}));
		bench.go(second.listener.port());
		read(element, Setpoint);
		CHECK(next(element) == QList({Same, Other}));
	}
	bench.go(bench.address);
	ux::TelemetryTraces element;
	element.setSession(bench.session);
	element.setInterval(30);
	element.setPaths({Gain});
	read(element, Gain);
	bench.go(kind.listener.port());
	QTest::qWait(100);
	bench.go(bench.address);
	read(element, Gain);
	CHECK(next(element) == QList({Same}));
}

// A Batch needs no more: nothing in it is sent on another connection than the one it was
// put together on, of whichever device.
void batchStays()
{
	Bench bench;
	const auto line = QStringLiteral("control/Setpoint = 2000");
	CHECK(await([&] { return bench.provider->batchSupported(); }));
	CHECK(bench.provider->addBatchPaths({line}).value(QStringLiteral("refused")).toList().isEmpty());
	bench.provider->setAllowMutations(true);
	CHECK(bench.provider->canExecuteBatch());
	bench.cut();
	Device<model> second("KEPT-0002", "Second");
	bench.open(second.listener.port());
	CHECK(await([&] { return bench.provider->batchSupported(); }));
	bench.provider->setAllowMutations(true);
	CHECK(bench.provider->batchCount() == 1 && !bench.provider->canExecuteBatch() && !bench.provider->executeBatch());
	bench.settle();
	CHECK(writes == 0);
}
} // namespace

// Something else changes the device over what is typed: a Batch, or a Command from another place. Nothing goes without a
// word: the arguments of a call are offered, a Field's edits wait for its next read, and no typed text is said to be read.
void outdatedByOthers()
{
	unsigned wrong = 0;
	const auto check = [&](const char* what, bool right, Bench& bench) {
		std::printf("%s %s: \"%s\"; Log: %s\n", right ? "ok " : "BAD", what, qPrintable(bench.status()), qPrintable(logged(bench).filter(QStringLiteral("sent")).join(QStringLiteral(" | "))));
		wrong += !right;
	};
	const auto batch = [](Bench& bench) {
		auto& provider = *bench.provider;
		CHECK(await([&] { return provider.batchSupported(); }));
		provider.setAllowMutations(true);
		(void)provider.clearBatch();
		CHECK(provider.addBatchPaths({QStringLiteral("control/Setpoint = 2500")}).value(QStringLiteral("refused")).toList().isEmpty());
		const auto before = writes;
		CHECK(provider.executeBatch());
		bench.settle();
		CHECK(await([&] { return !provider.batchPending(); }) && writes == before + 1);
		calm(bench.window);
	};
	const auto editor = [](Bench& bench, const char* path) { return bench.text(path, ux::ValueModel::EditorTextRole); };
	const auto push = [](Bench& bench, const char* name) {
		auto* button = visual(bench.details, name);
		if (!button || !button->isVisible() || !button->isEnabled())
			return false;
		QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
		bench.settle();
		return true;
	};
	const auto offers = [](Bench& bench) { return visual(bench.details, "useTypedButton") && visual(bench.details, "dropTypedButton"); };
	// A Command's arguments, put in again and sent.
	{
		Bench bench;
		bench.pick("control/Start");
		bench.type("rate", "2000");
		bench.type("times", "7");
		batch(bench);
		check("the arguments are offered", bench.status() == QStringLiteral("Typed and not sent: (2000, 7) \u00b7 something else has changed the device since") && offers(bench) && !bench.provider->canExecute() && bench.provider->selectionRequiresDiscard(), bench);
		// All of it is read at every width, and both links are there.
		for (const int width : {320, 480, 900}) {
			bench.window->resize(width, 900);
			calm(bench.window);
			auto* line = visual(bench.details, "endpointStatusLine");
			auto* last = visual(bench.details, "dropTypedButton");
			const double right = last ? last->mapToScene(QPointF(last->width(), 0)).x() : 1e9;
			std::printf("  %d px: %d lines%s, the last link ends at %.0f\n", width, line->property("lineCount").toInt(), line->property("truncated").toBool() ? ", CUT" : "", right);
			wrong += line->property("truncated").toBool() || right > width || !offers(bench);
			// The sign, the first line of the words and the links stand on one line.
			const auto middle = [](const QQuickItem* item, double height) { return item ? item->mapToScene(QPointF(0, height / 2)).y() : -1e9; };
			const double words = middle(line, line->property("contentHeight").toDouble() / line->property("lineCount").toInt());
			const auto* sign = visual(bench.details, "endpointStatusGlyph");
			const double off = sign ? middle(sign, sign->height()) - words : 1e9, link = last ? middle(last, last->height()) - words : 1e9;
			std::printf("  the sign is %.1f px under the middle of the first line, the links %.1f px\n", off, link);
			wrong += std::abs(off) > 1 || std::abs(link) > 1;
			if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
				bench.window->grabWindow().save(shots + QStringLiteral("/typed-%1.png").arg(width));
		}
		// Another change meanwhile takes nothing of it.
		batch(bench);
		check("and after another change", bench.status().contains(QStringLiteral("(2000, 7)")), bench);
		check("put in", push(bench, "useTypedButton") && editor(bench, "rate") == QStringLiteral("2000") && editor(bench, "times") == QStringLiteral("7") && !offers(bench) && bench.provider->canExecute() && logged(bench).filter(QStringLiteral("not sent")).isEmpty(), bench);
		check("sent", push(bench, "executeButton") && starts == 1 && startedAt == 2000, bench);
		// It went out: something else that changes the device offers nothing of it.
		batch(bench);
		check("nothing of what was sent", !offers(bench) && !bench.status().contains(QStringLiteral("not sent")), bench);
	}
	// Left out: in the Log, once, and the Command is as it starts.
	{
		Bench bench;
		bench.pick("control/Start");
		bench.type("rate", "2000");
		batch(bench);
		check("left out", push(bench, "dropTypedButton") && !offers(bench) && editor(bench, "rate") == QStringLiteral("0") && bench.provider->canExecute() && logged(bench).filter(QStringLiteral("(2000, 0)")).size() == 1 &&
		                      logged(bench).filter(QStringLiteral("typed and not sent")).size() == 1 && !bench.provider->selectionRequiresDiscard(), bench);
	}
	// Something else is picked: in the Log.
	{
		Bench bench;
		bench.pick("control/Scale");
		bench.type("value", "3");
		batch(bench);
		check("a Service's", bench.status().startsWith(QStringLiteral("Typed and not sent: (3, 0)")) && offers(bench), bench);
		bench.pick("control/Start");
		check("another one is picked", logged(bench).filter(QStringLiteral("typed and not sent")).filter(QStringLiteral("(3, 0)")).size() == 1 && !offers(bench), bench);
	}
	// A Field's edit is not what was read: it says so, waits for the next read and is applied after that.
	{
		Bench bench;
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		batch(bench);
		check("an edit", bench.status().startsWith(QStringLiteral("Edited, not applied \u00b7 1 change \u00b7 something else has changed the device since")) && bench.text("gain", Note) == QStringLiteral("Not applied \u00b7 last read 1.5") && bench.at("gain", Unsent).toBool() &&
		                     bench.text("enabled") == QStringLiteral("true") && bench.provider->editing() && !bench.provider->canApply() && !bench.pressable("applyButton") && bench.pressable("refreshButton"), bench);
		config.enabled = false;
		check("read again", push(bench, "refreshButton") && editor(bench, "gain") == QStringLiteral("4.25") && editor(bench, "enabled") == QStringLiteral("false") && bench.text("gain", Note) == QStringLiteral("Not applied \u00b7 device holds 1.5") && bench.status() == QStringLiteral("Edited, not applied \u00b7 1 change"), bench);
		check("applied", push(bench, "applyButton") && config.gain == 4.25F && !config.enabled, bench);
	}
	// A cell that is open with what is no value stays open too, and what is said as it is left is of what was typed.
	for (const bool field : {true, false}) {
		Bench bench;
		bench.pick(field ? "control/Setpoint" : "control/Start");
		auto* cell = bench.openCell(field ? "" : "times");
		bench.keys(field ? "70000" : "300");
		batch(bench);
		check(field ? "no value in an open cell" : "nor in a Command's", cell->property("open").toBool() && cell->property("invalid").toBool() && !offers(bench) && !bench.pressable(field ? "applyButton" : "executeButton"), bench);
		QTest::keyClick(bench.window, Qt::Key_Tab);
		bench.settle();
		check("and left", bench.shows(field ? QStringLiteral("Not changed: \u201c70000\u201d") : QStringLiteral("Not changed: \u201c300\u201d")) && !offers(bench) && !bench.status().contains(QStringLiteral("not applied")) &&
		                      bench.text(field ? "" : "times", ux::ValueModel::EditorTextRole) == (field ? QStringLiteral("2500") : QStringLiteral("0")) && (!field || !bench.provider->editing()), bench);
	}
	// And where a program picks something else, asking nobody, the Log has it.
	{
		Bench bench;
		bench.pick("device/Config");
		bench.type("gain", "4.5");
		batch(bench);
		bench.pick("control/Start");
		check("an edit that is left", logged(bench).filter(QStringLiteral("typed and not sent")).filter(QStringLiteral("device/Config.gain = 4.5")).size() == 1 && !offers(bench), bench);
	}
	// The same Command again, by a program: not sent as it starts over what was typed, until that is left out.
	{
		Bench bench;
		bench.pick("control/Start");
		bench.type("rate", "2000");
		batch(bench);
		bench.pick("control/Start");
		const auto before = starts;
		check("the same one again", !bench.provider->executeCommand() && starts == before, bench);
		CHECK(bench.provider->dropTyped() && bench.provider->executeCommand());
		bench.settle();
		check("as it starts", starts == before + 1 && startedAt == 0, bench);
	}
	{
		Bench bench;
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		batch(bench);
		bench.provider->cancelEdit();
		calm(bench.window);
		check("an edit cancelled", bench.text("gain") == QStringLiteral("1.5") && !bench.provider->editing() && !bench.at("gain", Unsent).toBool(), bench);
	}
	// An edit that was begun and in which nothing was typed is none.
	{
		Bench bench;
		bench.pick("device/Config");
		CHECK(bench.provider->beginEdit());
		batch(bench);
		check("nothing typed", says(bench.status(), "Read # \u00b7 the device may have changed since") && !bench.provider->editing() && bench.text("gain") == QStringLiteral("1.5"), bench);
	}
	// Over a break with the same device the arguments are back as they were typed.
	{
		Bench bench;
		bench.pick("control/Start");
		bench.type("rate", "2000");
		batch(bench);
		bench.cut();
		bench.open(bench.address);
		check("after a break, too", editor(bench, "rate") == QStringLiteral("2000") && !offers(bench), bench);
	}
	// What a break had left waiting and what was typed since are one line, and one line in the Log.
	{
		Bench bench(nullptr);
		bench.pick("control/Start");
		bench.type("rate", "2000");
		bench.cut();
		bench.open(bench.address);
		bench.provider->setAllowMutations(true);
		bench.type("times", "7");
		batch(bench);
		check("both in one line", bench.status() == QStringLiteral("Typed before the break: (2000, 7) \u00b7 this device does not say which one it is") && offers(bench), bench);
		check("both put in", push(bench, "useTypedButton") && editor(bench, "rate") == QStringLiteral("2000") && editor(bench, "times") == QStringLiteral("7"), bench);
	}
	CHECK(wrong == 0);
}

// The line of Details, what Problems keeps account of and what a question asks are of one thing and say one thing of it:
// over a break with a device that does not say which one it is, which is where they could differ. And there is a no.
void typedOn();
void oneStory()
{
	unsigned wrong = 0;
	const auto push = [](Bench& bench, const char* name) {
		auto* button = visual(bench.details, name);
		if (!button || !button->isVisible())
			return false;
		QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
		bench.settle();
		return true;
	};
	const auto problems = [](Bench& bench) {
		QStringList out;
		auto* model = bench.session->log()->problems();
		for (int row = 0; row < model->rowCount(); ++row)
			out << model->index(row, 0).data(ux::ProblemsModel::TextRole).toString();
		return out;
	};
	const auto check = [&](const char* what, bool right, Bench& bench) {
		std::printf("%s %s: \"%s\"; Problems: %s\n", right ? "ok " : "BAD", what, qPrintable(bench.status()), qPrintable(problems(bench).join(QStringLiteral(" | "))));
		wrong += !right;
	};
	// A Command that may have run.
	{
		Bench bench(nullptr);
		bench.pick("control/Start");
		bench.type("rate", "2000");
		onCall = bench.cutter();
		CHECK(bench.provider->executeCommand());
		bench.gone();
		onCall = {};
		bench.open(bench.address);
		check("a Command without an answer", says(bench.status(), "Unknown: sent #, no answer. The device may have executed it \u00b7 this device does not say which one it is") && problems(bench).size() == 1 &&
		                                         problems(bench)[0].contains(QStringLiteral("control/Start (2000, 0), the reply was lost, and it may have run")), bench);
		bench.provider->setAllowMutations(true);
		bench.type("rate", "2000");
		CHECK(bench.provider->executeCommand());
		bench.settle();
		check("sent again", bench.status().startsWith(QStringLiteral("Executed")) && problems(bench).isEmpty(), bench);
	}
	// A write that arrived: there is nothing to put in, and nobody says that it did not arrive.
	{
		Bench bench(nullptr);
		bench.pick("control/Setpoint");
		bench.type("", "2000");
		onWrite = bench.cutter();
		CHECK(bench.provider->apply());
		bench.gone();
		onWrite = {};
		bench.open(bench.address);
		check("a write the device holds", says(bench.status(), "Sent # before the break, no answer: 2000 \u00b7 this device holds it, and does not say which one it is") && !visual(bench.details, "useTypedButton") &&
		                                      visual(bench.details, "dropTypedButton"), bench);
		check("left out", push(bench, "dropTypedButton") && says(bench.status(), "Read #*") && bench.text("") == QStringLiteral("2000"), bench);
	}
	// One that did not arrive: put in or left out.
	for (const bool puts : {true, false}) {
		Bench bench(nullptr);
		bench.pick("control/Setpoint");
		bench.type("", "2000");
		bench.cut();
		bench.open(bench.address);
		bench.provider->setAllowMutations(true);
		calm(bench.window);
		const auto* name = puts ? "useTypedButton" : "dropTypedButton";
		check(name, push(bench, name) && bench.text("", ux::ValueModel::EditorTextRole) == (puts ? QStringLiteral("2000") : QStringLiteral("1000")) && bench.provider->editing() == puts && !visual(bench.details, "dropTypedButton") &&
		                logged(bench).filter(QStringLiteral("= 2000")).size() == (puts ? 0 : 1) && writes == 0, bench);
	}
	CHECK(wrong == 0);
}

// While somebody types a number something else changes the device, again and again: the cell stays open and takes every key, and what
// the device holds now is said beside it. What is sent in the end is what was typed, over what the device holds. What stands in an
// open cell is the person's, also where the device's value goes through it; and Enter leaves the cell, whatever others do.
void typedOn()
{
	unsigned wrong = 0;
	const auto batch = [](Bench& bench, const char* what) {
		auto& provider = *bench.provider;
		CHECK(await([&] { return provider.batchSupported() && !provider.busy(); }));
		(void)provider.clearBatch();
		CHECK(provider.addBatchPaths({QLatin1String(what)}).value(QStringLiteral("refused")).toList().isEmpty());
		const auto before = writes;
		CHECK(provider.executeBatch() && await([&] { return !provider.batchPending() && writes == before + 1; }));
	};
	const auto textOf = [](QQuickItem* cell) {
		auto* input = visual(cell, "scalarEditor");
		return input ? input->property("text").toString() : QStringLiteral("(no editor)");
	};
	const auto check = [&](const char* what, bool right, Bench& bench, QQuickItem* cell = nullptr) {
		std::printf("%s %s: \"%s\"%s\n", right ? "ok " : "BAD", what, qPrintable(bench.status()), cell ? qPrintable(QStringLiteral(", open %1, \"%2\", beside it \"%3\"").arg(cell->property("open").toBool()).arg(textOf(cell), cell->property("besideWords").toString())) : "");
		wrong += !right;
	};
	// A number, and with each of its digits another write to the same Field.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("control/Setpoint");
		auto* cell = bench.openCell("");
		bench.keys("12");
		batch(bench, "control/Setpoint = 2500");
		bench.settle();
		check("half a number", cell->property("open").toBool() && textOf(cell) == QStringLiteral("12"), bench, cell);
		check("what the device holds now is beside it", bench.shows(QStringLiteral("device holds 2500 Hz")), bench);
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			for (const int width : {320, 480, 900}) {
				bench.window->resize(width, 900);
				calm(bench.window);
				bench.window->grabWindow().save(shots + QStringLiteral("/typed-on-%1.png").arg(width));
			}
		batch(bench, "control/Setpoint = 2600");
		bench.keys("3");
		batch(bench, "control/Setpoint = 2700");
		bench.keys("4");
		bench.settle();
		check("the whole of it", cell->property("open").toBool() && textOf(cell) == QStringLiteral("1234") && bench.shows(QStringLiteral("device holds 2700 Hz")), bench, cell);
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		check("kept", !cell->property("open").toBool() && bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("1234") && bench.provider->canApply(), bench);
		const auto before = writes;
		CHECK(bench.provider->apply());
		bench.settle();
		check("applied", writes == before + 1 && bench.text("") == QStringLiteral("1234"), bench);
	}
	// A value of a struct: the others are what the device holds now, also in what is sent.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("device/Config");
		auto* cell = bench.openCell("gain");
		bench.keys("4.");
		config.enabled = false;
		config.gain = 9;
		batch(bench, "control/Setpoint = 2500");
		bench.keys("25");
		bench.settle();
		check("in a struct", cell->property("open").toBool() && textOf(cell) == QStringLiteral("4.25") && bench.text("enabled") == QStringLiteral("false") && bench.shows(QStringLiteral("device holds 9")), bench, cell);
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		CHECK(bench.provider->apply());
		bench.settle();
		check("sent over what it holds", config.gain == 4.25F && !config.enabled, bench);
	}
	// What was edited before stands while the next one is typed, also where the device comes to it and goes on.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("device/Config");
		bench.type("enabled", "false");
		(void)bench.openCell("gain");
		bench.keys("4.");
		for (const bool enabled : {false, true, false, true}) {
			config.enabled = enabled;
			batch(bench, "control/Setpoint = 2500");
			bench.settle();
		}
		bench.keys("25");
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		check("an edit before it", bench.text("enabled", ux::ValueModel::EditorTextRole) == QStringLiteral("false") && bench.at("enabled", Unsent).toBool() && bench.status() == QStringLiteral("Edited, not applied \u00b7 2 changes"), bench);
	}
	// An element of an array, eight to a line: the same.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("device/Steps");
		QQuickItem* third = nullptr;
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
			if (item->isVisible() && item->objectName() == QStringLiteral("gridCell") && item->property("index").toInt() == 3)
				third = item;
			for (auto* child : item->childItems())
				look(child);
		};
		CHECK(await([&] { look(bench.details); return third != nullptr; }));
		QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, third->mapToScene(QPointF(third->width() / 2, 8)).toPoint());
		QQuickItem* cell = nullptr;
		CHECK(await([&] { return (cell = visual(bench.details, "gridCellEditor")) && cell->property("open").toBool(); }, 1000));
		bench.keys("12");
		for (const int held : {11, 12, 13}) {
			steps[3] = std::uint16_t(held);
			steps[4] = std::uint16_t(held * 2);
			batch(bench, "control/Setpoint = 2500");
			bench.settle();
		}
		check("in an array", cell->property("open").toBool() && textOf(cell) == QStringLiteral("12") && bench.shows(QStringLiteral("The device holds 13")) && bench.text("[4]", ux::ValueModel::EditorTextRole) == QStringLiteral("26"), bench, cell);
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		check("and kept there", !cell->property("open").toBool() && bench.text("[3]", ux::ValueModel::EditorTextRole) == QStringLiteral("12") && bench.provider->canApply(), bench);
	}
	// A program that writes all the time, and as fast as it can: no key is lost, and the last it wrote is what stands beside it.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		auto& other = *bench.session->newProvider();
		other.setAllowMutations(true);
		CHECK(await([&] { return other.batchSupported(); }) && other.addBatchPaths({QStringLiteral("control/Setpoint = 3000")}).value(QStringLiteral("refused")).toList().isEmpty());
		bench.pick("control/Setpoint");
		auto* cell = bench.openCell("");
		const auto before = writes;
		QTimer all;
		QObject::connect(&all, &QTimer::timeout, &all, [&] {
			if (!other.batchPending())
				(void)other.executeBatch();
		});
		all.start(0);
		bool stays = true;
		for (const char* key : {"1", "2", "3", "4", "5"}) {
			bench.keys(key);
			// By the count and not by the clock: on a busy computer a write takes its time.
			const auto had = writes;
			CHECK(await([&] { return writes >= had + 5; }));
			stays = stays && cell->property("open").toBool();
		}
		all.stop();
		CHECK(await([&] { return !other.batchPending(); }));
		bench.settle();
		std::printf("  %u writes of another panel meanwhile\n", writes - before);
		check("under many writes", stays && writes > before + 20 && textOf(cell) == QStringLiteral("12345") && bench.shows(QStringLiteral("device holds 3000 Hz")), bench, cell);
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		check("and kept", bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("12345") && bench.provider->canApply(), bench);
	}
	// The device's value comes to what is typed and goes on, one step at a time, and back: what is typed stands, and the line has each.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("control/Setpoint");
		auto* cell = bench.openCell("");
		bench.keys("2500");
		for (const char* step : {"2498", "2499", "2500", "2501", "2502", "2500", "3000", "2500"}) {
			batch(bench, qPrintable(QStringLiteral("control/Setpoint = ") + QLatin1String(step)));
			bench.settle();
			check(step, cell->property("open").toBool() && textOf(cell) == QStringLiteral("2500") && cell->property("besideWords") == QStringLiteral("The device holds %1 Hz").arg(QLatin1String(step)) &&
			                bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("2500"), bench, cell);
		}
		// Equal as Enter is pressed is equal: nothing to send.
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		check("the same as the device", !cell->property("open").toBool() && bench.text("") == QStringLiteral("2500") && !bench.provider->editing(), bench);
		(void)bench.openCell("");
		bench.keys("2600");
		batch(bench, "control/Setpoint = 2600");
		batch(bench, "control/Setpoint = 2700");
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		check("gone through it", bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("2600") && bench.provider->canApply(), bench);
		const bool applied = bench.provider->apply();
		bench.settle();
		check("and sent", applied && setpoint == 2600, bench);
	}
	// Escape leaves what the device holds, also where that has gone through what was typed.
	for (const char* last : {"2500", "2700"}) {
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("control/Setpoint");
		auto* cell = bench.openCell("");
		bench.keys("2500");
		batch(bench, "control/Setpoint = 2500");
		bench.settle();
		if (setpoint != QString::fromLatin1(last).toUInt())
			batch(bench, qPrintable(QStringLiteral("control/Setpoint = ") + QLatin1String(last)));
		bench.settle();
		QTest::keyClick(bench.window, Qt::Key_Escape);
		bench.settle();
		check("Escape over it", !cell->property("open").toBool() && bench.text("") == QLatin1String(last) && !bench.provider->editing(), bench);
	}
	// It was edited before the cell was opened: Escape puts that back, and not what the device holds.
	for (const bool typed : {true, false}) {
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("device/Config");
		bench.type("gain", "4.25");
		auto* cell = bench.openCell("gain");
		if (typed)
			bench.keys("5");
		config.gain = 9;
		batch(bench, "control/Setpoint = 2500");
		bench.settle();
		QTest::keyClick(bench.window, Qt::Key_Escape);
		bench.settle();
		check("Escape to the edit before", !cell->property("open").toBool() && bench.text("gain", ux::ValueModel::EditorTextRole) == QStringLiteral("4.25") && bench.at("gain", Unsent).toBool() && bench.provider->canApply(), bench);
	}
	// The bar of an open list goes with the value, as what nobody has typed yet does, until somebody moves it.
	for (const char* member : {"enabled", "mode"}) {
		for (const bool moved : {false, true}) {
			Bench bench;
			bench.provider->setAllowMutations(true);
			bench.pick("device/Config");
			const bool flag = QLatin1String(member) == QLatin1String("enabled");
			auto* cell = bench.openCell(member);
			auto* list = visual(cell, "valueChoice");
			CHECK(list && await([&] { return list->property("popup").value<QObject*>()->property("opened").toBool(); }, 2000));
			const auto was = list->property("highlightedIndex").toInt();
			if (moved)
				QTest::keyClick(bench.window, flag ? Qt::Key_Up : Qt::Key_Down);
			const auto bar = list->property("highlightedIndex").toInt();
			CHECK((bar != was) == moved);
			config.enabled = false;
			config.mode = Mode::Run;
			batch(bench, "control/Setpoint = 2500");
			bench.settle();
			if (moved) { // ... and back: the other one is what was chosen
				config = {};
				batch(bench, "control/Setpoint = 2600");
				bench.settle();
			}
			const auto now = list->property("highlightedIndex").toInt();
			std::printf("  %s: the bar was on %d, went to %d, is on %d; the value is on %d\n", member, was, bar, now, list->property("currentIndex").toInt());
			QTest::keyClick(bench.window, Qt::Key_Return);
			bench.settle();
			const auto wanted = flag ? QStringLiteral("false") : QStringLiteral("1");
			check(moved ? "the bar where somebody put it" : "the bar that nobody moved", !cell->property("open").toBool() && now == (moved ? bar : list->property("currentIndex").toInt()) && bench.text(member, ux::ValueModel::EditorTextRole) == wanted && bench.provider->editing() == moved, bench);
		}
	}
	// A code without a name gets a row of its own in the list, and the bar stands on that.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("device/Config");
		auto* cell = bench.openCell("mode");
		auto* list = visual(cell, "valueChoice");
		for (const int code : {7, 1, 9}) {
			config.mode = Mode(code);
			batch(bench, "control/Setpoint = 2500");
			bench.settle();
			check("the bar on a code", list && list->property("highlightedIndex").toInt() == list->property("currentIndex").toInt() && list->property("currentText").toString().contains(QStringLiteral("(%1)").arg(code)), bench);
		}
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		check("and kept", !cell->property("open").toBool() && bench.text("mode", ux::ValueModel::EditorTextRole) == QStringLiteral("9") && !bench.provider->editing(), bench);
	}
	// A value that goes between 0 and 1, in a struct.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		config.gain = 0;
		bench.pick("device/Config");
		auto* cell = bench.openCell("gain");
		bench.keys("1");
		for (int i = 1; i <= 6; ++i) {
			config.gain = float(i % 2);
			batch(bench, "control/Setpoint = 2500");
		}
		bench.settle();
		check("between 0 and 1", cell->property("open").toBool() && textOf(cell) == QStringLiteral("1") && cell->property("besideWords") == QStringLiteral("The device holds 0"), bench, cell);
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		check("is 1", bench.text("gain", ux::ValueModel::EditorTextRole) == QStringLiteral("1") && bench.provider->canApply(), bench);
	}
	// While the value is read again under the cell it takes keys, Enter and Tab, and nothing says that it works. What is no value is
	// said as the cell is left and is no edit; and a connection that ends just then takes none of it.
	for (const char* what : {"Enter", "Tab", "no value", "a cut"}) {
		Bench bench;
		bench.provider->setAllowMutations(true);
		const bool member = QLatin1String(what) == QLatin1String("Tab"), no = QLatin1String(what) == QLatin1String("no value"), cuts = QLatin1String(what) == QLatin1String("a cut");
		const char* path = member ? "gain" : "";
		bench.pick(member ? "device/Config" : "control/Setpoint");
		auto* cell = bench.openCell(path);
		bench.keys("12");
		bool closed = false, offered = true, quiet = false;
		const auto before = reads;
		onRead = [&] {
			onRead = {};
			for (const char* key = no ? "70000" : "34"; *key; ++key)
				QTest::keyClick(bench.window, *key);
			quiet = !bench.status().contains(QStringLiteral("Reading")) && !bench.shows(QStringLiteral("Applying"));
			if (cuts) {
				bench.device.listener.disconnectClient();
				return;
			}
			QTest::keyClick(bench.window, QLatin1String(what) == QLatin1String("Enter") ? Qt::Key_Return : Qt::Key_Tab);
			closed = !cell->property("open").toBool();
			// The one after it is open: a choice of two.
			offered = !member || visual(bench.details, "valueChoice");
		};
		batch(bench, "control/Setpoint = 2500");
		if (cuts)
			bench.gone();
		else
			bench.settle();
		CHECK(reads > before && !onRead);
		const auto role = cuts ? int(ux::ValueModel::ValueRole) : int(ux::ValueModel::EditorTextRole);
		const auto wanted = no ? QStringLiteral("2500") : QStringLiteral("1234");
		const bool words = !no || bench.shows(QStringLiteral("Not changed: \u201c1270000\u201d"));
		check(what, (cuts || closed) && quiet && offered && words && bench.text(path, role) == wanted && bench.provider->editing() == !no, bench, nullptr);
		if (cuts) {
			bench.open(bench.device.listener.port());
			check("and back", bench.text("", ux::ValueModel::EditorTextRole) == QStringLiteral("1234") && bench.provider->editing() && writes == 1, bench);
		}
		if (closed != !cuts || !quiet || !offered || !words)
			std::printf("  closed %d, quiet %d, next %d, words %d, \"%s\"\n", closed, quiet, offered, words, qPrintable(bench.text(path, role)));
	}
	// A program that writes as fast as it can: Enter leaves the cell, what was typed stays, and another is picked.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		auto& other = *bench.session->newProvider();
		other.setAllowMutations(true);
		CHECK(await([&] { return other.batchSupported(); }) && other.addBatchPaths({QStringLiteral("control/Setpoint = 3000")}).value(QStringLiteral("refused")).toList().isEmpty());
		bench.pick("control/Setpoint");
		auto* cell = bench.openCell("");
		QTimer all;
		QObject::connect(&all, &QTimer::timeout, &all, [&] {
			if (!other.batchPending())
				(void)other.executeBatch();
		});
		all.start(0);
		bench.keys("123");
		QTest::qWait(300);
		bench.keys("4");
		QTest::keyClick(bench.window, Qt::Key_Return);
		check("Enter under many writes", !cell->property("open").toBool(), bench, cell);
		QTest::qWait(300);
		check("it stays", bench.text("") == QStringLiteral("1234") && bench.provider->editing() && bench.status().startsWith(QStringLiteral("Edited, not applied \u00b7 1 change")), bench);
		check("and another is picked", await([&] { return bench.provider->selectEndpoint(endpoint(bench.provider->endpoints(), QStringLiteral("device/Config"))); }, 2000), bench);
		all.stop();
		CHECK(await([&] { return !other.batchPending(); }));
	}
	// Opened, and nothing typed: it has the value that the device has now. Escape leaves that.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("control/Setpoint");
		auto* cell = bench.openCell("");
		batch(bench, "control/Setpoint = 2500");
		bench.settle();
		check("nothing typed yet", cell->property("open").toBool() && textOf(cell) == QStringLiteral("2500") && !bench.provider->editing(), bench, cell);
		bench.keys("7");
		bench.settle();
		check("then typed over", textOf(cell) == QStringLiteral("7"), bench, cell);
		batch(bench, "control/Setpoint = 2600");
		bench.settle();
		QTest::keyClick(bench.window, Qt::Key_Escape);
		bench.settle();
		check("Escape", !cell->property("open").toBool() && bench.text("") == QStringLiteral("2600") && !bench.provider->editing(), bench);
	}
	// A Command's argument: none of it is the device's, so it goes on and can be sent, and the line says what happened.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("control/Start");
		bench.type("rate", "2000");
		auto* cell = bench.openCell("times");
		bench.keys("1");
		batch(bench, "control/Setpoint = 2500");
		bench.keys("2");
		bench.settle();
		check("an argument", cell->property("open").toBool() && textOf(cell) == QStringLiteral("12") && bench.status() == QStringLiteral("Not executed yet \u00b7 something else has changed the device since"), bench, cell);
		QTest::keyClick(bench.window, Qt::Key_Return);
		bench.settle();
		CHECK(bench.provider->executeCommand());
		bench.settle();
		check("executed", starts == 1 && startedAt == 2000 && bench.status().startsWith(QStringLiteral("Executed ")), bench);
	}
	// The link ends in the middle of it: closed and kept, as ever.
	{
		Bench bench;
		bench.provider->setAllowMutations(true);
		bench.pick("control/Setpoint");
		bench.openCell("");
		bench.keys("12");
		batch(bench, "control/Setpoint = 2500");
		bench.keys("34");
		bench.cut();
		check("a break", bench.text("") == QStringLiteral("1234") && bench.provider->editing(), bench);
	}
	CHECK(wrong == 0);
}

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	return run("Kept details", application.arguments().value(1), {
	    {"values-stay", valuesStay},         {"a-write-unanswered", writeUnanswered},
	    {"b-edit-waits", editWaits},         {"b-edit-cancelled", editCancelled},
	    {"c-last-read", lastReadNotHeld},    {"d-batch-items", batchItems},
	    {"d-batch-unanswered", batchUnanswered}, {"e-apply-greys", applyGreys},
	    {"editor-open", editorOpen},         {"calls-unanswered", callsUnanswered},
	    {"answer-stays", answerStays},       {"another-device", anotherDevice},
	    {"two-of-one-kind", twoOfOneKind},   {"the-same-one", theSameOne},
	    {"does-not-say", doesNotSay},        {"batch-stays", batchStays},
	    {"the-curve", theCurve},             {"the-curve-not-read", theCurveNotRead},
	    {"breaks-again", breaksAgain},       {"picked-on-connect", pickedOnConnect},
	    {"same-name", sameName},             {"host-swaps", hostSwaps},
	    {"left-in-the-log", leftInTheLog}, {"outdated-by-others", outdatedByOthers},
	    {"one-story", oneStory}, {"typed-on", typedOn},
	    {"old-calls", oldCalls},
	    {"closed-by-hand", closedByHand},    {"a-unanswered-cleared", unansweredCleared}});
}
