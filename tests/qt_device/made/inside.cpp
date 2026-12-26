// The check inside a program that tools/create_project.py made: it begins once the program has shown its
// window, connects it to the device of Kinds.hpp or to the training thermostat, and holds what is in the
// window to what the creator had said beforehand (the file MADE_PLAN). The program's own files are
// unchanged; inside.cmake adds this one. Ends the program: 0 when everything held. MIT.
#include "../../../examples/training_device/Device.hpp"
#include "Kinds.hpp"
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetrySession.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtQml/QJSValue>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlProperty>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;

namespace {
unsigned checks = 0, warnings = 0;

void check(bool ok, int line, const char* what, const QString& about = {})
{
	++checks;
	if (!ok) {
		std::fprintf(stderr, "Made program check %u failed at line %d: %s %s\n", checks, line, what, qPrintable(about));
		std::exit(1);
	}
}
#define CHECK(...) check(bool(__VA_ARGS__), __LINE__, #__VA_ARGS__)
#define CHECK_OF(about, ...) check(bool(__VA_ARGS__), __LINE__, #__VA_ARGS__, about)

void messages(QtMsgType type, const QMessageLogContext&, const QString& text)
{
	// The platform without a screen says so of a window that has a least size.
	if (text.startsWith(QStringLiteral("This plugin does not support propagateSizeHints")))
		return;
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

QQuickItem* seen(QQuickItem* root, const std::function<bool(QQuickItem*)>& is)
{
	if (!root->isVisible())
		return nullptr;
	if (is(root))
		return root;
	const auto children = root->childItems();
	for (auto* child : children)
		if (auto* found = seen(child, is))
			return found;
	return nullptr;
}

// A list that QML has, whichever way it is kept.
QVariantList listOf(const QVariant& value)
{
	return (value.canConvert<QJSValue>() ? value.value<QJSValue>().toVariant() : value).toList();
}

bool has(QQuickItem* item, const char* property)
{
	return item->metaObject()->indexOfProperty(property) >= 0;
}

class Check {
public:
	explicit Check(const QJsonObject& facts, QQuickWindow* window) : facts_(facts), window_(window)
	{
		const auto fields = facts_["fields"].toArray();
		for (const auto& each : fields)
			rows_ << each.toObject();
		session_ = qmlEngine(window)->singletonInstance<ux::TelemetrySession*>(facts_["module"].toString(), "Device");
		CHECK(session_);
		writing_ = facts_["writing"].toBool();
		CHECK(session_->allowChanges() == writing_);
	}

	void run()
	{
		if (facts_["device"].toString() == QStringLiteral("training"))
			over<model>();
		else
			over<kinds::device>();
	}

private:
	template<const auto& served>
	void over()
	{
		static tcp::DeviceServer<served, {.pushFields = 4}> server;
		qt::DeviceListener listener{server};
		CHECK(listener.listen(0));
		ways();
		// A serial port that is not there is not opened: the device is on the network of this computer.
		session_->setLink(nullptr);
		session_->setHost(QStringLiteral("127.0.0.1"));
		session_->setPort(listener.port());
		session_->open();
		CHECK(await([&] { return session_->connected(); }));
		QTest::qWait(300);
		CHECK_OF(session_->missing().join(QLatin1Char(' ')), session_->missing().isEmpty());
		shot("window");
		for (const auto& row : rows_)
			read(row);
		CHECK(kinds::writes == 0);
		for (const auto& row : rows_)
			change(row, listener);
		examples();
		curves();
		if (!writing_)
			CHECK(kinds::writes == 0);
		tree();
		for (const QSize size : {QSize(480, 420), QSize(700, 500), QSize(900, 600), QSize(1300, 800)})
			fits(size);
		opens();
		if (facts_["only"].toBool() && facts_["device"].toString() != QStringLiteral("training")) {
			session_->close();
			CHECK(await([&] { return !session_->connected(); }));
			static tcp::DeviceServer<kinds::next, {.pushFields = 4}> other;
			qt::DeviceListener second{other};
			CHECK(second.listen(0));
			session_->setPort(second.port());
			session_->open();
			CHECK(await([&] { return session_->refused(); }));
			CHECK(!session_->connected() && item("connectionState")->property("text") == QStringLiteral("Refused by this program"));
			QTest::qWait(300);
			shot("refused");
			// It would be refused again: nothing in the window offers to try.
			CHECK(!saying(QStringLiteral("Connect again")) && !saying(QStringLiteral("Trying again\u2026")));
		}
		session_->close();
		CHECK(await([&] { return !session_->connected() && !session_->trying(); }));
	}

	QQuickItem* item(const char* name) const
	{
		return seen(window_->contentItem(), [name](QQuickItem* each) { return each->objectName() == QLatin1String(name); });
	}

	// What the window itself says; the log says the same elsewhere.
	QQuickItem* saying(const QString& text) const
	{
		return seen(window_->contentItem(), [&text](QQuickItem* each) {
			for (auto* at = each; at; at = at->parentItem())
				if (at->objectName() == QStringLiteral("logPanel"))
					return false;
			return each->property("text").toString() == text;
		});
	}

	ux::TelemetryField* field(const QString& path) const
	{
		const auto all = window_->findChildren<ux::TelemetryField*>();
		for (auto* each : all)
			if (each->path() == path)
				return each;
		return nullptr;
	}

	// The control or the reading of a Field: a control has the Field's name, a reading the Field itself.
	QQuickItem* place(const QJsonObject& row) const
	{
		auto* of = field(row["path"].toString());
		const auto becomes = row["becomes"].toString();
		if (becomes == QStringLiteral("number") || becomes == QStringLiteral("word"))
			return seen(window_->contentItem(), [of](QQuickItem* each) { return has(each, "field") && each->property("field").value<ux::TelemetryField*>() == of; });
		const char* own = becomes == QStringLiteral("slider") ? "held" : becomes == QStringLiteral("entry") ? "typed" : becomes == QStringLiteral("list") ? "currentIndex" : "checkState";
		return seen(window_->contentItem(), [&](QQuickItem* each) {
			return has(each, own) && QQmlProperty(each, QStringLiteral("Accessible.name"), qmlContext(each)).read() == row["name"].toString();
		});
	}

	// "1435 rpm" as its number.
	static double number(const QString& text)
	{
		return text.section(QLatin1Char(' '), 0, 0).toDouble();
	}

	// The line of a Field in the list beside the plot, and the element that reads it.
	QString listed(const QString& path, ux::TelemetryField*& of) const
	{
		auto* view = seen(window_->contentItem(), [](QQuickItem* each) { return has(each, "cacheBuffer") && has(each, "delegate"); });
		CHECK(view);
		const auto count = view->property("count").toInt();
		for (int at = 0; at < count; ++at) {
			QMetaObject::invokeMethod(view, "positionViewAtIndex", Q_ARG(int, at), Q_ARG(int, 1));
			QQuickItem* row = nullptr;
			QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, at));
			CHECK(row);
			const auto labels = row->childItems();
			CHECK(labels.size() == 2);
			if (labels[0]->property("text") != path)
				continue;
			CHECK_OF(path, await([&] { return labels[1]->property("text").toString() != QStringLiteral("\u2013"); }));
			of = row->findChild<ux::TelemetryField*>();
			return labels[1]->property("text").toString();
		}
		return {};
	}

