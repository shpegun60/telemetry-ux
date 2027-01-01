// Changes that were sent and never answered, the link cut in the middle of the device's work: they stand in Problems
// with whose they are, until that very device is back and the value was read again, or a person puts them away;
// what only a person can judge is asked about before it goes to that device again; and any other device can be
// connected meanwhile, by a person and not by the session itself. Nothing is ever sent again by itself. MIT.
#include "KeptBench.hpp"
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/UX/DeviceNames.hpp>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>

namespace {
const auto Setpoint = QStringLiteral("control/Setpoint");
const auto connectionKey = QStringLiteral("session.connection");

ux::ProblemsModel& problems(Bench& bench)
{
	return *bench.session->log()->problems();
}
// The words of what stands there about a change that was not answered, with its list.
QStringList standing(Bench& bench)
{
	QStringList out;
	auto& all = problems(bench);
	for (const auto& key : all.keys(QStringLiteral("lost:")))
		for (int row = 0; row < all.count(); ++row)
			if (all.index(row).data(ux::ProblemsModel::KeyRole).toString() == key)
				out << (QStringList{all.index(row).data(ux::ProblemsModel::TextRole).toString()} +
				        all.index(row).data(ux::ProblemsModel::DetailRole).toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts))
				           .join(QStringLiteral(" / "));
	return out;
}
QStringList logged(Bench& bench, const QString& part = {})
{
	QStringList out;
	auto* lines = bench.session->log()->lines();
	for (int row = 0; row < lines->rowCount(); ++row)
		if (const auto line = lines->index(row, 0).data(ux::LogModel::LineRole).toString(); line.contains(part))
			out << line;
	return out;
}
// "14:32" in what is said, whatever it is.
QString plain(QString text)
{
	return text.replace(QRegularExpression(QStringLiteral("\\b\\d\\d:\\d\\d\\b(?!\\d)")), QStringLiteral("HH:MM"));
}
bool is(const QStringList& said, const QStringList& wanted)
{
	QStringList now;
	for (const auto& each : said)
		now << plain(each);
	if (now != wanted)
		std::printf("  said \"%s\"\n  want \"%s\"\n", qPrintable(now.join(QStringLiteral("\" \""))), qPrintable(wanted.join(QStringLiteral("\" \""))));
	return now == wanted;
}
QString at(quint16 port)
{
	return QStringLiteral("127.0.0.1:%1").arg(port);
}
void click(Bench& bench, QQuickItem* item)
{
	CHECK(item && item->isVisible() && item->isEnabled());
	QTest::mouseClick(bench.window, Qt::LeftButton, Qt::NoModifier, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
	calm(bench.window);
}
// Execute, Call or Execute Batch is pressed, and what is asked then; "" for nothing.
struct Question {
	Bench& bench;
	QObject* dialog = nullptr;
	Question(Bench& where, QQuickItem* panel, const char* button, const char* name) : bench(where)
	{
		click(bench, visual(panel, button));
		dialog = panel->findChild<QObject*>(QLatin1String(name));
		CHECK(dialog);
	}
	bool open() const { return dialog->property("visible").toBool(); }
	QString words() const { return open() ? plain(dialog->property("words").toString()) : QString{}; }
	void answer(const char* text)
	{
		QQuickItem* pressed = nullptr;
		auto* box = dialog->property("footer").value<QQuickItem*>();
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
			if (item->property("text").toString() == QLatin1String(text) && item->inherits("QQuickButton"))
				pressed = item;
			for (auto* child : item->childItems())
				look(child);
		};
		CHECK(box);
		look(box);
		click(bench, pressed);
		CHECK(await([&] { return !open(); }));
		bench.settle();
	}
};
Question execute(Bench& bench)
{
	bench.provider->setAllowMutations(true);
	calm(bench.window);
	return {bench, bench.details, "executeButton", "detailsRepeatDialog"};
}
// Setpoint = 2000 from Details, its link cut before the answer: the device has it.
void writeCut(Bench& bench)
{
	bench.provider->setAllowMutations(true);
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	onWrite = bench.cutter();
	const auto before = writes;
	CHECK(bench.provider->apply());
	bench.gone();
	onWrite = {};
	CHECK(writes == before + 1);
}
// Start(2000, 0), the same.
void commandCut(Bench& bench)
{
	bench.provider->setAllowMutations(true);
	bench.pick("control/Start");
	bench.type("rate", "2000");
	onCall = bench.cutter();
	CHECK(bench.provider->executeCommand());
	bench.gone();
	onCall = {};
	CHECK(starts == 1);
}

