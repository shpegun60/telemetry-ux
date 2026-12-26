// Several Plots over one provider (LP-2, UX 1.4.0): each draws what is dropped on it
// or typed in its "+ Value" - all of it or nothing, against its own free curves, one
// step of Undo, the Watchlist left alone - and what the Watchlist does not read is
// read for it. The host joins a Plot's own curves (WatchTraces::newPlot) in every way
// the panel takes them; none of them may draw on the provider's first Plot. Over a
// real TCP connection to the demo device, with a drag's own events. MIT.
#include <Telemetry/UX/PathCompletion.hpp>
#include <Telemetry/UX/PlotFeed.hpp>
#include <Telemetry/UX/QtConnectionBinding.hpp>
#include <Telemetry/UX/TreeDrops.hpp>
#include <Telemetry/UX/UndoHistory.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <integration/qt/ConnectionSession.hpp>
#include "Drags.hpp"
#include "TcpDemoServer.hpp"
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {
namespace ux = telemetry::ux;
namespace host = telemetry::integration::qt;
using namespace drags;
unsigned held = 0, broken = 0;
void expect(const char* what, bool good, int line)
{
	++held;
	if (!good) {
		++broken;
		std::fprintf(stderr, "Several Plots check %u line %d: %s\n", held, line, what);
	}
}
void same(const char* what, const QString& got, const QString& want, int line)
{
	expect(what, got == want, line);
	if (got != want)
		std::fprintf(stderr, "        \"%s\"\n        \"%s\" was wanted\n", qPrintable(got), qPrintable(want));
}
#define EXPECT(what, good) expect(what, (good), __LINE__)
#define SAME(what, got, want) same(what, (got), QStringLiteral(want), __LINE__)

// A program's own feed over a Plot of the provider: it lists no paths by itself.
class OwnFeed final : public ux::PlotFeed {
public:
	explicit OwnFeed(ux::WatchTraces* traces) : traces_(traces) {}
	ux::WatchTraces* traces() const override { return traces_; }
	bool canAdd() const override { return true; }

private:
	ux::WatchTraces* traces_;
};

// As QML asks for it.
template <class Facet>
Facet* forPlot(Facet* facet, ux::WatchTraces* traces)
{
	Facet* out = nullptr;
	QMetaObject::invokeMethod(facet, "forPlot", Q_RETURN_ARG(Facet*, out), Q_ARG(telemetry::ux::WatchTraces*, traces));
	return out;
}
QString words(QQuickItem* plot, const char* name)
{
	auto* text = find(plot, QString::fromLatin1(name));
	return text && text->isVisible() ? text->property("text").toString() : QString{};
}
} // namespace