	// What the window shows of a Field is what the device has, as the plan says.
	void read(const QJsonObject& row)
	{
		const auto path = row["path"].toString(), becomes = row["becomes"].toString(), unit = row["unit"].toString();
		auto* of = field(path);
		if (becomes == QStringLiteral("nothing") || becomes == QStringLiteral("curve")) {
			CHECK_OF(path, !of);
			return;
		}
		QString text;
		if (becomes == QStringLiteral("line")) {
			text = listed(path, of);
			CHECK_OF(path, of && of->path() == path);
		} else {
			CHECK_OF(path, of && await([&] { return of->available(); }));
			auto* shown = place(row);
			CHECK_OF(path, shown);
			if (becomes == QStringLiteral("slider")) {
				CHECK_OF(path, qFuzzyCompare(shown->property("from").toDouble(), row["low"].toDouble()) || row["low"].toDouble() == 0);
				CHECK_OF(path, qFuzzyCompare(shown->property("to").toDouble(), row["high"].toDouble()));
				CHECK_OF(path, qFuzzyCompare(shown->property("stepSize").toDouble(), row["step"].toDouble()));
				CHECK_OF(path, qFuzzyCompare(1 + shown->property("value").toDouble(), 1 + of->value().toDouble()) && shown->isEnabled());
				return;
			}
			if (becomes == QStringLiteral("list")) {
				CHECK_OF(path, shown->property("displayText") == of->text() && shown->isEnabled());
				CHECK_OF(path, listOf(shown->property("model")) == row["names"].toArray().toVariantList());
				return;
			}
			if (becomes == QStringLiteral("check")) {
				CHECK_OF(path, shown->property("checked") == of->value() && shown->isEnabled());
				return;
			}
			text = shown->property("text").toString();
			if (becomes == QStringLiteral("entry")) {
				CHECK_OF(path, text == of->text() && shown->isEnabled());
				return;
			}
		}
		std::fprintf(stderr, "%s: %s\n", qPrintable(path), qPrintable(text));
		CHECK_OF(path + QStringLiteral(": ") + text, unit.isEmpty() ? text.count(QLatin1Char(' ')) == 0 : text.endsWith(QLatin1Char(' ') + unit));
		if (row.contains("names") || !of->value().isValid() || of->value().typeId() == QMetaType::Bool)
			CHECK_OF(path + QStringLiteral(": ") + text, text.startsWith(of->text()));
		else {
			// Not every digit, and not one that says something else.
			const auto now = of->value().toDouble();
			const double fine = row.contains("low") ? (row["high"].toDouble() - row["low"].toDouble()) / 200 : std::abs(now) / 1000;
			CHECK_OF(path + QStringLiteral(": ") + text, std::abs(number(text) - now) <= fine + 1e-12 && (of->text().size() <= 6 || text.section(QLatin1Char(' '), 0, 0).size() < of->text().size()));
		}
	}