// A write that ran, one that did not, a struct's values, a row's and an element's: each in Problems as
// it is lost, and gone once this very device is back and has said what it holds.
void aWrite()
{
	struct {
		const char* what;
		std::function<void(Bench&)> lose;
		QStringList stands, log;
	} const all[]{
	    {"from Details", writeCut, {QStringLiteral("control/Setpoint = 2000, the reply was lost; it may have been written")},
	     {QStringLiteral("control/Setpoint is 2000 now; 2000 was sent at HH:MM and had no reply")}},
	    {"it did not run", [](Bench& bench) { writeCut(bench); setpoint = 1000; },
	     {QStringLiteral("control/Setpoint = 2000, the reply was lost; it may have been written")},
	     {QStringLiteral("control/Setpoint is 1000 now; 2000 was sent at HH:MM and had no reply")}},
	    {"two values of a struct", [](Bench& bench) {
		     bench.pick("device/Config");
		     bench.type("gain", "2.5");
		     bench.type("enabled", "false");
		     onWrite = bench.cutter();
		     CHECK(bench.provider->apply());
		     bench.gone();
		     onWrite = {};
	     }, {QStringLiteral("device/Config, the reply was lost; it may have been written / device/Config.enabled = false / device/Config.gain = 2.5")},
	     {QStringLiteral("2 values that had no reply at HH:MM were read again")}},
	    {"from a row", [](Bench& bench) {
		     CHECK(bench.provider->addWatchPaths({Setpoint}).value(QStringLiteral("status")) == QStringLiteral("ok"));
		     bench.settle();
		     bench.provider->setAllowMutations(true);
		     onWrite = bench.cutter();
		     CHECK(bench.provider->writeWatch(0, QStringLiteral("2000")));
		     CHECK(await([&] { return writes == 1; }));
		     bench.gone();
		     onWrite = {};
	     }, {QStringLiteral("control/Setpoint = 2000, the reply was lost; it may have been written")},
	     {QStringLiteral("control/Setpoint is 2000 now; 2000 was sent at HH:MM and had no reply")}},
	};
	unsigned wrong = 0;
	for (const auto& [what, lose, stands, log] : all) {
		std::printf("%s\n", what);
		Bench bench;
		const auto head = QStringLiteral("Bench (%1)").arg(at(bench.address));
		lose(bench);
		QStringList here;
		for (const auto& each : stands)
			here << QStringLiteral("%1, HH:MM: %2").arg(head, each);
		CHECK(await([&] { return problems(bench).keys(QStringLiteral("lost:")).size() == 1; }, 2000));
		wrong += !is(standing(bench), here);
		// Said in the Log as it was lost, by its own line and not by a second.
		wrong += logged(bench, QStringLiteral("not confirmed")).size() != 1 || !logged(bench, head).isEmpty();
		const auto before = writes;
		bench.open(bench.address);
		CHECK(await([&] { return standing(bench).isEmpty(); }, 3000));
		QStringList told;
		for (const auto& each : log)
			told << QStringLiteral("%1: %2").arg(head, each);
		wrong += !is(logged(bench, head), told) || writes != before;
	}
	CHECK(wrong == 0);
}

