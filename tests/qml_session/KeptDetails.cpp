// What Details and the Batch keep when the link ends, and say about it (DE-5):
// real devices in this process, a real session made in QML, both panels. The
// link is cut under a value read, an edit, an open editor, a write, a Command,
// a Service and a Batch; then the same device comes back, or another one does.
// Every scenario runs by itself and says its name, so one run tells all that
// fail; a name as the argument runs that one alone. MIT.
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/UX/DynamicModels.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QRegularExpression>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;

namespace {
unsigned checks = 0, warnings = 0;

struct Failed {};

void check(bool ok, int line, const char* what)
{
	++checks;
	if (!ok) {
		std::printf("  line %d: %s\n", line, what);
		throw Failed{};
	}
}
#define CHECK(...) check(bool(__VA_ARGS__), __LINE__, #__VA_ARGS__)

void messages(QtMsgType type, const QMessageLogContext&, const QString& text)
{
	if (type != QtDebugMsg && type != QtInfoMsg)
		++warnings;
	std::fprintf(stderr, "Qt: %s\n", qPrintable(text));
}

bool await(const std::function<bool()>& done, int milliseconds = 10000)
{
	QElapsedTimer deadline;
	deadline.start();
	while (!done() && deadline.elapsed() < milliseconds)
		QTest::qWait(5);
	return done();
}

// ---- The device ----
enum class Mode : std::uint8_t { Idle, Run };
struct Config {
	float gain = 1.5F;
	bool enabled = true;
	Mode mode = Mode::Idle;
};
struct Start {
	float rate = 0;
	std::uint8_t times = 0;
};
struct Sum {
	float value = 0, factor = 0;
};
struct Answer {
	float result = 0;
};
std::uint32_t setpoint = 1000;
Config config{};
unsigned reads = 0, writes = 0, starts = 0, calls = 0;
// Told in the middle of the device's work, before its answer: one that ends
// the connection leaves an operation done and never answered.
std::function<void()> onRead, onWrite, onCall;

void told(const std::function<void()>& what)
{
	if (const auto one = what)
		one();
}
std::uint32_t getSetpoint() noexcept
{
	++reads;
	told(onRead);
	return setpoint;
}
telemetry::WriteResult setSetpoint(const std::uint32_t& value) noexcept
{
	++writes;
	const bool taken = value != 7777; // for a reason it does not declare
	if (taken)
		setpoint = value;
	told(onWrite);
	return taken ? telemetry::WriteResult::Applied : telemetry::WriteResult::InvalidValue;
}
Config getConfig() noexcept
{
	++reads;
	told(onRead);
	return config;
}
telemetry::WriteResult setConfig(const Config& value) noexcept
{
	++writes;
	config = value;
	told(onWrite);
	return telemetry::WriteResult::Applied;
}
telemetry::CommandResult start(const Start&) noexcept
{
	++starts;
	told(onCall);
	return telemetry::CommandResult::Executed;
}
Answer scale(const Sum& request) noexcept
{
	++calls;
	told(onCall);
	return {request.value * request.factor};
}

constexpr telemetry::Model model{
    telemetry::group("control", telemetry::field<&getSetpoint, &setSetpoint>("Setpoint").unit("Hz").range(1, 50000),
                     telemetry::command<&start>("Start"), telemetry::service<&scale>("Scale")),
    telemetry::group("device", telemetry::field<&getConfig, &setConfig>("Config"))};
// Another device with a Field of the same path and place.
constexpr telemetry::Model strange{
    telemetry::group("control", telemetry::field<&getSetpoint, &setSetpoint>("Setpoint").unit("Hz").range(1, 60000))};

template<const auto& of>
struct Device {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<of, {.rxBytes = 4096, .txBytes = 32768, .files = 1, .pushFields = 32}> server{
	    resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};
	Device()
	{
		CHECK(identity.set("KEPT-0001", "Bench", "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen());
	}
};

QModelIndex endpoint(const QAbstractItemModel* model, const QString& path, const QModelIndex& parent = {})
{
	for (int row = 0; row < model->rowCount(parent); ++row) {
		const auto index = model->index(row, 0, parent);
		if (index.data(ux::EndpointModel::IsEndpointRole).toBool() && index.data(ux::EndpointModel::PathRole).toString() == path)
			return index;
		if (const auto below = endpoint(model, path, index); below.isValid())
			return below;
	}
	return {};
}

QQuickItem* visual(QQuickItem* parent, const char* name)
{
	if (!parent || !parent->isVisible())
		return nullptr;
	if (parent->objectName() == QLatin1String(name))
		return parent;
	for (auto* child : parent->childItems())
		if (auto* item = visual(child, name))
			return item;
	return nullptr;
}

// Every text on show under an item, for the words that must not be there.
void collect(QQuickItem* item, QStringList& out)
{
	if (!item || !item->isVisible())
		return;
	if (const auto text = item->property("text"); text.typeId() == QMetaType::QString && !text.toString().isEmpty())
		out << text.toString();
	for (auto* child : item->childItems())
		collect(child, out);
}

// "Connection dropped 21:07:12" fits "Connection dropped #"; * is any words.
bool says(const QString& text, const char* pattern)
{
	auto expression = QRegularExpression::escape(QString::fromUtf8(pattern));
	expression.replace(QStringLiteral("\\#"), QStringLiteral("\\d\\d:\\d\\d:\\d\\d"));
	expression.replace(QStringLiteral("\\*"), QStringLiteral(".*"));
	const bool fits = QRegularExpression(QStringLiteral("\\A") + expression + QStringLiteral("\\z")).match(text).hasMatch();
	if (!fits)
		std::printf("  said \"%s\"\n  want \"%s\"\n", qPrintable(text), pattern);
	return fits;
}

// The window, its session and the device it is connected to.
struct Bench {
	Device<model> device;
	QQmlApplicationEngine engine;
	QQuickWindow* window = nullptr;
	ux::TelemetrySession* session = nullptr;
	ux::DynamicConfiguratorProvider* provider = nullptr;
	QQuickItem* details = nullptr;
	QQuickItem* batch = nullptr;

	Bench()
	{
		setpoint = 1000;
		config = {};
		reads = writes = starts = calls = 0;
		onRead = onWrite = onCall = {};
		engine.loadFromModule("KeptDetails", "Kept");
		CHECK(!engine.rootObjects().isEmpty());
		window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		session = window->property("session").value<ux::TelemetrySession*>();
		CHECK(window && session && QTest::qWaitForWindowExposed(window));
		session->setReconnectInterval(0);
		provider = session->provider();
		details = window->findChild<QQuickItem*>(QStringLiteral("details"));
		batch = window->findChild<QQuickItem*>(QStringLiteral("batch"));
		CHECK(details && batch);
		auto* folded = visual(batch, "batchToggle");
		CHECK(folded && folded->setProperty("checked", true));
		open(device.listener.port());
		provider->setAllowMutations(true);
	}
	~Bench() { onRead = onWrite = onCall = {}; }

	void open(quint16 port)
	{
		session->setPort(int(port));
		CHECK(session->open() && await([&] { return session->connected(); }));
		CHECK(await([&] { return provider->connected() && endpoint(provider->endpoints(), QStringLiteral("control/Setpoint")).isValid(); }));
		settle();
	}
	void settle()
	{
		CHECK(await([&] { return !provider->busy() && !provider->batchPending(); }));
		QTest::qWait(60);
		CHECK(await([&] { return !provider->busy() && !provider->batchPending(); }));
	}
	// The link goes from under the program, as a cable does.
	void cut()
	{
		device.listener.disconnectClient();
		gone();
	}
	void gone()
	{
		CHECK(await([&] { return !session->connected() && !provider->connected() && !provider->busy(); }));
		QTest::qWait(60);
	}
	std::function<void()> cutter()
	{
		return [this] { device.listener.disconnectClient(); };
	}
	// Picked as a click in the Device tree picks it: a Field is read by the panel.
	void pick(const char* path)
	{
		CHECK(provider->selectEndpoint(endpoint(provider->endpoints(), QLatin1String(path))));
		settle();
	}
	// The value row of a path under the picked endpoint; "" the root row.
	QModelIndex row(const char* path)
	{
		auto* values = qobject_cast<ux::ValueModel*>(provider->values());
		CHECK(values);
		QModelIndex index;
		QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, index), Q_ARG(QString, QLatin1String(path)));
		return index;
	}
	QVariant at(const char* path, int role) { return row(path).data(role); }
	QString text(const char* path, int role = ux::ValueModel::ValueRole) { return at(path, role).toString(); }
	void type(const char* path, const char* value) { CHECK(provider->setScalarText(row(path), QLatin1String(value))); }