	void press(QQuickItem* control, Qt::Key key)
	{
		control->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(window_, key);
	}

	template<class Listener>
	void change(const QJsonObject& row, Listener& listener)
	{
		const auto path = row["path"].toString(), becomes = row["becomes"].toString();
		static const QStringList controls{QStringLiteral("slider"), QStringLiteral("entry"), QStringLiteral("check"), QStringLiteral("list")};
		CHECK_OF(path, writing_ || !controls.contains(becomes));
		if (!controls.contains(becomes) || facts_["device"].toString() == QStringLiteral("training"))
			return;
		auto& of = *field(path);
		auto* control = place(row);
		const auto done = [&](int count) {
			const bool came = await([&] { return kinds::writes >= count && !of.writing(); });
			QTest::qWait(50);
			if (!came || kinds::writes != count)
				std::fprintf(stderr, "%s: %d writes for %d, %s\n", qPrintable(path), kinds::writes, count, qPrintable(of.writeOutcomeText()));
			return came && kinds::writes == count;
		};
		const auto said = [&] { return saying(of.writeOutcomeText()) != nullptr; };
		// A no of the device: the control goes back, and the window says why.
		const auto refused = [&](const char* property, const std::function<void()>& doIt) {
			const auto before = control->property(property);
			kinds::refuses = true;
			doIt();
			CHECK_OF(path, await([&] { return of.writeOutcome() == ux::Outcome::Refused && !of.writing(); }) && !of.writeOutcomeText().isEmpty());
			kinds::refuses = false;
			CHECK_OF(path, await([&] { return control->property(property) == before; }) && await(said));
		};
		if (becomes == QStringLiteral("check")) {
			const bool before = of.value().toBool();
			const int count = kinds::writes;
			press(control, Qt::Key_Space);
			CHECK_OF(path, done(count + 1) && of.value().toBool() == !before && control->property("checked").toBool() == !before);
			refused("checked", [&] { press(control, Qt::Key_Space); });
		} else if (becomes == QStringLiteral("list")) {
			const auto names = row["names"].toVariant().toStringList();
			const int count = kinds::writes;
			press(control, Qt::Key_Down);
			CHECK_OF(path, done(count + 1) && of.text() == names.last() && control->property("displayText") == names.last());
			refused("currentIndex", [&] { press(control, Qt::Key_Up); });
		} else if (becomes == QStringLiteral("entry")) {
			enter(row, of, control, done, refused);
		} else {
			slide(row, of, control, done, listener);
			refused("value", [&] { press(control, control->property("value").toDouble() > control->property("from").toDouble() ? Qt::Key_Left : Qt::Key_Right); });
		}
	}