// The elements of a program's own window lose theirs the same way.
void ofElements()
{
	Bench bench;
	const auto head = QStringLiteral("Bench (%1), HH:MM: ").arg(at(bench.address));
	ux::TelemetryField field;
	field.setSession(bench.session);
	field.setPath(Setpoint);
	ux::TelemetryCommand start;
	start.setSession(bench.session);
	start.setPath(QStringLiteral("control/Start"));
	CHECK(await([&] { return field.available() && start.available(); }));
	onWrite = bench.cutter();
	CHECK(field.write(2000));
	bench.gone();
	onWrite = {};
	CHECK(await([&] { return standing(bench).size() == 1; }, 2000));
	CHECK(is(standing(bench), {head + QStringLiteral("control/Setpoint = 2000, the connection ended; it may have been written")}));
	bench.open(bench.address);
	CHECK(await([&] { return standing(bench).isEmpty(); }, 3000) && writes == 1);
	CHECK(await([&] { return start.available(); }));
	onCall = bench.cutter();
	CHECK(start.execute(QVariantMap{{QStringLiteral("rate"), 3.0}, {QStringLiteral("times"), 1}}));
	bench.gone();
	onCall = {};
	CHECK(await([&] { return standing(bench).size() == 1; }, 2000));
	CHECK(is(standing(bench), {head + QStringLiteral("control/Start (3, 1), the reply was lost, and it may have run")}));
	bench.open(bench.address);
	// The panels ask for it as for one of theirs.
	bench.pick("control/Start");
	auto asked = execute(bench);
	CHECK(asked.words() == QStringLiteral("control/Start (3, 1) was sent to Bench (%1) at HH:MM and had no reply: it may have run already. Send it again?").arg(at(bench.address)));
	asked.answer("Cancel");
	CHECK(starts == 1 && standing(bench).size() == 1);
	// A program that sends it itself has decided.
	CHECK(await([&] { return start.available(); }));
	CHECK(start.execute(QVariantMap{{QStringLiteral("rate"), 3.0}, {QStringLiteral("times"), 1}}));
	CHECK(await([&] { return starts == 2 && standing(bench).isEmpty(); }, 3000));
}

// Reading again says nothing of a Command or a Service: they stand, and are asked about before the same goes
// to this device again, and to no other.
void aCall()
{
	for (const bool service : {false, true}) {
		Bench bench;
		const char *path = service ? "control/Scale" : "control/Start", *button = service ? "callServiceButton" : "executeButton";
		const auto& count = service ? calls : starts;
		const auto line = service ? QStringLiteral("control/Scale (2, 3)") : QStringLiteral("control/Start (2000, 0)");
		const auto where = QStringLiteral("Bench (%1)").arg(at(bench.address));
		if (service) {
			bench.pick(path);
			bench.type("value", "2");
			bench.type("factor", "3");
			onCall = bench.cutter();
			CHECK(bench.provider->callService());
			bench.gone();
			onCall = {};
		} else {
			commandCut(bench);
		}
		const QStringList stands{QStringLiteral("%1, HH:MM: %2, the reply was lost, and it may have run").arg(where, line)};
		CHECK(is(standing(bench), stands));
		Device<model> second("KEPT-0002", "Second");
		bench.open(second.listener.port());
		CHECK(is(standing(bench), stands));
		bench.provider->setAllowMutations(true);
		bench.pick(path);
		CHECK((Question{bench, bench.details, button, "detailsRepeatDialog"}.words().isEmpty()));
		bench.settle();
		CHECK(count == 2 && is(standing(bench), stands));
		bench.go(bench.address);
		bench.settle();
		CHECK(is(standing(bench), stands) && count == 2);
		bench.pick(path);
		bench.provider->setAllowMutations(true);
		calm(bench.window);
		{
			Question asked{bench, bench.details, button, "detailsRepeatDialog"};
			CHECK(asked.words() == QStringLiteral("%1 was sent to %2 at HH:MM and had no reply: it may have run already. Send it again?").arg(line, where));
			if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
				CHECK(bench.window->grabWindow().save(shots + QStringLiteral("/send-again-%1.png").arg(int(service))));
			asked.answer("Cancel");
			CHECK(count == 2 && is(standing(bench), stands));
		}
		Question asked{bench, bench.details, button, "detailsRepeatDialog"};
		CHECK(asked.open());
		asked.answer("Send again");
		CHECK(count == 3 && standing(bench).isEmpty());
		// Answered this time: nothing is asked any more.
		CHECK((Question{bench, bench.details, button, "detailsRepeatDialog"}.words().isEmpty()));
		bench.settle();
		CHECK(count == 4);
	}
}

