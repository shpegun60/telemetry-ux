// UX-4d: the Watchlist over a backend that is none of the library's - the
// design's PollerWatch (doc/AC1H_API_DESIGN.md of the client, 3.7), completed,
// over a plain QStandardItemModel and a poller of the program's own. No
// provider, no session, no protocol, and none of tests/support's fakes: the
// facet derives from WatchValues alone and relies only on what WatchValues.hpp
// writes down - the required roles name, status and text, a few optional ones,
// and the facet's own defaults for the rest. The first window gets the minimum
// (rows, Start, Stop, the interval); the second a facet that also offers number
// formats. MIT.
#include "../support/PanelFakes.hpp"
#include "../support/PressUnderChecks.hpp"
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/Status.hpp>
#include <Telemetry/UX/WatchValues.hpp>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QStandardItemModel>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <cstdio>
#include <optional>
#include <stdexcept>

namespace {
int checks = 0, warnings = 0;
void check(bool condition, const char* expression)
{
	++checks;
	if (!condition)
		throw std::runtime_error(expression);
}
#define CHECK(x) check(bool(x), #x)

namespace ux = telemetry::ux;

// The program's own list of measurements and how it reads them (the design's
// `Poller`): a path and a unit each, and a read that may fail.
class Poller {
public:
	struct Value {
		QString path, unit;
	};
	QList<Value> values() const
	{
		if (empty)
			return {};
		return {{QStringLiteral("analyzer/U1"), QStringLiteral("V")},
		        {QStringLiteral("analyzer/I1"), QStringLiteral("A")},
		        {QStringLiteral("analyzer/Lost"), QString{}}};
	}
	bool empty = false;
	std::optional<float> read(int row)
	{
		++reads;
		if (row == 2)
			return std::nullopt;
		return float(220 + row) + float(reads) / 100.0f;
	}
	int reads = 0;
};

// The design's PollerWatch: five members of the contract, and the rows.
class PollerWatch : public ux::WatchValues {
	Q_OBJECT
public:
	enum Role { Name = Qt::UserRole + 1, Text, Status, TypeText, Unit };
	explicit PollerWatch(Poller& poller) : poller_(poller)
	{
		rows_.setItemRoleNames({{Name, "name"}, {Text, "text"}, {Status, "status"}, {TypeText, "typeText"}, {Unit, "unit"}});
		for (const auto& value : poller_.values()) {
			auto* item = new QStandardItem;
			item->setData(value.path, Name);
			item->setData(QStringLiteral("Not read"), Status);
			item->setData(QStringLiteral("f32"), TypeText);
			item->setData(value.unit, Unit);
			rows_.appendRow(item);
		}
		timer_.setInterval(1000);
		timer_.callOnTimeout(this, &PollerWatch::poll);
	}
	QAbstractItemModel* rows() const override { return &rows_; }
	bool active() const override { return timer_.isActive(); }
	int interval() const override { return timer_.interval(); }
	void setInterval(int ms) override
	{
		timer_.setInterval(ms);
		Q_EMIT changed();
	}
	void start() override
	{
		timer_.start();
		Q_EMIT changed();
	}
	void stop() override
	{
		timer_.stop();
		Q_EMIT changed();
	}
	int polls() const { return polls_; }
	// A value the program starts to watch after the panel is open.
	void append(const QString& path)
	{
		auto* item = new QStandardItem;
		item->setData(path, Name);
		item->setData(QStringLiteral("Not read"), Status);
		rows_.appendRow(item);
	}
	// One reading now, as a timer tick makes it.
	void poll()
	{
		++polls_;
		for (int row = 0; row < rows_.rowCount(); ++row) {
			const std::optional<float> reading = poller_.read(row);
			rows_.item(row)->setData(reading ? QString::number(*reading) : QString{}, Text);
			rows_.item(row)->setData(reading ? QStringLiteral("Ok") : QStringLiteral("ReadError"), Status);
		}
	}

private:
	Poller& poller_;
	mutable QStandardItemModel rows_;
	QTimer timer_;
	int polls_ = 0;
};

// The ability a backend adds: number formats, all of its members.
class OwnFormats final : public ux::WatchFormats {
	Q_OBJECT
public:
	QString format() const override { return format_; }
	int ownCount() const override { return 0; }
	bool choose(const QString& format) override
	{
		chosen_ << format;
		format_ = format;
		Q_EMIT changed();
		return true;
	}
	bool setRowFormat(const QVariantList&, const QString&) override { return false; }
	QVariantMap reset() override
	{
		format_ = QStringLiteral("original");
		Q_EMIT changed();
		return {{QStringLiteral("status"), QStringLiteral("ok")}, {QStringLiteral("rows"), 0}};
	}
	bool differ() const override { return format_ != QLatin1String("original"); }
	QStringList chosen() const { return chosen_; }

private:
	QString format_ = QStringLiteral("original");
	QStringList chosen_;
};

class FormattedWatch final : public PollerWatch {
	Q_OBJECT
public:
	using PollerWatch::PollerWatch;
	ux::WatchFormats* formats() const override { return &formats_; }
	OwnFormats& own() const { return formats_; }

private:
	mutable OwnFormats formats_;
};

QQuickItem* named(QQuickItem* root, const char* name)
{
	if (root->objectName() == QLatin1String(name))
		return root;
	for (auto* child : root->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}
QQuickItem* rowNamed(QQuickItem* root, const QString& name)
{
	if (root->objectName() == QLatin1String("watchlistRow") && root->property("name").toString() == name && root->isVisible())
		return root;
	for (auto* child : root->childItems())
		if (auto* found = rowNamed(child, name))
			return found;
	return nullptr;
}
void settle(int ms = 100)
{
	QCoreApplication::processEvents();
	QTest::qWait(ms);
}
QVariant evaluate(QObject* object, const QString& expression)
{
	QQmlExpression e(qmlContext(object), object, expression);
	const auto value = e.evaluate();
	if (e.hasError())
		throw std::runtime_error(e.error().toString().toStdString());
	return value;
}
QPoint centre(QQuickItem* target)
{
	return target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
}
void click(QQuickWindow* window, QQuickItem* target)
{
	CHECK(target && target->isVisible());
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, centre(target));
	settle();
}
bool shown(QQuickItem* panel, const char* name)
{
	auto* item = named(panel, name);
	return item && item->isVisible();
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	telemetry::ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(message));
	});
	try {
		Poller poller;
		PollerWatch watch(poller);
		Poller formattedPoller;
		FormattedWatch formatted(formattedPoller);
		Poller latePoller;
		latePoller.empty = true;
		PollerWatch late(latePoller);
		telemetry::ux::fakes::FakeValueDeclarations declarations({QStringLiteral("analyzer/U1")});
		QQmlApplicationEngine engine;
		engine.rootContext()->setContextProperty(QStringLiteral("ownDeclarations"), &declarations);
		engine.rootContext()->setContextProperty(QStringLiteral("ownPoller"), &watch);
		engine.rootContext()->setContextProperty(QStringLiteral("ownFormatted"), &formatted);
		engine.rootContext()->setContextProperty(QStringLiteral("ownLate"), &late);
		engine.load(QUrl(QStringLiteral("qrc:/IndependentWatch.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().last());
		CHECK(window);
		settle(300);
		auto* panel = named(window->contentItem(), "ownWatch");
		CHECK(panel);
		// No provider anywhere: the facet is all the panel has.
		CHECK(panel->property("provider").isNull() || panel->property("provider").value<QObject*>() == nullptr);
		CHECK(panel->property("watch").value<QObject*>() == &watch);

		// 1. The rows, shown through the facet's own WatchRows, from the plain
		// model: three values, not read yet.
		auto* first = rowNamed(panel, QStringLiteral("analyzer/U1"));
		CHECK(first && rowNamed(panel, QStringLiteral("analyzer/I1")) && rowNamed(panel, QStringLiteral("analyzer/Lost")));
		CHECK(evaluate(panel, QStringLiteral("count")).toInt() == 3);
		CHECK(first->property("status").toString() == QStringLiteral("Not read") && first->property("text").toString().isEmpty());
		// The tree view is there too: `shown` defaults to a WatchRows over the rows.
		CHECK(evaluate(panel, QStringLiteral("treeAvailable")).toBool());

		// 2. Read once is a facet default (nothing), Start and Stop are the
		// minimum: the button starts the facet's timer and shows Stop.
		auto* start = named(panel, "startWatchButton");
		CHECK(start && start->isVisible() && start->isEnabled() && start->property("text").toString() == QStringLiteral("Start"));
		CHECK(evaluate(panel, QStringLiteral("connected")).toBool());
		// 3. The interval: the list's choice reaches the facet; stopped, it can change.
		auto* every = named(panel, "watchInterval");
		CHECK(every && every->isVisible() && every->isEnabled());
		CHECK(evaluate(panel, QStringLiteral("pollInterval")).toInt() == 1000 && evaluate(panel, QStringLiteral("intervalMinimum")).toInt() == 1);
		const int at100 = evaluate(panel, QStringLiteral("intervalChoices.findIndex(choice => choice.ms === 100)")).toInt();
		CHECK(at100 >= 0);
		every->setProperty("currentIndex", at100);
		CHECK(QMetaObject::invokeMethod(every, "activated", Q_ARG(int, at100)));
		settle();
		CHECK(watch.interval() == 100);
		CHECK(every->property("currentIndex").toInt() == at100);

		click(window, start);
		CHECK(watch.active() && start->property("text").toString() == QStringLiteral("Stop"));
		CHECK(!every->isEnabled());
		settle(450);
		CHECK(watch.polls() >= 2);
		// 4. Readings reach the rows through the model's own signals: a value,
		// and a failed read as the status word the row shows.
		first = rowNamed(panel, QStringLiteral("analyzer/U1"));
		CHECK(first && first->property("status").toString() == QStringLiteral("Ok") && first->property("text").toString().startsWith(QStringLiteral("220")));
		auto* lost = rowNamed(panel, QStringLiteral("analyzer/Lost"));
		CHECK(lost && lost->property("status").toString() == QStringLiteral("ReadError"));
		CHECK(first->property("unit").toString() == QStringLiteral("V") && first->property("typeText").toString() == QStringLiteral("f32"));
		// A value's properties open inside the panel, the first time too, in a
		// panel narrower than the popup: placed from the popup's own size.
		{
			window->resize(140, 420);
			settle(150);
			first = rowNamed(panel, QStringLiteral("analyzer/U1"));
			QVariant opened;
			CHECK(first && QMetaObject::invokeMethod(panel, "showProperties", Q_RETURN_ARG(QVariant, opened),
			                                         Q_ARG(QVariant, QVariant::fromValue(first))) && opened.toBool());
			settle();
			auto* popup = panel->findChild<QObject*>(QStringLiteral("valueProperties"));
			CHECK(popup && popup->property("visible").toBool());
			CHECK(popup->property("x").toDouble() >= -0.5 && popup->property("y").toDouble() >= -0.5 &&
			      popup->property("x").toDouble() + popup->property("width").toDouble() <= panel->width() + 0.5 &&
			      popup->property("y").toDouble() + popup->property("height").toDouble() <= panel->height() + 0.5);
			CHECK(QMetaObject::invokeMethod(popup, "close"));
			window->resize(560, 420);
			settle(150);
		}
		click(window, start);
		CHECK(!watch.active() && start->property("text").toString() == QStringLiteral("Start"));
		const int stopped = watch.polls();
		settle(300);
		CHECK(watch.polls() == stopped);

		// 4b. The units stay beside the values when the panel measures its columns anew: in the
		// Tree and back in the List, and at another text size.
		{
			const auto units = [&](const char* where) {
				bool all = true;
				for (const auto& [path, unit] : {std::pair{QStringLiteral("analyzer/U1"), QStringLiteral("V")}, {QStringLiteral("analyzer/I1"), QStringLiteral("A")}}) {
					auto* row = rowNamed(panel, path);
					auto* text = row ? named(row, "watchValueUnit") : nullptr;
					const bool there = text && text->isVisible() && text->width() > 0 && text->property("text").toString() == unit;
					if (!there)
						std::fprintf(stderr, "%s: the unit of %s is %s\n", where, qPrintable(path), text ? "hidden" : "not there");
					all = all && there;
				}
				return all;
			};
			CHECK(units("the List"));
			click(window, named(panel, "watchViewTree"));
			CHECK(evaluate(panel, QStringLiteral("treeView")).toBool());
			CHECK(units("the Tree"));
			click(window, named(panel, "watchViewList"));
			CHECK(!evaluate(panel, QStringLiteral("treeView")).toBool() && units("the List again"));
			const auto usual = app.font();
			auto larger = usual;
			larger.setPointSizeF(usual.pointSizeF() * 1.25);
			app.setFont(larger);
			settle(200);
			CHECK(units("a larger text"));
			app.setFont(usual);
			settle(200);
			CHECK(units("the usual text"));
			// The rows were made anew with each change of the view: the ones held before are gone.
			first = rowNamed(panel, QStringLiteral("analyzer/U1"));
			CHECK(first);
		}

		// 5. What the facet does not offer is not there: no write box (canWrite is
		// false, so no row takes text and no outcome line shows), no formats,
		// limits or sets, no "+" row, no tree boxes, no Batch, no Plot.
		CHECK(!watch.canWrite() && !first->property("writable").toBool());
		CHECK(!shown(panel, "watchWriteOutcome") && !shown(panel, "watchAllowChanges"));
		CHECK(!evaluate(panel, QStringLiteral("formatAvailable")).toBool() && !evaluate(panel, QStringLiteral("formatsResettable")).toBool());
		CHECK(!evaluate(panel, QStringLiteral("limitsAvailable")).toBool() && !evaluate(panel, QStringLiteral("setAvailable")).toBool());
		CHECK(!shown(panel, "watchFormatSegments") && !shown(panel, "watchFormatButton") && !shown(panel, "watchOwnFormats"));
		CHECK(!evaluate(panel, QStringLiteral("addAvailable")).toBool() && !shown(panel, "watchAddRow"));
		CHECK(!evaluate(panel, QStringLiteral("treeBoxes")).toBool() && !evaluate(panel, QStringLiteral("batchAvailable")).toBool());
		CHECK(!evaluate(panel, QStringLiteral("plotTraces")).isValid() || evaluate(panel, QStringLiteral("plotTraces")).isNull());
		auto* more = named(panel, "watchMoreButton");
		CHECK(more);
		// The menu's items follow: nothing to reset, no set to save or compare.
		CHECK(!evaluate(panel, QStringLiteral("formatsResettable")).toBool() && !evaluate(panel, QStringLiteral("setBatch")).toBool());
		CHECK(evaluate(panel, QStringLiteral("setName")).toString().isEmpty());
		// Removing and clearing go to the facet, which refuses (its default): nothing changes.
		CHECK(QMetaObject::invokeMethod(panel, "removeAt", Q_ARG(QVariant, 0), Q_ARG(QVariant, false)));
		settle();
		CHECK(evaluate(panel, QStringLiteral("count")).toInt() == 3);
		// A drop is refused with no drops facet; a path is not added.
		CHECK(!evaluate(panel, QStringLiteral("dropPaths({paths: ['analyzer/X']})")).toBool());
		// The facet's helpers: a path finds its row, and the paths come in order.
		CHECK(watch.paths() == QStringList({QStringLiteral("analyzer/U1"), QStringLiteral("analyzer/I1"), QStringLiteral("analyzer/Lost")}));
		CHECK(watch.rowOf(QStringLiteral("analyzer/I1")) == 1 && watch.rowOf(QStringLiteral("nothing")) == -1);

		// 5b. No facet at all: the interval list is disabled, and a choice or "Other..."
		// sent to it anyway touches nothing (no warning).
		QQuickWindow* bare = nullptr;
		QQuickWindow* later = nullptr;
		for (auto* candidate : window->findChildren<QQuickWindow*>()) {
			if (named(candidate->contentItem(), "noWatch"))
				bare = candidate;
			if (named(candidate->contentItem(), "lateWatch"))
				later = candidate;
		}
		CHECK(bare && later);
		auto* noWatch = named(bare->contentItem(), "noWatch");
		CHECK(noWatch && noWatch->property("watch").value<QObject*>() == nullptr);
		auto* bareEvery = named(noWatch, "watchInterval");
		CHECK(bareEvery && !bareEvery->isEnabled());
		const int warningsBefore = warnings;
		bareEvery->setProperty("currentIndex", 3);
		CHECK(QMetaObject::invokeMethod(bareEvery, "activated", Q_ARG(int, 3)));
		CHECK(QMetaObject::invokeMethod(bareEvery, "activated", Q_ARG(int, evaluate(noWatch, QStringLiteral("intervalChoices.length - 1")).toInt())));
		settle();
		CHECK(warnings == warningsBefore);
		CHECK(!named(noWatch, "startWatchButton")->isEnabled());

		// 5c. A model filled after the panel is open: the count, Start and the rows follow.
		auto* lateWatch = named(later->contentItem(), "lateWatch");
		CHECK(lateWatch && evaluate(lateWatch, QStringLiteral("count")).toInt() == 0);
		CHECK(!named(lateWatch, "startWatchButton")->isEnabled());
		late.append(QStringLiteral("analyzer/Late"));
		settle();
		CHECK(evaluate(lateWatch, QStringLiteral("count")).toInt() == 1);
		CHECK(rowNamed(lateWatch, QStringLiteral("analyzer/Late")));
		CHECK(named(lateWatch, "startWatchButton")->isEnabled());

		// The panel names the Outcome numbers it reads a write's end by; they are the enum's.
		using telemetry::ux::Outcome;
		CHECK(evaluate(panel, QStringLiteral("outcomeDone")).toInt() == int(Outcome::Done) &&
		      evaluate(panel, QStringLiteral("outcomeRefused")).toInt() == int(Outcome::Refused) &&
		      evaluate(panel, QStringLiteral("outcomeUnknown")).toInt() == int(Outcome::Unknown) &&
		      evaluate(panel, QStringLiteral("outcomeDiffers")).toInt() == int(Outcome::Differs));
		CHECK(evaluate(panel, QStringLiteral("writeKind")).toString().isEmpty());

		// 5d. A window's button over a row or the titles gets its click, and no
		// row is carried off under it.
		CHECK(press_under::clicked(later, rowNamed(lateWatch, QStringLiteral("analyzer/Late"))));
		CHECK(press_under::clicked(later, named(lateWatch, "watchColumnHeader")));
		click(window, named(panel, "watchViewTree"));
		CHECK(press_under::clicked(window, rowNamed(panel, QStringLiteral("analyzer/U1"))));
		click(window, named(panel, "watchViewList"));

		// 6. The second window: a facet that also offers formats shows the
		// format control, and a choice reaches the facet.
		QQuickWindow* second = nullptr;
		for (auto* candidate : window->findChildren<QQuickWindow*>())
			if (named(candidate->contentItem(), "formatWatch"))
				second = candidate;
		CHECK(second);
		auto* formatPanel = named(second->contentItem(), "formatWatch");
		CHECK(formatPanel && rowNamed(formatPanel, QStringLiteral("analyzer/U1")));
		CHECK(evaluate(formatPanel, QStringLiteral("formatAvailable")).toBool());
		CHECK(shown(formatPanel, "watchFormatSegments") || shown(formatPanel, "watchFormatButton"));
		CHECK(!evaluate(formatPanel, QStringLiteral("limitsAvailable")).toBool() && !evaluate(formatPanel, QStringLiteral("setAvailable")).toBool());
		CHECK(evaluate(formatPanel, QStringLiteral("format")).toString() == QStringLiteral("original"));
		evaluate(formatPanel, QStringLiteral("setFormat('hex')"));
		settle();
		CHECK(formatted.own().chosen() == QStringList{QStringLiteral("hex")});
		CHECK(evaluate(formatPanel, QStringLiteral("format")).toString() == QStringLiteral("hex"));
		// The menu's reset is offered, and acts once a value differs.
		CHECK(evaluate(formatPanel, QStringLiteral("formatsResettable")).toBool() && evaluate(formatPanel, QStringLiteral("formatsDiffer()")).toBool());
		CHECK(evaluate(formatPanel, QStringLiteral("resetFormats()")).toBool());
		settle();
		CHECK(evaluate(formatPanel, QStringLiteral("format")).toString() == QStringLiteral("original"));
		CHECK(!evaluate(formatPanel, QStringLiteral("formatsDiffer()")).toBool());
		CHECK(warnings == 0);
		std::printf("Independent watch checks=%d warnings=%d\n", checks, warnings);
		return warnings == 0 ? 0 : 1;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "FAILED after %d checks: %s\n", checks, error.what());
		return 1;
	}
}

#include "IndependentWatch.moc"