	void type(const QString& text)
	{
		QTest::keySequence(window_, QKeySequence::SelectAll);
		for (const auto letter : text)
			QTest::keyClick(window_, letter.toLatin1());
	}

	void enter(const QJsonObject& row, ux::TelemetryField& of, QQuickItem* control, const std::function<bool(int)>& done,
	           const std::function<void(const char*, const std::function<void()>&)>& refused)
	{
		const auto path = row["path"].toString();
		const int count = kinds::writes;
		control->forceActiveFocus(Qt::TabFocusReason);
		type(QStringLiteral("7"));
		// The device's own value moves meanwhile: what is being typed stays.
		QTest::qWait(700);
		CHECK_OF(path, control->property("text") == QStringLiteral("7") && kinds::writes == count);
		QTest::keyClick(window_, Qt::Key_Return);
		CHECK_OF(path, control->property("text") == QStringLiteral("7"));
		CHECK_OF(path, done(count + 1) && of.text() == QStringLiteral("7") && control->property("text") == QStringLiteral("7"));
		// Left without Enter: what the device has stands there again.
		type(QStringLiteral("3"));
		QTest::keyClick(window_, Qt::Key_Tab);
		CHECK_OF(path, await([&] { return control->property("text") == QStringLiteral("7"); }) && kinds::writes == count + 1);
		refused("text", [&] {
			control->forceActiveFocus(Qt::TabFocusReason);
			type(QStringLiteral("8"));
			QTest::keyClick(window_, Qt::Key_Return);
		});
		// Nothing that is a number: refused here, and the device hears nothing.
		const int before = kinds::writes;
		type(QStringLiteral("x"));
		QTest::keyClick(window_, Qt::Key_Return);
		QTest::qWait(200);
		CHECK_OF(path, kinds::writes == before && control->property("text") == QStringLiteral("7") && !of.writeOutcomeText().isEmpty());
		QTest::keyClick(window_, Qt::Key_Tab);
	}