// A Batch half done: what of it may have run, in one problem; and a Batch with the same in it asks.
void aBatch()
{
	Bench bench;
	const auto where = QStringLiteral("Bench (%1)").arg(at(bench.address));
	const QStringList lines{QStringLiteral("control/Setpoint = 2000"), QStringLiteral("control/Start rate=5 times=1")};
	CHECK(await([&] { return bench.provider->batchSupported(); }));
	CHECK(bench.provider->addBatchPaths(lines).value(QStringLiteral("refused")).toList().isEmpty());
	bench.provider->setAllowMutations(true);
	onCall = bench.cutter();
	CHECK(bench.provider->executeBatch());
	bench.gone();
	onCall = {};
	CHECK(writes == 1 && starts == 1);
	CHECK(await([&] { return standing(bench).size() == 1; }, 2000));
	const auto stands = standing(bench);
	std::printf("  %s\n", qPrintable(stands.front()));
	CHECK(plain(stands.front()).startsWith(QStringLiteral("%1, HH:MM: 2 items of a Batch had no reply, they may have run / control/Setpoint = 2000 / control/Start ").arg(where)));
	bench.open(bench.address);
	bench.settle();
	CHECK(standing(bench) == stands && writes == 1 && starts == 1);
	bench.provider->setAllowMutations(true);
	CHECK(bench.provider->clearBatch());
	CHECK(await([&] { return bench.provider->batchSupported(); }));
	CHECK(bench.provider->addBatchPaths({lines[1]}).value(QStringLiteral("refused")).toList().isEmpty());
	calm(bench.window);
	{
		Question asked{bench, bench.batch, "executeBatchButton", "batchRepeatDialog"};
		std::printf("  %s\n", qPrintable(asked.words()));
		CHECK(asked.words().startsWith(QStringLiteral("control/Start ")) && asked.words().endsWith(QStringLiteral("had no reply: it may have run already. Send it again?")));
		asked.answer("Send again");
	}
	CHECK(starts == 2 && writes == 1);
	// The write of it is left.
	CHECK(is(standing(bench), {QStringLiteral("%1, HH:MM: control/Setpoint = 2000, the reply was lost, it may have been written").arg(where)}));
}

// Several lost one after the other, and a Batch with all of them: its question names each, the first few of many,
// so that nothing runs twice that nobody was told of.
void theBatchNamesEach()
{
	for (const bool many : {false, true}) {
		Bench bench;
		const auto where = QStringLiteral("Bench (%1)").arg(at(bench.address));
		QStringList lines{QStringLiteral("control/Scale value=2 factor=3"), QStringLiteral("control/Start rate=5 times=1")};
		if (many)
			for (const char* name : {"One", "Two", "Three", "Four", "Five"})
				lines << QStringLiteral("other/") + QLatin1String(name);
		const auto batchOf = [&](const QStringList& items) {
			CHECK(await([&] { return bench.provider->batchSupported(); }));
			bench.provider->setAllowMutations(true);
			CHECK(bench.provider->batchCount() == 0 || bench.provider->clearBatch());
			CHECK(bench.provider->addBatchPaths(items).value(QStringLiteral("refused")).toList().isEmpty());
			calm(bench.window);
		};
		for (const auto& line : std::as_const(lines)) {
			batchOf({line});
			onCall = bench.cutter();
			CHECK(bench.provider->executeBatch());
			bench.gone();
			onCall = {};
			bench.open(bench.address);
			bench.settle();
		}
		CHECK(standing(bench).size() == lines.size() && calls == 1 && starts == 1 && others == (many ? 5U : 0U));
		// A read among them is no worry, and neither is a Command that was never lost.
		batchOf(QStringList{Setpoint} + lines);
		Question asked{bench, bench.batch, "executeBatchButton", "batchRepeatDialog"};
		const auto words = asked.words().split(QLatin1Char('\n'));
		QStringList wanted{QStringLiteral("These were sent and had no reply, so they may have run already:")};
		for (qsizetype one = 0; one < std::min<qsizetype>(5, lines.size()); ++one)
			wanted << QStringLiteral("%1, sent to %2 at HH:MM").arg(lines[one], where);
		if (many)
			wanted << QStringLiteral("and 2 more");
		wanted << QStringLiteral("Send them again?");
		CHECK(is(words, wanted));
		if (const auto shots = qEnvironmentVariable("TELEMETRY_SHOTS"); !shots.isEmpty())
			CHECK(bench.window->grabWindow().save(shots + QStringLiteral("/send-again-batch-%1.png").arg(int(many))));
		asked.answer("Send again");
		CHECK(calls == 2 && starts == 2 && others == (many ? 10U : 0U) && standing(bench).isEmpty());
	}
}