	QString status(QQuickItem* panel = nullptr)
	{
		auto* line = visual(panel ? panel : details, "endpointStatusLine");
		return line ? line->property("text").toString() : QStringLiteral("(no status line)");
	}
	bool pressable(const char* name)
	{
		auto* button = visual(details, name);
		return button && button->isEnabled();
	}
	QStringList words(QQuickItem* panel)
	{
		QStringList out;
		collect(panel, out);
		return out;
	}
	bool shows(const QString& text, QQuickItem* panel = nullptr)
	{
		const auto all = words(panel ? panel : details);
		const bool found = std::any_of(all.begin(), all.end(), [&](const QString& one) { return one.contains(text); });
		return found;
	}
	// Not a word of the protocol, nor the old ones.
	bool plain()
	{
		for (auto* panel : {details, batch})
			for (const auto& one : words(panel))
				for (const char* never : {"OutcomeUnknown", "previous session", "never sent again", "automatic retry"})
					if (one.contains(QLatin1String(never))) {
						std::printf("  shown: \"%s\"\n", qPrintable(one));
						return false;
					}
		return true;
	}
	// The cell of a path under the pointer: a click opens its editor.
	QQuickItem* openCell(const char* path)
	{
		QQuickItem* cell = nullptr;
		const std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
			if (!item->isVisible())
				return;
			if (item->objectName() == QStringLiteral("valueRow") && item->property("rowPath").toString() == QLatin1String(path))
				cell = item->property("valueItem").value<QQuickItem*>();
			for (auto* child : item->childItems())
				look(child);
		};
		look(details);
		CHECK(cell);
		const auto where = cell->mapToScene(QPointF(cell->width() / 2, 8)).toPoint();
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, where);
		CHECK(await([&] { return cell->property("open").toBool(); }, 1000));
		return cell;
	}
	void keys(const char* text)
	{
		for (const char* one = text; *one; ++one)
			QTest::keyClick(window, *one);
		QTest::qWait(10);
	}
	QVariantMap itemStatus(int row)
	{
		CHECK(provider->selectBatch(row));
		QTest::qWait(30);
		return provider->batchItem()->property("status").toMap();
	}
	QString itemText(int row, const char* path)
	{
		CHECK(provider->selectBatch(row));
		QTest::qWait(30);
		auto* values = provider->batchItem()->property("values").value<QAbstractItemModel*>();
		QModelIndex index;
		QMetaObject::invokeMethod(values, "indexOfPath", Q_RETURN_ARG(QModelIndex, index), Q_ARG(QString, QLatin1String(path)));
		return index.data(ux::ValueModel::ValueRole).toString();
	}
};