	// The device hears of a slider once, when it is let go; not at all when it is let go where it began.
	template<class Listener>
	void slide(const QJsonObject& row, ux::TelemetryField& of, QQuickItem* knob, const std::function<bool(int)>& done, Listener& listener)
	{
		const auto path = row["path"].toString();
		const double low = row["low"].toDouble(), high = row["high"].toDouble(), step = row["step"].toDouble();
		const auto value = [&] { return knob->property("value").toDouble(); };
		const double handle = knob->property("handle").value<QQuickItem*>()->width();
		const auto at = [&](double part) {
			return knob->mapToScene(QPointF(knob->property("leftPadding").toDouble() + handle / 2 + (knob->property("availableWidth").toDouble() - handle) * part, knob->height() / 2)).toPoint();
		};
		const auto pull = [&](double from, double to) {
			for (int each = 1; each <= 10; ++each) {
				QTest::mouseMove(window_, at(from + (to - from) * each / 10));
				QTest::qWait(10);
			}
		};
		int count = kinds::writes;
		// Set by a click on the way.
		QTest::mouseClick(window_, Qt::LeftButton, {}, at(0.25));
		CHECK_OF(path, done(++count));
		const double first = of.value().toDouble();
		CHECK_OF(path, std::abs(first - (low + (high - low) / 4)) <= (high - low) / 20 + step && qFuzzyCompare(1 + value(), 1 + first));
		// Clicked where it stands; pulled away and back.
		const double stands = (first - low) / (high - low);
		QTest::mouseClick(window_, Qt::LeftButton, {}, at(stands));
		QTest::qWait(100);
		QTest::mousePress(window_, Qt::LeftButton, {}, at(stands));
		pull(stands, 0.9);
		CHECK_OF(path, value() > first && kinds::writes == count);
		// The number beside it goes along, with the digits of a step.
		const auto beside = seen(window_->contentItem(), [&](QQuickItem* each) {
			return !has(each, "from") && each->parentItem() == knob->parentItem() && each->y() < knob->y() + knob->height() && each->y() + each->height() > knob->y() &&
			       each->x() > knob->x() && has(each, "lineCount");
		});
		CHECK_OF(path, beside && std::abs(number(beside->property("text").toString()) - value()) <= step / 2 + 1e-9 && beside->property("text").toString().size() < 12);
		pull(0.9, stands);
		QTest::mouseRelease(window_, Qt::LeftButton, {}, at(stands));
		QTest::qWait(300);
		CHECK_OF(path + QStringLiteral(" let go where it began"), kinds::writes == count && of.value().toDouble() == first && std::abs(value() - first) < step / 100);
		// There and back to another place: one write, of where it stopped.
		QTest::mousePress(window_, Qt::LeftButton, {}, at(stands));
		pull(stands, 1);
		pull(1, 0.6);
		QTest::mouseRelease(window_, Qt::LeftButton, {}, at(0.6));
		CHECK_OF(path, done(++count));
		const double second = of.value().toDouble();
		CHECK_OF(path, std::abs(second - (low + (high - low) * 0.6)) <= (high - low) / 20 + step && qFuzzyCompare(1 + value(), 1 + second));
		// Each key a step.
		press(knob, Qt::Key_Left);
		CHECK_OF(path, done(++count) && std::abs(of.value().toDouble() - (second - step)) < step / 100);
		// Each notch of the wheel is written at once, in a program that lets a slider take the wheel. This one's do not.
		CHECK(!knob->property("wheelEnabled").toBool());
		knob->setProperty("wheelEnabled", true);
		const auto centre = at(0.5);
		QWheelEvent notch(centre, window_->mapToGlobal(centre), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
		const double before = of.value().toDouble();
		QCoreApplication::sendEvent(window_, &notch);
		CHECK_OF(path, done(++count) && of.value().toDouble() > before);
		// The device gone while it is held: nothing is written, later neither.
		const double last = of.value().toDouble();
		QTest::mousePress(window_, Qt::LeftButton, {}, at((last - low) / (high - low)));
		pull(0.5, 0.9);
		listener.disconnectClient();
		CHECK_OF(path, await([&] { return !knob->isEnabled(); }));
		QTest::mouseRelease(window_, Qt::LeftButton, {}, at(0.9));
		CHECK_OF(path, await([&] { return of.writable() && of.available(); }, 30000));
		QTest::qWait(200);
		CHECK_OF(path, kinds::writes == count && of.value().toDouble() == last && qFuzzyCompare(1 + value(), 1 + last));
	}

	void ways()
	{
		const auto connection = facts_["connection"].toVariant().toStringList();
		const bool network = connection.contains(QStringLiteral("network")), serial = connection.contains(QStringLiteral("serial"));
		auto* way = item("connectionWay");
		CHECK(bool(way) == (network && serial));
		if (way)
			CHECK(way->property("count") == 2);
		CHECK(bool(item("connectionSerialPort")) == (facts_["first"].toString() == QStringLiteral("serial")));
		CHECK(bool(item("connectionAddress")) == (facts_["first"].toString() == QStringLiteral("network")));
		if (facts_.contains("serialPort") && facts_["first"].toString() == QStringLiteral("serial"))
			CHECK(item("connectionSerialPort")->property("editText") == facts_["serialPort"].toString());
		if (facts_.contains("address"))
			CHECK(session_->host() == facts_["address"].toString() && session_->port() == facts_["port"].toInt());
	}

	// The class in C++ and the script.
	void examples()
	{
		auto* button = seen(window_->contentItem(), [](QQuickItem* each) { return has(each, "flat") && each->property("text").toString().contains(QRegularExpression(QStringLiteral("^(.* \\+ \\d.*|Read .*)$"))); });
		CHECK(bool(button) == facts_["examples"].toBool());
		if (!button)
			return;
		auto* own = window_->findChild<QObject*>(QString(), Qt::FindDirectChildrenOnly);
		const auto all = window_->findChildren<QObject*>();
		for (auto* each : all)
			if (each->metaObject()->className() == QByteArrayLiteral("Calculation"))
				own = each;
		const int count = kinds::writes;
		press(button, Qt::Key_Space);
		const auto expected = writing_ ? QStringLiteral("done") : QString();
		CHECK(await([&] { return writing_ ? own->property("said") == expected : own->property("said").toString().contains(QStringLiteral(" was ")); }));
		if (facts_["device"].toString() != QStringLiteral("training"))
			CHECK(kinds::writes == count + (writing_ ? 1 : 0));
		CHECK(saying(own->property("said").toString()));
		CHECK(seen(window_->contentItem(), [](QQuickItem* each) { return each->property("text").toString().contains(QRegularExpression(QStringLiteral(" is (not )?(below|above) "))); }));
	}

	void curves()
	{
		QStringList paths;
		for (const auto& row : rows_)
			if (row["plot"].toBool())
				paths << row["path"].toString();
		auto* plot = item("telemetryPlot");
		CHECK(bool(plot) == !paths.isEmpty());
		if (!plot)
			return;
		auto& traces = *plot->property("traces").value<ux::WatchTraces*>();
		CHECK(await([&] {
			for (const auto& path : paths)
				if (traces.count(path) < 4)
					return false;
			return true;
		}));
	}

	void tree()
	{
		CHECK(bool(item("endpointTreePane")) == rows_.isEmpty());
	}

	// Nothing goes past an edge of the window, and nothing is over another thing.
	void fits(QSize size)
	{
		window_->resize(size);
		QTest::qWait(400);
		// A window has a least size of its own: what is in it.
		if (window_->width() < window_->minimumWidth() || window_->height() < window_->minimumHeight()) {
			window_->resize(size.expandedTo(window_->minimumSize()));
			QTest::qWait(300);
		}
		size = window_->size();
		CHECK(size.width() < 1400 && size.height() < 1100);
		// As wide as it opens it fits a screen of 768 pixels; the log is folded where it would not, and only there.
		if (size.width() == 900) {
			auto* log = item("logPanel");
			CHECK(log);
			const bool folded = log->property("folded").toBool();
			std::fprintf(stderr, "at 900 it is at least %d high, the log %s\n", window_->minimumHeight(), folded ? "folded" : "open");
			CHECK(window_->minimumHeight() <= 700);
			CHECK(!folded || window_->minimumHeight() + 185 - log->height() > 690);
		}
		const auto about = QStringLiteral("%1 x %2").arg(size.width()).arg(size.height());
		const QRectF inside(-0.5, -0.5, size.width() + 1, size.height() + 1);
		const std::function<void(QQuickItem*)> walk = [&](QQuickItem* each) {
			if (!each->isVisible() || each->width() <= 0 || each->height() <= 0)
				return;
			const auto box = each->mapRectToScene(QRectF(0, 0, each->width(), each->height()));
			CHECK_OF(about + QStringLiteral(": ") + QString::fromLatin1(each->metaObject()->className()) + QLatin1Char(' ') + each->property("text").toString() +
			             QStringLiteral(" %1,%2 %3x%4").arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height()),
			         inside.contains(box));
			// What the library makes of its own room is held elsewhere; what a list scrolls is past its edge.
			const auto name = each->objectName();
			if (name.startsWith(QStringLiteral("connection")) || name == QStringLiteral("telemetryPlot") || name == QStringLiteral("logPanel") || has(each, "provider") || has(each, "cacheBuffer") ||
			    has(each, "handle") || has(each, "indicator"))
				return;
			const auto children = each->childItems();
			const bool lays = has(each, "layoutDirection");
			QList<QRectF> taken;
			for (auto* child : children) {
				if (lays && child->isVisible() && child->width() > 0 && child->height() > 0) {
					const auto own = child->mapRectToScene(QRectF(0, 0, child->width(), child->height())).adjusted(0.5, 0.5, -0.5, -0.5);
					for (const auto& other : taken)
						CHECK_OF(about + QStringLiteral(": ") + QString::fromLatin1(child->metaObject()->className()) + QStringLiteral(" at %1,%2 is over the one at %3,%4").arg(own.x()).arg(own.y()).arg(other.x()).arg(other.y()),
						         !own.intersects(other));
					taken << own;
				}
				walk(child);
			}
		};
		walk(window_->contentItem());
		// A plot with less room than its own buttons need lies over what is beside it.
		if (auto* plot = item("telemetryPlot"))
			CHECK_OF(about + QStringLiteral(": a plot of %1 x %2").arg(plot->width()).arg(plot->height()), plot->width() >= 300 && plot->height() >= 120);
		shot(qPrintable(QStringLiteral("%1").arg(size.width())));
	}