unsigned dropsOnSeveralPlots()
{
	inspector_qml::TcpDemoServer peer;
	EXPECT("listens", peer.listen());
	host::ConnectionSession connection;
	ux::QtConnectionBinding presentation{&connection};
	auto* provider = presentation.createProvider();
	ux::UndoHistory history, other, own;
	provider->setHistory(&history);
	waitFor([&] { return !peer.hasClient(); });
	connection.connectTcpReference(QStringLiteral("127.0.0.1"), peer.port());
	EXPECT("connected", waitFor([&] { return connection.ready() && provider->connected() && provider->endpoints()->rowCount() > 0; }));
	// This device has no ReadMany.
	provider->setWatchIndividual(true);
	const auto ua = QStringLiteral("measure/Voltage.Ua"), ub = QStringLiteral("measure/Voltage.Ub"),
	           uc = QStringLiteral("measure/Voltage.Uc"), offset = QStringLiteral("device/Offset"),
	           mode = QStringLiteral("device/Mode");
	auto* first = qobject_cast<ux::WatchTraces*>(provider->watchTraces());
	auto plots = std::make_unique<QObject>();
	auto* second = first->newPlot(plots.get());
	auto third = std::make_unique<QObject>();
	auto* leaving = first->newPlot(third.get());
	auto* fourth = first->newPlot(plots.get());
	auto* fifth = first->newPlot(plots.get());
	auto* sixth = first->newPlot(plots.get());
	OwnFeed ownFeed{first};

	QQmlEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("device"), provider);
	engine.rootContext()->setContextProperty(QStringLiteral("second"), second);
	engine.rootContext()->setContextProperty(QStringLiteral("third"), leaving);
	engine.rootContext()->setContextProperty(QStringLiteral("fourth"), fourth);
	engine.rootContext()->setContextProperty(QStringLiteral("fifth"), fifth);
	engine.rootContext()->setContextProperty(QStringLiteral("sixth"), sixth);
	engine.rootContext()->setContextProperty(QStringLiteral("ownFeed"), &ownFeed);
	QQmlComponent component(&engine);
	component.setData(R"qml(
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Telemetry.UX
ApplicationWindow {
    width: 1500; height: 1000; visible: true
    color: Theme.surfaceWindow
    GridLayout {
        anchors.fill: parent
        columns: 3
        TracePlot { objectName: "plot1"; provider: device; Layout.fillHeight: true; Layout.fillWidth: true }
        TracePlot { objectName: "plot2"; provider: device; traces: second; Layout.fillHeight: true; Layout.fillWidth: true }
        TracePlot { objectName: "plot3"; plot: device.plot.forPlot(third); drops: device.drops; Layout.fillHeight: true; Layout.fillWidth: true }
        TracePlot { objectName: "plot4"; traces: fourth; drops: device.drops; Layout.fillHeight: true; Layout.fillWidth: true }
        TracePlot { objectName: "plot5"; traces: fifth; watch: device.watch; Layout.fillHeight: true; Layout.fillWidth: true }
        TracePlot { objectName: "plot6"; provider: device; plot: device.plot.forPlot(sixth); Layout.fillHeight: true; Layout.fillWidth: true }
        TracePlot { objectName: "plot7"; provider: device; plot: ownFeed; Layout.fillHeight: true; Layout.fillWidth: true }
    }
    // As a host's dock makes its curves.
    Item { id: dock; objectName: "dock"; readonly property var curves: device.plot.traces ? device.plot.traces.newPlot(dock) : null }
}
)qml", QUrl(QStringLiteral("several-plots.qml")));
	std::unique_ptr<QObject> object(component.create());
	auto* window = qobject_cast<QQuickWindow*>(object.get());
	EXPECT("the window", window && QTest::qWaitForWindowExposed(window));
	if (!window) {
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
		std::abort();
	}
	QTest::qWait(150);
	QQuickItem* plot[8]{};
	for (int i = 1; i <= 7; ++i)
		plot[i] = window->findChild<QQuickItem*>(QStringLiteral("plot%1").arg(i));
	const auto hover = [&](int which, QMimeData* data) {
		enter(window, centre(plot[which]), data);
		return words(plot[which], "plotDropText");
	};
	const auto release = [&](int which, QMimeData* data) { drop(window, centre(plot[which]), data); };
	const auto empty = [&](const QList<ux::WatchTraces*>& all) {
		for (auto* traces : all)
			if (!traces->plotted().isEmpty())
				return false;
		return true;
	};

	// ---- `provider` and the Plot's own traces ----
	std::unique_ptr<QMimeData> one(payload({item("member", "measure/Voltage.Ua")}));
	SAME("the frame, before the release", hover(2, one.get()), "Drop to plot measure/Voltage.Ua");
	release(2, one.get());
	EXPECT("drawn on the Plot it fell on", second->plotted() == QStringList{ua} && empty({first, leaving, fourth, fifth}));
	EXPECT("the Watchlist is left alone, the value read for the Plot", provider->watchCount() == 0 && provider->plotReadCount() == 1);
	EXPECT("one step, though the host gave the Plot no history", history.count() == 1 &&
	       history.undoText() == QStringLiteral("Plot measure/Voltage.Ua"));
	provider->refreshWatch();
	EXPECT("its readings come", waitFor([&] { return second->count(ua) > 0 && !provider->watchActive() && !provider->watchPending(); }));
	EXPECT("Undo takes it off, and it is no longer read", history.undo() && second->plotted().isEmpty() && provider->plotReadCount() == 0);
	EXPECT("Redo", history.redo() && second->plotted() == QStringList{ua} && provider->plotReadCount() == 1);

	// ---- its "+ Value" ----
	auto* chip = find(plot[2], QStringLiteral("plotAddChip"));
	EXPECT("offered", chip && chip->isVisible() && chip->property("usable").toBool());
	// Insert opens it, the path is typed; what the line under it says.
	const auto type = [&](int which, const QString& path) {
		QMetaObject::invokeMethod(plot[which], "forceActiveFocus");
		QTest::keyClick(window, Qt::Key_Insert);
		QTest::qWait(60);
		auto* add = find(plot[which], QStringLiteral("plotAddChip"));
		if (!add || !add->property("open").toBool())
			return QStringLiteral("it did not open");
		for (const auto letter : path.toLatin1())
			QTest::keyClick(window, letter);
		QTest::qWait(200);
		return words(plot[which], "plotAddCheck");
	};
	// Enter, and the row left as it was found.
	const auto take = [&] {
		QTest::keyClick(window, Qt::Key_Return);
		QTest::qWait(60);
		QTest::keyClick(window, Qt::Key_Escape);
		QTest::keyClick(window, Qt::Key_Escape);
		QTest::qWait(30);
	};
	SAME("what Enter does, against this Plot's room", type(2, ub), "Enter plots measure/Voltage.Ub · 15 free curves of 16");
	take();
	EXPECT("plotted there", second->plotted() == (QStringList{ua, ub}) && first->plotted().isEmpty() && provider->watchCount() == 0);
	// The rows of its list are marked by what is on this Plot.
	auto* feed = forPlot(provider->plot(), second);
	ux::PathCompletion completion;
	completion.setTarget(ux::PathCompletion::Target::Plot);
	const auto note = [&](QObject* source, const QString& path) {
		completion.setSource(source);
		completion.setText(QStringLiteral("measure/Voltage."));
		for (int row = 0; row < completion.rowCount(); ++row)
			if (completion.get(row).value(QStringLiteral("path")).toString() == path)
				return completion.get(row).value(QStringLiteral("note")).toString();
		return QStringLiteral("no such row");
	};
	SAME("on this Plot", note(feed, ua), "on Plot");
	SAME("not on it", note(feed, uc), "");
	SAME("nor on the provider's first", note(provider, ua), "");
	completion.setSource(nullptr);

	// ---- all or nothing, against this Plot's free curves ----
	const auto four = QStringList{QStringLiteral("data/Samples[0]"), QStringLiteral("data/Samples[1]"),
	                              QStringLiteral("data/Samples[2]"), QStringLiteral("data/Samples[3]")};
	EXPECT("six curves on it", second->plotMany(four).value(QStringLiteral("added")).toInt() == 4 && provider->plotReadCount() == 6);
	std::unique_ptr<QMimeData> nested(payload({item("field", "data/Nested")}));
	SAME("refused in words before the release", hover(2, nested.get()), "Can't plot 13 values: this Plot has 10 free curves of its 16.");
	release(2, nested.get());
	SAME("and after it", words(plot[2], "plotNoticeText"), "Can't plot 13 values: this Plot has 10 free curves of its 16.");
	EXPECT("nothing changed", second->plotted().size() == 6 && first->plotted().isEmpty() && provider->watchCount() == 0 &&
	       provider->plotReadCount() == 6);
	second->unplotMany(four);

	// ---- one value on two Plots ----
	SAME("the first takes what the second has", hover(1, one.get()), "Drop to plot measure/Voltage.Ua");
	release(1, one.get());
	EXPECT("on both", first->plotted() == QStringList{ua} && second->plotted().size() == 2);
	EXPECT("and read once", provider->plotReadCount() == 2);
	SAME("a second time on the same", hover(2, one.get()), "measure/Voltage.Ua is on the Plot already.");
	leave(window);
	first->unplot(ua);
	EXPECT("off one, the other goes on being read", provider->plotReadCount() == 2);
	// Into the Watchlist: it reads it; out again, the Plot does.
	provider->addWatchPaths({ua});
	EXPECT("the Watchlist reads it", provider->watchCount() == 1 && provider->plotReadCount() == 1);
	provider->removeWatch(0);
	EXPECT("and then the Plot again", provider->watchCount() == 0 && provider->plotReadCount() == 2);

	// ---- the other ways a host may join them ----
	std::unique_ptr<QMimeData> another(payload({item("field", "device/Offset")}));
	SAME("its feed as `plot`, the provider's drops", hover(3, another.get()), "Drop to plot device/Offset");
	release(3, another.get());
	EXPECT("there", leaving->plotted() == QStringList{offset} && empty({first, fourth, fifth}) && second->plotted().size() == 2);
	auto* offered = find(plot[3], QStringLiteral("plotAddChip"));
	EXPECT("\"+ Value\" there too", offered && offered->isVisible());
	std::unique_ptr<QMimeData> state(payload({item("field", "device/Mode")}));
	SAME("the traces and the provider's drops, no feed", hover(4, state.get()), "Drop to plot device/Mode");
	release(4, state.get());
	EXPECT("there", fourth->plotted() == QStringList{mode} && first->plotted().isEmpty() && provider->plotReadCount() == 4);

	// The provider and the Plot's own feed: "+ Value" speaks of that Plot too, here
	// with the first one full, and one of its curves typed.
	QStringList sixteen;
	for (int i = 0; i < 16; ++i)
		sixteen << QStringLiteral("data/Samples[%1]").arg(i);
	EXPECT("the first is full", first->plotMany(sixteen.mid(0, 15) << uc).value(QStringLiteral("added")).toInt() == 16);
	SAME("the provider and the Plot's own feed", type(6, uc), "Enter plots measure/Voltage.Uc · 16 free curves of 16");
	take();
	EXPECT("there", sixth->plotted() == QStringList{uc} && first->plotted().size() == 16);
	SAME("it is on this Plot now", type(6, uc), "measure/Voltage.Uc is on the Plot already.");
	take();
	first->unplotMany(first->plotted());
	sixth->unplot(uc);
	// A feed of the program's own over the first: the provider lists what is typed, as it did.
	type(7, QStringLiteral("measure/"));
	auto* row = find(plot[7], QStringLiteral("plotAddRow"));
	auto* listed = row ? qobject_cast<ux::PathCompletion*>(row->property("completion").value<QObject*>()) : nullptr;
	EXPECT("a feed of the program's own keeps the provider's list", listed && listed->paths() == QStringList{QStringLiteral("measure/Voltage")});
	QTest::keyClick(window, Qt::Key_Escape);
	QTest::keyClick(window, Qt::Key_Escape);
	QTest::qWait(30);

	// A host with the Watchlist alone: what is dropped joins it and is drawn from
	// there - all of it or nothing, and the frame says which before the release.
	std::unique_ptr<QMimeData> nineteen(payload({item("group", "measure"), item("group", "device"), item("field", "data/Nested")}));
	SAME("more than the Plot takes", hover(5, nineteen.get()), "Can't plot 19 values: this Plot has 16 free curves of its 16.");
	release(5, nineteen.get());
	EXPECT("the Watchlist is as it was", provider->watchCount() == 0 && fifth->plotted().isEmpty());
	std::unique_ptr<QMimeData> command(payload({item("command", "control/Calibrate")}));
	SAME("a Command", hover(5, command.get()), "control/Calibrate is a Command: the Watchlist takes Fields. Add it to the Batch.");
	release(5, command.get());
	EXPECT("is not taken", fifth->plotted().isEmpty());
	std::unique_ptr<QMimeData> last(payload({item("member", "measure/Voltage.Uc")}));
	SAME("one value", hover(5, last.get()), "Drop to add measure/Voltage.Uc to the Watchlist and plot it");
	release(5, last.get());
	EXPECT("joins it and is drawn here", provider->watchPaths().contains(uc) && fifth->plotted() == QStringList{uc} && first->plotted().isEmpty());

	// A curve that is here already, though the Watchlist does not read it, takes no
	// place: two values are new, and two places free.
	provider->clearWatch();
	fifth->unplot(uc);
	EXPECT("fourteen curves, one of them of the struct, nothing watched",
	       fifth->plotMany(sixteen.mid(0, 13) << ua).value(QStringLiteral("added")).toInt() == 14 && provider->watchCount() == 0);
	std::unique_ptr<QMimeData> whole(payload({item("field", "measure/Voltage")}));
	SAME("what is here already takes no place", hover(5, whole.get()), "Drop to add measure/Voltage to the Watchlist and plot it");
	release(5, whole.get());
	EXPECT("all three are drawn", fifth->plotted().size() == 16 && provider->watchCount() == 3);
	provider->clearWatch();
	fifth->unplotMany({ub, uc});
	fifth->plotMany({sixteen.at(13)});
	SAME("two values for one place", hover(5, whole.get()), "Can't plot 2 values: this Plot has 1 free curves of its 16.");
	release(5, whole.get());
	EXPECT("the Watchlist is as it was", provider->watchCount() == 0 && fifth->plotted().size() == 15);

	// ---- the steps ----
	fourth->setHistory(&own);
	provider->setHistory(&other);
	EXPECT("a new history is every Plot's, but of one with its own", second->history() == &other && fourth->history() == &own);
	second->unplot(ub);
	EXPECT("and takes its steps", other.count() == 1);

	// ---- the facets ----
	EXPECT("one feed for one Plot", feed && feed == forPlot(provider->plot(), second) && feed == forPlot(feed, second) &&
	       feed->traces() == second && feed->history() == &other);
	EXPECT("its own for its own", forPlot(provider->plot(), first) == provider->plot() && forPlot(feed, first) == provider->plot() &&
	       forPlot(provider->drops(), first) == provider->drops());
	ux::WatchTraces samples;
	EXPECT("none for readings of a program's own", !forPlot(provider->plot(), &samples) && !forPlot(provider->drops(), &samples) &&
	       !forPlot<ux::PlotFeed>(provider->plot(), nullptr));
	// A Plot whose curves came from a project before its panel asked.
	auto* restored = first->newPlot(plots.get());
	restored->restore({{QStringLiteral("plotted"), QStringList{QStringLiteral("device/Counter")}}});
	const int before = provider->plotReadCount();
	EXPECT("its feed", forPlot(provider->plot(), restored));
	EXPECT("they are read", waitFor([&] { return provider->plotReadCount() == before + 1; }));

	// ---- a host's binding on newPlot() ----
	auto* dock = window->findChild<QObject*>(QStringLiteral("dock"));
	const auto curves = [&] { return qobject_cast<ux::WatchTraces*>(dock->property("curves").value<QObject*>()); };
	auto* made = curves();
	EXPECT("a dock's curves", made && made->plot(ua).isEmpty());
	provider->setAllowMutations(true);
	provider->setAllowMutations(false);
	EXPECT("stay when the device's state changes", curves() == made && dock->children().size() == 1);

	// ---- a Plot closed ----
	plot[3]->setParentItem(nullptr);
	delete plot[3];
	third.reset();
	EXPECT("what it alone drew is no longer read", provider->plotReadCount() == before);
	QTest::qWait(30);
	object.reset();
	connection.disconnect();
	if (broken) {
		std::fprintf(stderr, "Several Plots: %u of %u checks failed\n", broken, held);
		std::abort();
	}
	return held;
}
