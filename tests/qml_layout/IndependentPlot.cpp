// The live Plot over a program's own samples (UX-4e, the owner's Q12 and the
// approval's condition 3). The design's AnalyzerPlot: a PlotFeed with a
// WatchTraces of its own that the program appends numbers to - one sample at
// a time and a burst at once - and TracePlot draws it with no provider, no
// session, no WatchFrame and no protocol ID. What is held: the curve is drawn,
// the time base is the traces' own steady clock, one notification per call,
// the ten minutes, the 65,536 readings of a path, and the 256 MB of all of
// them, the plotted kept last. MIT.
#include "../support/PlotBatchFakes.hpp"
#include "Telemetry/UX/PlotFeed.hpp"
#include "Telemetry/UX/QmlTypes.hpp"
#include "Telemetry/UX/TreeDrops.hpp"
#include "Telemetry/UX/WatchTraces.hpp"
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtGui/QColor>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <cmath>
#include <cstdio>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace ux = telemetry::ux;

namespace {
int checks = 0, warnings = 0;
void check(bool condition, const char* expression, int line)
{
	++checks;
	if (!condition)
		throw std::runtime_error(std::string(expression) + " (line " + std::to_string(line) + ")");
}
#define CHECK(x) check(bool(x), #x, __LINE__)

// powerAnalyzer's own measurements on the live Plot (the design, 3.7): the
// program calls add() for each new pair of samples. Nothing here names a
// WatchFrame, a series ID or a membership.
class AnalyzerPlot final : public ux::PlotFeed {
	Q_OBJECT
public:
	static inline const QString voltage = QStringLiteral("analyzer/U1"), current = QStringLiteral("analyzer/I1");
	AnalyzerPlot() : traces_(new ux::WatchTraces(this))
	{
		traces_->setUnit(voltage, QStringLiteral("V"));
		traces_->plotMany({voltage, current});
	}
	ux::WatchTraces* traces() const override { return traces_; }
	// The pair sampled at ns (the traces' steady clock).
	void add(qint64 ns, double u1, double i1)
	{
		traces_->append(voltage, ux::TraceReading{ns, u1});
		traces_->append(current, ux::TraceReading{ns, i1});
	}

private:
	ux::WatchTraces* traces_;
};

// A device's drops as a backend with one Plot has them: it is not asked which.
class OnePlotDrops final : public ux::TreeDrops {
public:
	int times = 0;
	QVariantMap plan(const QVariantList& items, const QString&) const override
	{
		return {{QStringLiteral("status"), QStringLiteral("ok")}, {QStringLiteral("count"), int(items.size())}};
	}
	QVariantMap drop(const QVariantList& items, const QString& target) override
	{
		++times;
		auto done = plan(items, target);
		done.insert(QStringLiteral("added"), int(items.size()));
		return done;
	}
};

QQuickItem* named(QQuickItem* root, const char* name)
{
	if (root->objectName() == QLatin1String(name) && root->isVisible())
		return root;
	for (auto* child : root->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}
QQuickItem* shown(QQuickItem* root, const char* name)
{
	auto* found = named(root, name);
	if (!found)
		throw std::runtime_error(std::string("not shown: ") + name);
	return found;
}
QList<QQuickItem*> all(QQuickItem* root, const char* name)
{
	QList<QQuickItem*> out;
	if (root->objectName() == QLatin1String(name) && root->isVisible())
		out.push_back(root);
	for (auto* child : root->childItems())
		out += all(child, name);
	return out;
}
void settle(int milliseconds = 60)
{
	QCoreApplication::processEvents();
	QTest::qWait(milliseconds);
	QCoreApplication::processEvents();
}
// Pixels of the grabbed image inside area that are within 40 of colour.
int pixelsNear(const QImage& image, const QRectF& area, const QColor& colour)
{
	int found = 0;
	for (int y = std::max(0, int(area.top())); y < std::min(image.height(), int(area.bottom())); ++y)
		for (int x = std::max(0, int(area.left())); x < std::min(image.width(), int(area.right())); ++x) {
			const QColor pixel = image.pixelColor(x, y);
			if (std::abs(pixel.red() - colour.red()) + std::abs(pixel.green() - colour.green()) +
			        std::abs(pixel.blue() - colour.blue()) < 40)
				++found;
		}
	return found;
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(text));
	});
	try {
		AnalyzerPlot analyzer;
		auto* traces = analyzer.traces();
		QQmlApplicationEngine engine;
		engine.rootContext()->setContextProperty(QStringLiteral("analyzerPlot"), &analyzer);
		engine.load(QUrl(QStringLiteral("qrc:/IndependentPlot.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		CHECK(window && QTest::qWaitForWindowExposed(window));
		settle();
		auto* content = window->contentItem();
		auto* tracePlot = window->findChild<QObject*>(QStringLiteral("ownPlot"));
		CHECK(tracePlot);
		// No provider: the panel was given the feed alone, and draws its traces.
		CHECK(!tracePlot->property("provider").isValid() || tracePlot->property("provider").isNull());
		CHECK(tracePlot->property("traces").value<QObject*>() == traces);
		// Two curves plotted, nothing read yet: it says it is waiting.
		CHECK(traces->plotted() == QStringList({AnalyzerPlot::voltage, AnalyzerPlot::current}));
		CHECK(shown(content, "plotWaiting") && !named(content, "plotView"));
		CHECK(!traces->anchor().monotonicNs);

		// One sample at a time, as a program delivers them: fifty pairs, a
		// tenth of a second apart, the last a tenth of a second ago.
		const qint64 now = ux::WatchTraces::nowNs();
		for (int i = 0; i < 50; ++i)
			analyzer.add(now - qint64(50 - i) * 100'000'000, 230.0 + std::sin(i * 0.3) * 4.0,
			             i == 49 ? 5.25 : 5.0 + std::cos(i * 0.3));
		analyzer.add(now - 50'000'000, 230.5, 5.25);
		settle(400);
		CHECK(traces->count(AnalyzerPlot::voltage) == 51 && traces->count(AnalyzerPlot::current) == 51);
		// The time base: the traces' steady clock, and the wall clock at the
		// first reading as the anchor - never moved by the readings after it.
		CHECK(traces->anchor().monotonicNs > 0 && traces->anchor().monotonicNs >= now &&
		      std::abs(traces->anchor().utcMs - QDateTime::currentMSecsSinceEpoch()) < 5000);
		CHECK(traces->newestNs() == now - 50'000'000 &&
		      traces->readings(AnalyzerPlot::voltage)->front().ns == now - 5'000'000'000);
		CHECK(traces->latest(AnalyzerPlot::voltage).toDouble() == 230.5 && traces->latest(AnalyzerPlot::current).toDouble() == 5.25);
		// Drawn: the chips, the grid, both curves as raw lines, and their
		// colours on the canvas.
		CHECK(!named(content, "plotWaiting") && !named(content, "plotEmpty"));
		const auto chips = all(content, "plotChipName");
		CHECK(chips.size() == 2 && chips[0]->property("path").toString() == AnalyzerPlot::voltage &&
		      chips[1]->property("path").toString() == AnalyzerPlot::current);
		const auto values = all(content, "plotChipValue");
		CHECK(values.size() == 2 && values[0]->property("text").toString().toDouble() == 230.5 &&
		      values[1]->property("text").toString().toDouble() == 5.25);
		auto* view = shown(content, "plotView");
		CHECK(view->property("drawnCurves").toInt() == 2 && view->property("rawCurves").toInt() == 2);
		const auto image = window->grabWindow();
		const auto area = QRectF(view->mapToScene(QPointF()), QSizeF(view->width(), view->height()));
		CHECK(pixelsNear(image, area, QColor(0x58, 0xa6, 0xff)) > 30 && pixelsNear(image, area, QColor(0xf3, 0xb5, 0x62)) > 30);
		if (argc > 1) {
			QDir().mkpath(QString::fromLocal8Bit(argv[1]));
			CHECK(image.save(QDir(QString::fromLocal8Bit(argv[1])).filePath(QStringLiteral("independent-plot-760.png"))));
		}
		// A feed that cannot add offers no "+ Value", no drops and no
		// "Add to the Watchlist".
		CHECK(!tracePlot->property("adds").toBool() && !named(content, "plotAddChip") && !named(content, "plotAddRow"));

		// A burst: a thousand samples of a kilohertz source in one call is one
		// notification, one revision.
		{
			const QString path = QStringLiteral("analyzer/burst");
			std::vector<ux::TraceReading> burst;
			for (int i = 0; i < 1000; ++i)
				burst.push_back({now - 1'000'000'000 + qint64(i) * 1'000'000, std::sin(i * 0.05)});
			settle(60);
			QSignalSpy heard(traces, &ux::WatchTraces::appended);
			const auto revision = traces->revision();
			traces->append(path, std::span<const ux::TraceReading>(burst));
			CHECK(traces->revision() == revision + 1 && heard.count() == 0);
			settle(60);
			CHECK(heard.count() == 1 && traces->count(path) == 1000);
			// Several calls in one turn: each a revision, one signal for the turn.
			for (int i = 0; i < 3; ++i)
				traces->append(path, ux::TraceReading{now + qint64(i) * 1'000'000, 0.5});
			CHECK(traces->revision() == revision + 4);
			settle(60);
			CHECK(heard.count() == 2 && traces->count(path) == 1003);
			// Nothing to add changes nothing, tells no one.
			traces->append(path, std::span<const ux::TraceReading>{});
			traces->append(QString{}, ux::TraceReading{now, 1.0});
			CHECK(traces->revision() == revision + 4);
			settle(60);
			CHECK(heard.count() == 2);
			// A number a program gives is plottable at once, as any value.
			CHECK(traces->refusal(path).isEmpty() && traces->plot(path).isEmpty());
			traces->unplot(path);
			// No number breaks the line; a late sample joins at its place.
			traces->append(path, ux::TraceReading{now + 10'000'000, std::numeric_limits<double>::quiet_NaN()});
			CHECK(!traces->latest(path).isValid() && traces->count(path) == 1004);
			traces->append(path, ux::TraceReading{now - 500'500'000, 9.0});
			CHECK(traces->count(path) == 1005 && traces->readings(path)->at(500).value == 9.0);
			// And a reading more than ten minutes before the newest is not kept.
			traces->append(path, ux::TraceReading{now - 700'000'000'000, 1.0});
			CHECK(traces->count(path) == 1005 && traces->readings(path)->front().ns > now - 2'000'000'000);
		}

		// The window and the cap of a path, as for every trace: ten minutes...
		{
			const QString path = QStringLiteral("analyzer/ten-minutes");
			std::vector<ux::TraceReading> run;
			for (int i = 0; i <= 66'000; ++i) // eleven minutes at 100 Hz
				run.push_back({now - 660'000'000'000 + qint64(i) * 10'000'000, double(i)});
			traces->append(path, std::span<const ux::TraceReading>(run));
			const auto* kept = traces->readings(path);
			CHECK(kept && kept->back().ns - kept->front().ns <= ux::WatchTraces::keptNs &&
			      kept->size() > 59'000 && kept->size() < 61'000 && kept->back().value == 66'000.0);
		}
		// ...and 65,536 readings, the oldest first out.
		{
			const QString path = QStringLiteral("analyzer/dense");
			std::vector<ux::TraceReading> run;
			for (int i = 0; i < 100'000; ++i) // a megahertz, a tenth of a second
				run.push_back({now + qint64(i) * 1'000, double(i)});
			traces->append(path, std::span<const ux::TraceReading>(run));
			const auto* kept = traces->readings(path);
			CHECK(kept && kept->size() == ux::WatchTraces::keptReadings && kept->back().value == 99'999.0 &&
			      kept->front().value == double(100'000 - ux::WatchTraces::keptReadings));
		}
		// The frame-level route is not silent: a hand-built frame left at its
		// defaults (three statuses at -1) is drawn as a gap and says so, once.
		{
			ux::WatchTraces other;
			other.setPaths(1, {{1, QStringLiteral("frame/A")}});
			ux::WatchFrame frame;
			frame.phase = ux::WatchCompletionPhase::Current;
			frame.completed = ux::WatchTimestamp::now();
			frame.count = 1;
			const double value = 1.5;
			frame.rows[0].id = 1;
			frame.rows[0].value.type = {0, ux::WatchScalar::F64, 8, false};
			frame.rows[0].value.assign(reinterpret_cast<const std::byte*>(&value), 8);
			const int before = warnings;
			other.append(frame);
			other.append(frame);
			CHECK(warnings == before + 1 && !other.latest(QStringLiteral("frame/A")).isValid());
			warnings = before; // expected, once
		}
#if !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
		// All paths together: 257 paths of 65,536 readings are 16.9 million,
		// past the 16,777,216 of the cap. The oldest readings of values not
		// plotted go first; what is plotted stays whole. (A sanitizer build
		// leaves this out: it holds 270 MB of readings, 16 bytes each.)
		{
			traces->clear();
			const QString plotted = QStringLiteral("analyzer/cap/200");
			CHECK(traces->plot(plotted).isEmpty());
			std::vector<ux::TraceReading> run(ux::WatchTraces::keptReadings);
			for (int path = 0; path < 257; ++path) {
				for (std::size_t i = 0; i < run.size(); ++i)
					run[i] = {now + qint64(path) * 70'000'000 + qint64(i) * 1'000, double(i)};
				traces->append(QStringLiteral("analyzer/cap/%1").arg(path), std::span<const ux::TraceReading>(run));
			}
			CHECK(traces->total() <= ux::WatchTraces::keptTotal && traces->total() > ux::WatchTraces::keptTotal - 600);
			CHECK(traces->count(plotted) == int(ux::WatchTraces::keptReadings));
			CHECK(traces->count(QStringLiteral("analyzer/cap/0")) < int(ux::WatchTraces::keptReadings) &&
			      traces->count(QStringLiteral("analyzer/cap/256")) == int(ux::WatchTraces::keptReadings));
			// The two curves plotted since the start survived the clear and stay.
			CHECK(traces->plotted().contains(AnalyzerPlot::voltage));
			traces->clear();
			CHECK(traces->total() == 0);
		}
#endif
		settle(200);

		// "+ Value" over a feed alone (no provider, so no completion source): a
		// path typed and Enter go to the feed's own check and addPaths.
		{
			QQmlApplicationEngine second;
			ux::fakes::FakePlotFeed fake;
			second.rootContext()->setContextProperty(QStringLiteral("analyzerPlot"), &fake);
			second.load(QUrl(QStringLiteral("qrc:/IndependentPlot.qml")));
			CHECK(!second.rootObjects().isEmpty());
			auto* other = qobject_cast<QQuickWindow*>(second.rootObjects().first());
			CHECK(other && QTest::qWaitForWindowExposed(other));
			settle();
			CHECK(!named(other->contentItem(), "plotAddChip"));
			fake.setCanAdd(true);
			settle(100);
			auto* chip = shown(other->contentItem(), "plotAddChip");
			// Without a device its words are dimmed because they are off, and say so:
			// dimmed alone, they are a text too faint to read.
			auto* words = named(chip, "plotAddChipText");
			CHECK(words && words->isEnabled());
			fake.setConnected(false);
			settle();
			CHECK(!words->isEnabled());
			fake.setConnected(true);
			settle();
			CHECK(QMetaObject::invokeMethod(chip, "begin"));
			settle();
			auto* field = shown(other->contentItem(), "plotAddField");
			CHECK(field->hasActiveFocus());
			for (const QChar letter : QStringLiteral("analyzer/Wave"))
				QTest::keyClick(other, letter.toLatin1());
			settle(300);
			QTest::keyClick(other, Qt::Key_Return);
			settle(100);
			CHECK(fake.added().size() == 1 && fake.added().first() == QStringList{QStringLiteral("analyzer/Wave")});
			CHECK(fake.traces()->plotted() == QStringList{QStringLiteral("analyzer/Wave")});
			// A backend with one Plot: another on its readings is offered nothing, and
			// nothing is drawn on the first in its place.
			auto* plot = other->findChild<QQuickItem*>(QStringLiteral("ownPlot"));
			auto* another = fake.traces()->newPlot(&fake);
			CHECK(plot && plot->setProperty("traces", QVariant::fromValue(another)));
			settle();
			CHECK(!plot->property("adds").toBool() && !named(other->contentItem(), "plotAddChip"));
			// What a drag from the Device tree carries, as the panel reads it: JSON.
			const auto carried = [&](const char* function) {
				QQmlExpression asked(qmlContext(plot), plot,
				                     QLatin1String(function) + QStringLiteral("({ from: 'device', paths: ['analyzer/Wave'],"
				                                                              " items: [{ kind: 'field', path: 'analyzer/Wave' }] })"));
				const auto said = asked.evaluate();
				CHECK(!asked.hasError());
				return said;
			};
			const auto plan = carried("dropPlan").value<QJSValue>().toVariant().toMap();
			CHECK(plan.value(QStringLiteral("refused")).toBool() &&
			      plan.value(QStringLiteral("words")).toString() ==
			          QStringLiteral("Add these to the Watchlist first; the Plot draws what the Watchlist reads."));
			CHECK(!carried("dropPaths").toBool() && fake.added().size() == 1 && another->plotted().isEmpty());
			// The same with its drops, which know one Plot: given the feed too, the panel can
			// tell that these are another Plot's traces. Without it there is nothing to tell by, and
			// a host of one Plot that gives its traces and its drops has them, as always.
			OnePlotDrops drops;
			CHECK(plot->setProperty("drops", QVariant::fromValue<ux::TreeDrops*>(&drops)));
			settle();
			CHECK(!carried("dropPaths").toBool() && drops.times == 0);
			CHECK(plot->setProperty("plot", QVariant::fromValue<ux::PlotFeed*>(nullptr)));
			settle();
			CHECK(carried("dropPaths").toBool() && drops.times == 1);
		}

		// A burst after a pause (Q12): the pause closes at the earliest sample
		// after it; samples from before it leave it open.
		{
			ux::WatchTraces paused;
			const QString path = QStringLiteral("pause/A");
			const qint64 base = ux::WatchTraces::nowNs();
			paused.append(path, ux::TraceReading{base, 1.0});
			paused.breakAll();
			CHECK(paused.pauses().size() == 1 && !paused.pauses().back().toNs);
			const qint64 from = paused.pauses().back().fromNs;
			// Only samples from before the break: still no reading since it.
			std::vector<ux::TraceReading> old{{from - 3'000'000, 2.0}, {from - 1'000'000, 3.0}};
			paused.append(path, std::span<const ux::TraceReading>(old));
			CHECK(!paused.pauses().back().toNs);
			// A burst out of order, across the break: closes at its earliest sample after it.
			std::vector<ux::TraceReading> burst{{from + 9'000'000, 4.0}, {from + 2'000'000, 5.0}, {from + 5'000'000, 6.0}};
			paused.append(path, std::span<const ux::TraceReading>(burst));
			CHECK(paused.pauses().back().toNs == from + 2'000'000);
		}
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Independent plot FAILED after %d checks: %s\n", checks, error.what());
		return 1;
	}
	std::printf("Independent plot checks=%d warnings=%d\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}

#include "IndependentPlot.moc"