// Sent as the session was connected, as a program does that starts something each time, and the link gone before the
// device had said which one it is: nobody knows more of it than where it was, and an address is no device. The Command is
// asked about; the write stands, whatever is read at that address, until the same is sent again by a person and answered.
void beforeItSaid()
{
	using Identity = qt::ConnectionSession::IdentityState;
	Bench bench;
	const auto where = at(bench.address);
	ux::TelemetryCommand start;
	start.setSession(bench.session);
	start.setPath(QStringLiteral("control/Start"));
	ux::TelemetryField field;
	field.setSession(bench.session);
	field.setPath(Setpoint);
	CHECK(await([&] { return start.available() && field.available(); }));
	const auto atOnce = [&](const std::function<bool()>& send) {
		bench.session->close();
		bench.gone();
		bool sent = false, reading = false;
		const auto told = QObject::connect(bench.session, &ux::TelemetrySession::stateChanged, &start, [&] {
			if (sent || !bench.session->connected())
				return;
			reading = bench.session->connection()->identityState() == Identity::Reading;
			sent = send();
		});
		CHECK(bench.session->open());
		CHECK(await([&] { return sent && !bench.session->connected(); }));
		QObject::disconnect(told);
		bench.gone();
		CHECK(reading && await([&] { return standing(bench).size() == 1; }, 2000));
	};
	onCall = bench.cutter();
	atOnce([&] { return start.execute(QVariantMap{{QStringLiteral("rate"), 3.0}, {QStringLiteral("times"), 1}}); });
	onCall = {};
	const QStringList stands{QStringLiteral("%1, HH:MM: control/Start (3, 1), the reply was lost, and it may have run; the device had not said which one it was").arg(where)};
	CHECK(starts == 1 && is(standing(bench), stands));
	bench.open(bench.address);
	bench.pick("control/Start");
	{
		auto asked = execute(bench);
		CHECK(asked.words() == QStringLiteral("control/Start (3, 1) was sent to %1 at HH:MM and had no reply: it may have run already. Send it again?").arg(where));
		asked.answer("Cancel");
		CHECK(starts == 1 && is(standing(bench), stands));
	}
	{
		auto asked = execute(bench);
		asked.answer("Send again");
	}
	CHECK(starts == 2 && standing(bench).isEmpty());
	onWrite = bench.cutter();
	atOnce([&] { return field.write(2000); });
	onWrite = {};
	const QStringList wrote{QStringLiteral("%1, HH:MM: control/Setpoint = 2000, the connection ended; it may have been written; the device had not said which one it was").arg(where)};
	CHECK(writes == 1 && is(standing(bench), wrote));
	// Another one stands at that address now, and then the first one again: what either holds settles nothing.
	bench.device.listener.close();
	setpoint = 1234;
	{
		Device<model> second("KEPT-0002", "Second", bench.address);
		bench.open(bench.address);
		QTest::qWait(700);
		CHECK(bench.session->deviceName() == QStringLiteral("Second") && is(standing(bench), wrote) && logged(bench, QStringLiteral(" now; ")).isEmpty());
		bench.session->close();
		bench.gone();
	}
	CHECK(bench.device.listener.listen(bench.address));
	bench.open(bench.address);
	QTest::qWait(700);
	CHECK(is(standing(bench), wrote) && logged(bench, QStringLiteral(" now; ")).isEmpty() && writes == 1);
	bench.provider->setAllowMutations(true);
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	click(bench, visual(bench.details, "applyButton"));
	bench.settle();
	CHECK(writes == 2 && standing(bench).isEmpty());
}