	// A folded log opens where one clicks on its line, and the window makes the room for it.
	void opens()
	{
		auto* log = item("logPanel");
		if (!log->property("folded").toBool())
			return;
		window_->resize(QSize(900, window_->minimumHeight()));
		QTest::qWait(300);
		auto* line = item("logLast");
		CHECK(line);
		QTest::mouseClick(window_, Qt::LeftButton, {}, line->mapToScene(QPointF(line->width() / 2, line->height() / 2)).toPoint());
		CHECK(await([&] { return !log->property("folded").toBool() && log->height() > 100 && window_->height() >= window_->minimumHeight(); }));
		const auto corner = log->mapToScene(QPointF(log->width(), log->height()));
		CHECK(corner.y() <= window_->height());
		shot("opened");
	}

	void shot(const char* name)
	{
		const auto folder = qEnvironmentVariable("TELEMETRY_SHOTS");
		if (!folder.isEmpty())
			CHECK(window_->grabWindow().save(folder + QLatin1Char('/') + facts_["name"].toString() + QLatin1Char('-') + QString::fromLatin1(name) + QStringLiteral(".png")));
	}

	QJsonObject facts_;
	QList<QJsonObject> rows_;
	QQuickWindow* window_;
	ux::TelemetrySession* session_ = nullptr;
	bool writing_ = false;
};

void begin()
{
	const auto plan = qEnvironmentVariable("MADE_PLAN");
	if (plan.isEmpty())
		return; // the program by itself
	qInstallMessageHandler(messages);
	kinds::begin();
	// Its settings are a file of its own, never this computer's.
	static QTemporaryDir folder;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
	QTimer::singleShot(0, qApp, [plan] {
		QFile file(plan);
		CHECK(file.open(QIODevice::ReadOnly));
		const auto facts = QJsonDocument::fromJson(file.readAll()).object();
		QQuickWindow* window = nullptr;
		const auto windows = QGuiApplication::topLevelWindows();
		for (auto* each : windows)
			if (auto* shown = qobject_cast<QQuickWindow*>(each); shown && shown->isVisible())
				window = shown;
		CHECK(window);
		Check(facts, window).run();
		std::printf("Made program checks=%u warnings=%u\n", checks, warnings);
		std::fflush(stdout);
		// As a person ends it.
		window->close();
	});
}
} // namespace

Q_COREAPP_STARTUP_FUNCTION(begin)