const auto Note = int(ux::ValueModel::NoteRole);
const auto Unsent = int(ux::ValueModel::UnsentRole);
const auto Stale = int(ux::ValueModel::StaleRole);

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
	CHECK(says(bench.status(), "Unknown: sent #, no answer. Read to see what the device holds"));
	CHECK(provider.detailsStatus().value(QStringLiteral("warning")).toBool() && bench.plain());
	// The number typed is in sight, marked, and is not said to be the device's.
	CHECK(bench.text("") == QStringLiteral("2000") && bench.at("", Unsent).toBool());
	CHECK(says(bench.text("", Note), "Sent #, no answer \u00b7 last read 1000 Hz"));
	// The same device: only reads go out, and the read says what it holds.
	const auto before = reads;
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	CHECK(writes == 1 && reads == before + 1 && !provider.allowMutations());
	CHECK(bench.text("") == QStringLiteral("2000") && !bench.at("", Unsent).toBool());
	CHECK(says(bench.status(), "No answer to the write sent #. Read again #: the device holds it"));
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
		CHECK(bench.pressable("cancelEditButton"));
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
	CHECK(provider.executeBatch());
	bench.settle();
	add("control/Setpoint = 2500");
	bench.cut();
	CHECK(says(text(0), "Read #, before the connection dropped"));
	CHECK(says(bench.status(bench.batch), "Read #, before the connection dropped"));
	CHECK(bench.itemText(0, "") == QStringLiteral("1000") && bench.shows(QStringLiteral("4 bytes"), bench.batch));
	CHECK(says(text(1), "Called #, before the connection dropped"));
	auto* responses = provider.batchItem()->property("responses").value<QAbstractItemModel*>();
	QModelIndex result;
	QMetaObject::invokeMethod(responses, "indexOfPath", Q_RETURN_ARG(QModelIndex, result), Q_ARG(QString, QStringLiteral("result")));
	CHECK(result.data(ux::ValueModel::ValueRole).toString().startsWith(QLatin1Char('6')));
	CHECK(says(text(2), "Not sent before the connection dropped") && bench.itemText(2, "") == QStringLiteral("2500"));
	// Read and Write stay in their place, with nothing to press.
	auto* write = visual(bench.batch, "batchWriteButton");
	CHECK(write && !write->isEnabled() && write->property("checked").toBool());
	CHECK(bench.plain());
	bench.open(bench.device.listener.port());
	QTest::qWait(200);
	CHECK(writes == 0 && !provider.canExecuteBatch() && says(text(2), "Not sent before the connection dropped"));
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
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	const std::vector<std::pair<const char*, void (*)()>> scenarios{
	    {"values-stay", valuesStay},         {"a-write-unanswered", writeUnanswered},
	    {"b-edit-waits", editWaits},         {"b-edit-cancelled", editCancelled},
	    {"c-last-read", lastReadNotHeld},    {"d-batch-items", batchItems},
	    {"d-batch-unanswered", batchUnanswered}, {"e-apply-greys", applyGreys},
	    {"editor-open", editorOpen},         {"calls-unanswered", callsUnanswered},
	    {"answer-stays", answerStays},       {"another-device", anotherDevice},
	    {"closed-by-hand", closedByHand}};
	const auto only = application.arguments().value(1);
	int ran = 0, failed = 0;
	for (const auto& [name, scenario] : scenarios) {
		if (!only.isEmpty() && only != QLatin1String(name))
			continue;
		++ran;
		try {
			scenario();
			std::printf("ok      %s\n", name);
		} catch (const Failed&) {
			++failed;
			std::printf("FAILED  %s\n", name);
		}
		std::fflush(stdout);
	}
	QTest::qWait(50);
	std::printf("Kept details checks=%u warnings=%u scenarios=%d failed=%d\n", checks, warnings, ran, failed);
	return ran > 0 && failed == 0 && warnings == 0 ? 0 : 1;
}