// The device has answered, and with that nobody knows whether it was done: nothing of it is in Problems, the words stand
// where it was pressed. The next press there asks, as the Batch does of its own, and on no other device.
void inDoubt()
{
	Bench bench;
	Device<model> second("KEPT-0002", "Second");
	const auto press = [&] {
		bench.pick("other/Stray");
		return execute(bench);
	};
	CHECK(press().words().isEmpty());
	bench.settle();
	CHECK(strays == 1 && bench.status().startsWith(QStringLiteral("Execute not confirmed ")) && standing(bench).isEmpty());
	const auto question = QStringLiteral("other/Stray was sent at HH:MM: the device reported an internal error, and it may have run. Send it again?");
	{
		auto asked = press();
		CHECK(asked.words() == question);
		asked.answer("Cancel");
		CHECK(strays == 1);
	}
	{
		auto asked = press();
		asked.answer("Send again");
	}
	// In doubt once more, it is asked about once more; on another device it is not.
	CHECK(strays == 2 && standing(bench).isEmpty());
	bench.go(second.listener.port());
	CHECK(press().words().isEmpty());
	bench.settle();
	CHECK(strays == 3);
	bench.go(bench.address);
	auto asked = press();
	CHECK(asked.words() == question);
	asked.answer("Cancel");
	CHECK(strays == 3);
}

// A person goes on with any other device, at once; the first one's write stays the first one's.
void anotherOne()
{
	Bench bench;
	writeCut(bench);
	const auto stands = standing(bench);
	CHECK(stands.size() == 1);
	Device<model> second("KEPT-0002", "Second");
	setpoint = 1234;
	bench.open(second.listener.port());
	QTest::qWait(200);
	CHECK(standing(bench) == stands && !problems(bench).has(connectionKey) && writes == 1);
	CHECK(bench.provider->selection().isEmpty() && !bench.shows(QStringLiteral("2000")));
	bench.go(bench.address);
	CHECK(await([&] { return standing(bench).isEmpty(); }, 3000));
	CHECK(logged(bench, QStringLiteral("control/Setpoint is 1234 now; 2000 was sent")).size() == 1 && writes == 1);
	// Of another one with the same name it is told apart by its ID.
	writeCut(bench);
	Device<model> twin("KEPT-0003", "Bench");
	bench.open(twin.listener.port());
	CHECK(is(standing(bench), {QStringLiteral("Bench (KEPT-0001, %1), HH:MM: control/Setpoint = 2000, the reply was lost; it may have been written").arg(at(bench.address))}));
}

// A person calls the boards otherwise meanwhile, here or in another program. A line that stays is of a device and not of a
// name: it is called as that is called now, and where another one has its name by then, its ID stands beside it.
void calledOtherwise()
{
	QTemporaryDir folder;
	auto& names = ux::DeviceNames::instance();
	names.setFile(folder.filePath(QStringLiteral("device-names.json")));
	const auto done = qScopeGuard([&] { names.setFile({}); });
	const auto first = QStringLiteral("KEPT-0001"), second = QStringLiteral("KEPT-0003"), odd = QStringLiteral("Pump %1 %2 %3");
	const auto calls = [&](const QString& id, const QString& name) {
		if (const auto why = names.setName(id, name); !why.isEmpty())
			std::printf("  %s\n", qPrintable(why));
		return names.name(id) == name;
	};
	// Whose the one line is.
	const auto whose = [](Bench& bench) {
		const auto said = standing(bench);
		return said.size() == 1 ? plain(said.front()).section(QStringLiteral(", HH:MM: "), 0, 0) : QStringLiteral("%1 lines").arg(said.size());
	};
	const auto is = [](const QString& said, const QString& wanted) {
		if (said != wanted)
			std::printf("  said \"%s\"\n  want \"%s\"\n", qPrintable(said), qPrintable(wanted));
		return said == wanted;
	};
	{
		Bench bench;
		const auto where = at(bench.address);
		CHECK(calls(first, QStringLiteral("Pump 3")));
		commandCut(bench);
		CHECK(is(whose(bench), QStringLiteral("Pump 3 (%1)").arg(where)));
		const auto log = logged(bench);
		// While it is away.
		CHECK(calls(first, QStringLiteral("Pump 4")) && is(whose(bench), QStringLiteral("Pump 4 (%1)").arg(where)) && logged(bench) == log);
		// The two names were the wrong way round: the other one is Pump 3, and nothing here speaks of that.
		Device<model> twin("KEPT-0003", "Bench");
		bench.open(twin.listener.port());
		CHECK(calls(second, QStringLiteral("Pump 3")) && bench.session->shownName() == QStringLiteral("Pump 3") && is(whose(bench), QStringLiteral("Pump 4 (%1)").arg(where)));
		// The same name while that one is here.
		const auto sure = QStringLiteral("%1 (KEPT-0001, %2)");
		CHECK(calls(second, QStringLiteral("Pump 4")) && is(whose(bench), sure.arg(QStringLiteral("Pump 4"), where)));
		CHECK(calls(second, {}) && calls(first, odd) && is(whose(bench), sure.arg(odd, where)));
		bench.go(bench.address);
		bench.pick("control/Start");
		auto asked = execute(bench);
		CHECK(is(asked.words(), QStringLiteral("control/Start (2000, 0) was sent to %1 at HH:MM and had no reply: it may have run already. Send it again?").arg(sure.arg(odd, where))));
		asked.answer("Cancel");
		// And its own, where it says another one itself.
		CHECK(calls(first, {}) && bench.device.identity.set("KEPT-0001", "Bench 2", "Test device", "1.0"));
		bench.go(bench.address);
		CHECK(is(whose(bench), sure.arg(QStringLiteral("Bench 2"), where)) && starts == 1);
	}
	{
		Bench bench;
		CHECK(calls(first, odd) && await([&] { return bench.provider->batchSupported(); }));
		CHECK(bench.provider->addBatchPaths({QStringLiteral("control/Setpoint = 2000"), QStringLiteral("control/Start rate=5 times=1")}).value(QStringLiteral("refused")).toList().isEmpty());
		bench.provider->setAllowMutations(true);
		onCall = bench.cutter();
		CHECK(bench.provider->executeBatch());
		bench.gone();
		onCall = {};
		CHECK(await([&] { return standing(bench).size() == 1; }, 2000));
		CHECK(is(plain(standing(bench).front()).section(QStringLiteral(" / "), 0, 0), QStringLiteral("%1 (%2), HH:MM: 2 items of a Batch had no reply, they may have run").arg(odd, at(bench.address))));
	}
	{
		// What is looked for.
		Bench bench;
		CHECK(calls(first, QStringLiteral("Pump 3")));
		bench.cut();
		bench.session->setReconnectInterval(60000);
		CHECK(is(bench.session->lookingFor(), QStringLiteral("Pump 3 on %1").arg(at(bench.address))));
		int told = 0;
		QObject::connect(bench.session, &ux::TelemetrySession::stateChanged, bench.window, [&] { ++told; });
		CHECK(calls(first, QStringLiteral("Pump 4")) && is(bench.session->lookingFor(), QStringLiteral("Pump 4 on %1").arg(at(bench.address))) && told == 1);
	}
}

// What tries again by itself goes where the connection was, and says so when it is sent elsewhere. Which device is
// there it does not say: nobody has looked.
void byItself()
{
	Bench bench;
	Device<model> second("KEPT-0002", "Second");
	bench.session->setReconnectInterval(50);
	onWrite = bench.cutter();
	bench.pick("control/Setpoint");
	bench.type("", "2000");
	CHECK(bench.provider->apply());
	CHECK(await([&] { return writes == 1; }));
	onWrite = {};
	bench.device.listener.close();
	bench.session->setPort(int(second.listener.port()));
	const auto words = QStringLiteral("This is not where the connection was that broke off. To connect here, press Connect.");
	CHECK(await([&] { return bench.session->problem() == words; }, 5000));
	QTest::qWait(300);
	CHECK(!bench.session->connected() && bench.session->trying() && bench.session->connection()->recoveryRequired());
	CHECK(is(QStringList{problems(bench).first().value(QStringLiteral("text")).toString()}, {words + QStringLiteral(" Trying again every 0.05 s.")}));
	// And the press that takes it.
	CHECK(problems(bench).first().value(QStringLiteral("fix")) == QStringLiteral("Connect again"));
	problems(bench).fix(connectionKey);
	bench.connected();
	CHECK(bench.session->deviceName() == QStringLiteral("Second") && writes == 1 && standing(bench).size() == 1);
}

// Put away: no line in the Log, no question any more.
void putAway()
{
	Bench bench;
	commandCut(bench);
	const auto keys = problems(bench).keys(QStringLiteral("lost:"));
	CHECK(keys.size() == 1);
	const auto lines = logged(bench).size();
	for (int row = 0; row < problems(bench).count(); ++row)
		if (problems(bench).index(row).data(ux::ProblemsModel::KeyRole).toString() == keys.front())
			CHECK(problems(bench).index(row).data(ux::ProblemsModel::FixRole).toString() == QStringLiteral("Put away"));
	problems(bench).fix(keys.front());
	CHECK(standing(bench).isEmpty() && logged(bench).size() == lines);
	bench.open(bench.address);
	bench.pick("control/Start");
	CHECK(execute(bench).words().isEmpty());
	bench.settle();
	CHECK(starts == 2);
}

// A device that does not say which one it is may be the same and may not: nothing is taken for settled,
// and the question is asked.
void doesNotSay()
{
	Bench bench(nullptr);
	const auto where = at(bench.address);
	writeCut(bench);
	const QStringList stands{QStringLiteral("%1, HH:MM: control/Setpoint = 2000, the reply was lost; it may have been written").arg(where)};
	CHECK(is(standing(bench), stands));
	bench.open(bench.address);
	QTest::qWait(700);
	CHECK(is(standing(bench), stands));
	commandCut(bench);
	CHECK(standing(bench).size() == 2);
	bench.open(bench.address);
	bench.pick("control/Start");
	auto asked = execute(bench);
	CHECK(asked.words() == QStringLiteral("control/Start (2000, 0) was sent to %1 at HH:MM and had no reply: it may have run already. Send it again?").arg(where));
	asked.answer("Cancel");
	CHECK(starts == 1);
	// Sent again by a person's word and answered, it is not asked about any more. The write still stands: nobody
	// can say that it was read again.
	for (const bool again : {true, false, false}) {
		const auto before = starts;
		auto question = execute(bench);
		CHECK(question.open() == again);
		if (again)
			question.answer("Send again");
		bench.settle();
		CHECK(starts == before + 1 && is(standing(bench), stands));
	}
}

// A read that was lost is nobody's worry.
void aRead()
{
	Bench bench;
	onRead = bench.cutter();
	bench.provider->selectEndpoint(endpoint(bench.provider->endpoints(), Setpoint));
	bench.gone();
	onRead = {};
	QTest::qWait(100);
	CHECK(standing(bench).isEmpty() && reads > 0);
	CHECK(problems(bench).has(connectionKey));
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	return run("Unanswered", application.arguments().value(1), {
	    {"a-write", aWrite},           {"of-elements", ofElements}, {"a-call", aCall},
	    {"batch-names-each", theBatchNamesEach}, {"before-it-said", beforeItSaid}, {"in-doubt", inDoubt},
	    {"a-batch", aBatch},           {"another-one", anotherOne}, {"called-otherwise", calledOtherwise}, {"by-itself", byItself},
	    {"put-away", putAway},         {"does-not-say", doesNotSay}, {"a-read", aRead}});
}
