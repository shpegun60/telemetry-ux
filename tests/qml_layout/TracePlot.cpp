// The live Plot (LP-1): every watched value's readings kept in a ring by its
// path - ten minutes, at most 65,536 - a read that brought no number breaking
// the line, the decoder the recording shares, and TracePlot drawing what is
// plotted: chips with the newest reading, the time of day under the grid,
// raw lines while two readings fall on a pixel or fewer and each pixel's
// extremes beyond, Follow moving the right edge with now and holding it when
// unticked, sixteen curves at most. Fed with frames as the provider's
// completed reads deliver them. MIT.
#include "../support/ColumnSizingChecks.hpp"
#include "Telemetry/UX/QmlTypes.hpp"
#include "Telemetry/UX/TraceFrame.hpp"
#include "Telemetry/UX/WatchTraces.hpp"
#include "Telemetry/UX/UndoHistory.hpp"
// Not in the library's headers: the view's own.
#include "../../lib/qml/Telemetry/UX/plot/FollowEdge.hpp"
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtGui/QClipboard>
#include <QtGui/QColor>
#include <QtCore/QFile>
#include <QtCore/QLocale>
#include <QtCore/QRegularExpression>
#include <QtGui/QWheelEvent>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QNativeGestureEvent>
#include <QtGui/QPainter>
#include <QtGui/QPointingDevice>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickPaintedItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace ux = telemetry::ux;

namespace {
int checks = 0, warnings = 0;
// A drag carried far past the window on purpose: the grab follows the pointer
// out of it, and QTest's note that the event is outside is no warning then.
bool pastTheWindow = false;
void check(bool condition, const char* expression, int line)
{
	++checks;
	if (!condition)
		throw std::runtime_error(std::string(expression) + " (line " + std::to_string(line) + ")");
}
#define CHECK(x) check(bool(x), #x, __LINE__)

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
	auto* found = root ? named(root, name) : nullptr;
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
void shot(QQuickWindow* window, int argc, char** argv, const QString& name)
{
	if (argc < 2)
		return;
	QDir().mkpath(QString::fromLocal8Bit(argv[1]));
	CHECK(window->grabWindow().save(QDir(QString::fromLocal8Bit(argv[1])).filePath(name + QStringLiteral(".png"))));
}
void click(QQuickWindow* window, QQuickItem* item)
{
	QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
	                  item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}
// A visible item whose text starts with prefix: a tooltip's words.
QQuickItem* withText(QQuickItem* root, const QString& prefix)
{
	if (root->isVisible() && root->property("text").toString().startsWith(prefix))
		return root;
	for (auto* child : root->childItems())
		if (auto* found = withText(child, prefix))
			return found;
	return nullptr;
}
// Every time label the view drew is whole: none cut at either edge.
bool labelsWhole(QQuickItem* view)
{
	const auto rects = view->property("timeLabelRects").toList();
	if (rects.isEmpty() || rects.size() != view->property("timeLabels").toStringList().size())
		return false;
	for (const auto& rect : rects)
		if (rect.toRectF().left() < 0 || rect.toRectF().right() > view->width())
			return false;
	return true;
}
void settle(int ms = 60)
{
	QCoreApplication::processEvents();
	QTest::qWait(ms);
	QCoreApplication::processEvents();
}

ux::WatchValueBits bits(ux::WatchScalar scalar, quint8 width, quint64 raw, bool enumeration = false)
{
	ux::WatchValueBits value;
	value.type = {7, scalar, width, enumeration};
	std::byte bytes[8];
	for (int i = 0; i < 8; ++i)
		bytes[i] = std::byte((raw >> (8 * i)) & 0xff);
	value.assign(bytes, width);
	return value;
}
quint64 floatBits(float number)
{
	quint32 out;
	std::memcpy(&out, &number, sizeof(out));
	return out;
}

struct Row {
	quint32 id, leaf;
	ux::WatchValueBits value;
};
// A completed read at ns, as the provider's observer gets it.
ux::WatchFrame frame(qint64 ns, std::initializer_list<Row> rows, bool answered = true)
{
	ux::WatchFrame out;
	out.completed = {ns, QDateTime::currentMSecsSinceEpoch() - (ux::WatchTraces::nowNs() - ns) / 1'000'000};
	out.phase = answered ? ux::WatchCompletionPhase::Current : ux::WatchCompletionPhase::Failed;
	out.native = {0, 0, 0, 0, 0};
	out.count = int(rows.size());
	int i = 0;
	for (const auto& row : rows) {
		auto& target = out.rows[std::size_t(i++)];
		target.id = row.id;
		target.leaf = row.leaf;
		target.itemStatus = 0;
		target.valueStatus = 0;
		target.value = row.value;
	}
	return out;
}

// The right edge of a Plot that follows (PL-3), on a clock of the check's own:
// readings every 60 ms give or take 6, the edge asked for 60 times a second.
void followEdge()
{
	constexpr qint64 ms = 1'000'000, start = 1'000'000 * ms, frame = 16'666'667;
	const auto arrivalAfter = [](qint64 at, int i) { return at + (60 + (i * 7919) % 13 - 6) * ms; };
	ux::FollowEdge edge;
	qint64 newest = 0, next = start, before = 0;
	int arrivals = 0;
	qint64 longest = 0, shortest = std::numeric_limits<qint64>::max();
	for (qint64 now = start; now < start + 5'000 * ms; now += frame) {
		for (; next <= now; next = arrivalAfter(next, arrivals++))
			edge.arrived(newest = next, next);
		const auto at = edge.at(newest, now);
		CHECK(at <= newest && at >= before);
		// Once it glides it moves by the time between two frames, never by a
		// reading's step: what the eye sees as smooth.
		if (now > start + 1'000 * ms) {
			longest = std::max(longest, at - before);
			shortest = std::min(shortest, at - before);
			CHECK(edge.moving() && now - at <= 90 * ms);
		}
		before = at;
	}
	CHECK(longest <= frame * 11 / 10 && shortest >= frame * 8 / 10);
	// Reading stops: the edge comes to rest on the newest reading and stays.
	const qint64 stopped = start + 5'000 * ms;
	CHECK(edge.at(newest, stopped + 200 * ms) == newest && !edge.moving());
	CHECK(edge.at(newest, stopped + 10'000 * ms) == newest && !edge.moving());
	// It goes on: straight to the first reading, never over the time between.
	const qint64 again = stopped + 10'000 * ms;
	edge.arrived(again, again);
	CHECK(edge.at(again, again) == again && !edge.moving());

	// A reading a second, or times by another clock: the step stays.
	ux::FollowEdge slow, elsewhere;
	for (int i = 1; i <= 20; ++i) {
		const qint64 now = start + i * 1'000 * ms, other = i * 60 * ms;
		slow.arrived(now, now);
		CHECK(slow.at(now, now + 500 * ms) == now && !slow.moving());
		elsewhere.arrived(other, start + other);
		CHECK(elsewhere.at(other, start + other + 5 * ms) == other && !elsewhere.moving());
	}
	// Cleared readings begin afresh, further back.
	edge.arrived(start, start);
	CHECK(edge.at(start, start) == start && !edge.moving());
}

// The curves where the processor draws them, paintCurves(). QPainter takes many
// times longer for one line with soft edges than for its parts, so a line is
// drawn in parts: the picture must be the whole line's all the same, and the
// time must not be.
void processorLines()
{
	constexpr int width = 600, height = 200, count = 290;
	const auto line = [](auto value) {
		QVector<QPointF> points;
		for (int i = 0; i < count; ++i)
			points << QPointF(10.3 + 2 * i, value(i));
		return points;
	};
	const auto noise = [](int i) { return 100.0 + (i * 7919) % 53 - 26; };
	const auto steep = line([](int i) { return i % 2 ? 190.4 : 9.7; });
	const auto noisy = line(noise);
	QVector<QPointF> stepped;
	for (int i = 0; i < count; i += 9) {
		if (!stepped.isEmpty())
			stepped << QPointF(10.3 + 2 * i, stepped.last().y());
		stepped << QPointF(10.3 + 2 * i, noise(i));
	}
	const QRectF all(0, 0, width, height), part(100.5, 80, 301.25, 40);
	struct Case {
		const char* name;
		std::vector<QVector<QPointF>> lines;
		QRectF clip;
	};
	const std::vector<Case> cases{
	    // Forty swings, what a quick wave does in a minute.
	    {"lively", {line([](int i) { return 100 + 80 * std::sin(i * 6.2832 * 40 / count); })}, all},
	    {"flat", {line([](int) { return 100.25; })}, all},
	    {"steep", {steep}, all},
	    {"noisy", {noisy}, all},
	    {"stepped", {stepped}, all},
	    // Out of its area to every side, as under a zoom or in a lane.
	    {"cut", {noisy}, part},
	    // Two runs with a gap between them, and a lone reading in it.
	    {"broken", {noisy.first(100), {QPointF(260, 100)}, noisy.sliced(150)}, all},
	};
	const auto draw = [&](qreal ratio, const auto& paint) {
		QImage image(int(width * ratio), int(height * ratio), QImage::Format_ARGB32_Premultiplied);
		image.setDevicePixelRatio(ratio);
		image.fill(Qt::transparent);
		QPainter painter(&image);
		painter.setRenderHint(QPainter::Antialiasing);
		paint(&painter);
		return image;
	};
	const auto curveOf = [](const Case& shape, qreal pen) {
		ux::TraceCurve curve;
		curve.color = QColor(88, 166, 255);
		curve.width = pen;
		curve.clip = shape.clip;
		curve.lines = shape.lines;
		return curve;
	};
	const auto whole = [](QPainter* painter, const ux::TraceCurve& curve) {
		painter->setClipRect(curve.clip);
		painter->setPen(QPen(curve.color, curve.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		for (const auto& points : curve.lines)
			points.size() == 1 ? painter->drawPoint(points.first()) : painter->drawPolyline(points.constData(), int(points.size()));
	};
	int largest = 0;
	for (const auto& shape : cases)
		for (const qreal ratio : {1.0, 1.25, 1.5, 2.0})
			// 1.8 and 2.6 are the Plot's, 2.6 a focused curve's.
			for (const qreal pen : {1.0, 1.8, 2.0, 2.6}) {
				const auto curve = curveOf(shape, pen);
				const QImage expected = draw(ratio, [&](QPainter* painter) { whole(painter, curve); });
				const QImage found = draw(ratio, [&](QPainter* painter) { ux::paintCurves(painter, {curve}); });
				int differs = 0, drawn = 0, stray = 0;
				for (int y = 0; y < found.height(); ++y)
					for (int x = 0; x < found.width(); ++x) {
						const QRgb a = found.pixel(x, y), b = expected.pixel(x, y);
						drawn += qAlpha(b) > 0;
						differs = std::max({differs, std::abs(qAlpha(a) - qAlpha(b)), std::abs(qRed(a) - qRed(b)),
						                    std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))});
						const double at = x / ratio;
						stray += qAlpha(a) && at > 212 && at < 305 && std::abs(at - 260) > 4;
					}
				if (differs > 2)
					throw std::runtime_error(std::string("the parts of a line show: ") + shape.name + " at " + std::to_string(ratio) +
					                         ", pen " + std::to_string(pen) + ": " + std::to_string(differs) + " of 255");
				CHECK(drawn > 50);
				// A gap is a gap: nothing between two runs but the lone reading.
				CHECK(stray == 0 || qstrcmp(shape.name, "broken") != 0);
				largest = std::max(largest, differs);
			}
	// The time, held loosely: the best of a few turns, against the whole line's in the same minute.
	const auto lively = curveOf(cases[0], 1.8);
	qint64 mine = std::numeric_limits<qint64>::max(), its = mine;
	for (int turn = 0; turn < 5; ++turn) {
		QElapsedTimer clock;
		draw(1.5, [&](QPainter* painter) {
			clock.start();
			ux::paintCurves(painter, {lively});
			mine = std::min(mine, clock.nsecsElapsed());
			painter->eraseRect(QRectF(0, 0, width, height));
			clock.start();
			whole(painter, lively);
			its = std::min(its, clock.nsecsElapsed());
		});
	}
	std::printf("Processor lines: at most %d of 255 from the whole line, %.2f ms where it takes %.2f\n", largest, double(mine) / 1e6,
	            double(its) / 1e6);
	CHECK(mine < its / 2);
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	// TraceView is a C++ type of the module: its registration is linked in.
	ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		const bool expected = pastTheWindow && text.contains(QStringLiteral("occurs outside target window"));
		if ((type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) && !expected)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(text));
	});
	try {
		followEdge();
		processorLines();
		using S = ux::WatchScalar;
		// The decoder the recording shares: a number a double holds exactly,
		// a finite float, a bool as 0 or 1, nothing else.
		CHECK(ux::plotValue(bits(S::Boolean, 1, 1)) == 1.0 && !ux::plotValue(bits(S::Boolean, 1, 2)));
		CHECK(ux::plotValue(bits(S::S8, 1, 0xff)) == -1.0 && ux::plotValue(bits(S::S16, 2, 0x8000)) == -32768.0);
		CHECK(ux::plotValue(bits(S::U64, 8, (quint64{1} << 53) - 1)) == double((quint64{1} << 53) - 1));
		CHECK(!ux::plotValue(bits(S::U64, 8, quint64{1} << 53)) && !ux::plotValue(bits(S::S64, 8, quint64{1} << 63)));
		CHECK(ux::plotValue(bits(S::F32, 4, floatBits(1.5f))) == 1.5 &&
		      !ux::plotValue(bits(S::F32, 4, floatBits(std::numeric_limits<float>::quiet_NaN()))));
		CHECK(!ux::plotValue(ux::WatchValueBits{}));

		ux::WatchTraces traces;
		// The Plot's changes go to a history, as a provider gives its own (UR-1).
		ux::UndoHistory history;
		traces.setHistory(&history);
		CHECK(traces.history() == &history);
		constexpr quint64 gain = 3 | quint64{1} << 32;
		traces.setPaths(1, {{1, QStringLiteral("device.Voltage")}, {2, QStringLiteral("device.Ready")}, {gain, QStringLiteral("device.Config.Gain")}},
		                {{QStringLiteral("device.Ready"), true}});
		// Thirty seconds of readings, two a second, whether plotted or not.
		const qint64 now = ux::WatchTraces::nowNs();
		for (int i = 0; i < 60; ++i)
			traces.append(frame(now - 30'000'000'000 + qint64(i) * 500'000'000,
			                    {{1, 0, bits(S::F32, 4, floatBits(1.0f + float(i) * 0.1f))},
			                     {2, 0, bits(S::Boolean, 1, quint64((i / 10) % 2))},
			                     {3, 1, bits(S::S16, 2, quint64(qint16(-100 + i)) & 0xffff)}}));
		CHECK(traces.count(QStringLiteral("device.Voltage")) == 60 && traces.count(QStringLiteral("device.Ready")) == 60 &&
		      traces.count(QStringLiteral("device.Config.Gain")) == 60);
		CHECK(traces.latest(QStringLiteral("device.Config.Gain")).toDouble() == -41.0 && traces.categorical(QStringLiteral("device.Ready")) &&
		      !traces.categorical(QStringLiteral("device.Voltage")));
		CHECK(traces.anchor().monotonicNs == now - 30'000'000'000 && traces.newestNs() == now - 500'000'000);
		// A read that failed keeps its place but brings no number.
		traces.append(frame(now - 400'000'000, {{1, 0, bits(S::F32, 4, floatBits(9.0f))}}, false));
		CHECK(traces.count(QStringLiteral("device.Voltage")) == 61 && !traces.latest(QStringLiteral("device.Voltage")).isValid());
		// A row whose key no path has is not kept.
		traces.append(frame(now - 300'000'000, {{9, 0, bits(S::F32, 4, floatBits(1.0f))}}));
		CHECK(traces.readings(QStringLiteral("device.Missing")) == nullptr);

		QQmlApplicationEngine engine;
		engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &traces);
		engine.load(QUrl(QStringLiteral("qrc:/TracePlot.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		CHECK(window && QTest::qWaitForWindowExposed(window));
		settle();
		auto* content = window->contentItem();
		// Nothing plotted: how to plot, and no empty grid.
		CHECK(shown(content, "plotEmpty") && !named(content, "plotView") && !named(content, "plotLegend"));
		// Readings alone, with nothing that reads for the Plot: the Device tree has nowhere to put a value.
		CHECK(window->findChild<QObject*>(QStringLiteral("tracePlot"))->property("emptyText").toString() ==
		      QStringLiteral("Add a value from the Watchlist to plot it."));
		shot(window, argc, argv, QStringLiteral("trace-plot-empty-760"));
		// Rows have no grip: the empty Plot says that they can be dragged, and
		// a drag from the Device tree says it joins the Watchlist first.
		auto* tracePlot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
		CHECK(tracePlot && shown(content, "plotEmptyHint")->property("text").toString() ==
		                       QStringLiteral("Right-click a row and choose Plot, press Ctrl+P, or drag rows here."));
		const auto dropWords = [&](const QString& from, const QStringList& paths) {
			QVariant words;
			CHECK(QMetaObject::invokeMethod(tracePlot, "dropWords", Q_RETURN_ARG(QVariant, words),
			                                Q_ARG(QVariant, QVariant(QVariantMap{{QStringLiteral("from"), from}, {QStringLiteral("paths"), paths}}))));
			return words.toString();
		};
		CHECK(dropWords(QStringLiteral("device"), {QStringLiteral("device.Config")}) ==
		      QStringLiteral("Drop to add device.Config to the Watchlist and plot it"));
		CHECK(dropWords(QStringLiteral("device"), {QStringLiteral("device.A"), QStringLiteral("device.B"), QStringLiteral("device.C")}) ==
		      QStringLiteral("Drop to add 3 to the Watchlist and plot them"));
		CHECK(dropWords(QStringLiteral("watchlist"), {QStringLiteral("device.Voltage"), QStringLiteral("device.Ready")}) ==
		      QStringLiteral("Drop to plot 2 values"));
		const double headerBefore = shown(content, "plotFollow")->parentItem()->height();

		// Plotted before anything is read: it says it is waiting.
		traces.setPaths(4, {{1, QStringLiteral("device.Voltage")}, {2, QStringLiteral("device.Ready")},
		                    {gain, QStringLiteral("device.Config.Gain")}, {8, QStringLiteral("device.Later")}},
		                {{QStringLiteral("device.Ready"), true}}, now - 450'000'000);
		CHECK(traces.plot(QStringLiteral("device.Later")).isEmpty());
		settle(400);
		CHECK(shown(content, "plotWaiting")->property("text").toString() ==
		      QStringLiteral("Waiting for the first reading of device.Later…") && !named(content, "plotView"));
		traces.unplot(QStringLiteral("device.Later"));
		settle();

		// Plotted: a chip with its path and newest reading, the grid, the
		// time of day under it.
		CHECK(traces.plot(QStringLiteral("device.Voltage")).isEmpty() && traces.plot(QStringLiteral("device.Ready")).isEmpty());
		CHECK(traces.colorIndex(QStringLiteral("device.Voltage")) == 0 && traces.colorIndex(QStringLiteral("device.Ready")) == 1);
		CHECK(traces.plot(QStringLiteral("device.Voltage")).isEmpty() && traces.plotted().size() == 2);
		traces.append(frame(now - 200'000'000, {{1, 0, bits(S::F32, 4, floatBits(7.25f))}, {2, 0, bits(S::Boolean, 1, 1)}}));
		settle(400);
		CHECK(!named(content, "plotEmpty"));
		const auto chips = all(content, "plotChipName");
		CHECK(chips.size() == 2 && chips[0]->property("path").toString() == QStringLiteral("device.Voltage"));
		const auto values = all(content, "plotChipValue");
		CHECK(values.size() == 2 && values[0]->property("text").toString() == QStringLiteral("7.25") &&
		      values[1]->property("text").toString() == QStringLiteral("true"));
		auto* view = shown(content, "plotView");
		CHECK(view->property("following").toBool() && view->property("spanSeconds").toDouble() == 60.0);
		CHECK(view->property("drawnCurves").toInt() == 2 && view->property("rawCurves").toInt() == 2);
		// VL-3f: one unit names the shared axis and heads the CSV column; a
		// multiplier or a second unit takes the title away, the second unit
		// said once.
		{
			CHECK(view->property("axisTitle").toString().isEmpty());
			traces.setUnit(QStringLiteral("device.Voltage"), QStringLiteral("V"));
			settle(200);
			CHECK(view->property("axisTitle").toString() == QStringLiteral("V"));
			auto* title = shown(content, "plotAxisTitle");
			CHECK(title && title->property("text").toString() == QStringLiteral("V"));
			// The chip: the number alone and the unit in the secondary ink
			// after it; a reading past the device's range in the warning ink
			// after the glyph, its words in the description (VL-3f §9.5).
			QQuickItem* voltageChip = nullptr;
			for (auto* chip : all(content, "plotChip"))
				if (chip->property("path").toString() == QStringLiteral("device.Voltage"))
					voltageChip = chip;
			CHECK(voltageChip != nullptr);
			if (voltageChip) {
				auto* chipUnit = shown(voltageChip, "plotChipUnit");
				CHECK(chipUnit && chipUnit->property("text").toString() == QStringLiteral("V") &&
				      !shown(voltageChip, "plotChipValue")->property("text").toString().endsWith(QStringLiteral(" V")));
				CHECK(!named(voltageChip, "plotChipBeyond"));
				traces.setRange(QStringLiteral("device.Voltage"), -2.0, -1.0, QStringLiteral("Above the device's range, -2 to -1 V"),
				                QStringLiteral("Below the device's range, -2 to -1 V"),
				                QStringLiteral("Outside the device's range, -2 to -1 V"));
				settle(200);
				CHECK(shown(voltageChip, "plotChipBeyond") &&
				      shown(voltageChip, "plotChipValue")->property("color").value<QColor>() ==
				          shown(voltageChip, "plotChipBeyond")->property("color").value<QColor>() &&
				      voltageChip->property("beyond").toString() == QStringLiteral("Above the device's range, -2 to -1 V"));
				traces.clearRange(QStringLiteral("device.Voltage"));
				settle(200);
				CHECK(!named(voltageChip, "plotChipBeyond") && voltageChip->property("beyond").toString().isEmpty());
			}
			QString csv;
			CHECK(QMetaObject::invokeMethod(view, "valuesText", Q_RETURN_ARG(QString, csv), Q_ARG(bool, true)));
			CHECK(csv.section(QLatin1Char('\n'), 0, 0).contains(QStringLiteral("device.Voltage (V)")));
			CHECK(traces.setAppearance(QStringLiteral("device.Voltage"), QString(), 2, 0));
			settle(200);
			CHECK(view->property("axisTitle").toString().isEmpty());
			CHECK(traces.setAppearance(QStringLiteral("device.Voltage"), QString(), 1, 0));
			traces.setUnit(QStringLiteral("device.Config.Gain"), QStringLiteral("V/V"));
			CHECK(traces.plot(QStringLiteral("device.Config.Gain")).isEmpty());
			settle(300);
			CHECK(view->property("axisTitle").toString().isEmpty());
			CHECK(view->property("axisUnits").toStringList() == (QStringList{QStringLiteral("V"), QStringLiteral("V/V")}));
			CHECK(shown(content, "plotNoticeText")->property("text").toString() ==
			      QStringLiteral("The numbers are in different units: V, V/V. Stack them (L) to give each its own scale."));
			traces.unplot(QStringLiteral("device.Config.Gain"));
			traces.setUnit(QStringLiteral("device.Config.Gain"), QString());
			traces.setUnit(QStringLiteral("device.Voltage"), QString());
			settle(300);
			CHECK(view->property("axisTitle").toString().isEmpty());
			if (auto* close = named(content, "plotNoticeClose"))
				QMetaObject::invokeMethod(close, "clicked");
			settle(100);
		}
		// VL-3. What bounds a number as lines: the user's limit in view where
		// its value is, the device's range out of view until Shift+A takes it
		// in, for Auto leaves them out.
		{
			const auto volts = QStringLiteral("device.Voltage"), gainPath = QStringLiteral("device.Config.Gain");
			constexpr double none = std::numeric_limits<double>::quiet_NaN();
			const auto lines = [&] { return view->property("limitLines").toList(); };
			const auto words = [&] {
				QStringList out;
				for (const auto& line : lines())
					out << line.toMap().value(QStringLiteral("words")).toString();
				return out;
			};
			const auto low = [&] { return view->property("valueLow").toDouble(); };
			const auto high = [&] { return view->property("valueHigh").toDouble(); };
			const auto yOf = [&](double value) {
				const auto area = view->property("valuesArea").toRectF();
				return area.bottom() - (value - low()) / (high() - low()) * area.height();
			};
			// Every line's words in the plot area, none over another's and none
			// struck out by a line.
			const auto legible = [&] {
				const auto area = view->property("plotArea").toRectF();
				QVector<QRectF> boxes;
				for (const auto& line : lines()) {
					const auto box = line.toMap().value(QStringLiteral("label")).toRectF();
					if (box.isEmpty() || !area.contains(box))
						return false;
					for (const auto& other : std::as_const(boxes))
						if (other.intersects(box))
							return false;
					for (const auto& other : lines())
						if (const auto y = other.toMap().value(QStringLiteral("y")).toDouble(); y > box.top() && y < box.bottom())
							return false;
					boxes << box;
				}
				return true;
			};
			const auto fit = [&] {
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_A, Qt::ShiftModifier);
				settle(200);
			};
			const auto automatic = [&] {
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_A);
				settle(200);
			};
			CHECK(lines().isEmpty() && !view->property("limitsKnown").toBool());
			traces.setUnit(volts, QStringLiteral("V"));
			settle(200);
			const double lowest = low(), highest = high();
			const double middle = std::round((lowest + highest) / 2 * 100) / 100;
			const auto middleText = QString::number(middle, 'g', QLocale::FloatingPointShortest);
			// The same bounds given again with their texts: the texts are taken.
			traces.setRange(volts, 0, 300, QStringLiteral("Above the device's range, 0 to 300 V"), {}, {}, QStringLiteral("0.0"),
			                QStringLiteral("300.0"));
			CHECK(traces.boundsWords(volts).startsWith(QStringLiteral("Device's range 0.0 to 300.0 V")));
			traces.setRange(volts, 0, 300, QStringLiteral("Above the device's range, 0 to 300 V"),
			                QStringLiteral("Below the device's range, 0 to 300 V"),
			                QStringLiteral("Outside the device's range, 0 to 300 V"), QStringLiteral("0"), QStringLiteral("300"));
			traces.setLimits({{volts, {none, middle}}});
			settle(200);
			CHECK(view->property("limitsKnown").toBool() && words() == QStringList{QStringLiteral("high limit %1 V").arg(middleText)});
			CHECK(low() == lowest && high() == highest && view->property("valueAuto").toBool());
			CHECK(std::abs(lines().first().toMap().value(QStringLiteral("y")).toDouble() - yOf(middle)) <= 1 && legible());
			CHECK(traces.boundsWords(volts) == QStringLiteral("Device's range 0 to 300 V \u00b7 High limit %1 V").arg(middleText));
			fit();
			CHECK(!view->property("valueAuto").toBool() && view->property("canGoBack").toBool() && low() < 0 && high() > 300);
			CHECK(words() == QStringList({QStringLiteral("max 300 V"), QStringLiteral("high limit %1 V").arg(middleText),
			                              QStringLiteral("min 0 V")}) &&
			      legible());
			// The device's in long dashes, the user's in short ones.
			CHECK(!lines()[0].toMap().value(QStringLiteral("own")).toBool() && lines()[1].toMap().value(QStringLiteral("own")).toBool() &&
			      !lines()[2].toMap().value(QStringLiteral("own")).toBool());
			shot(window, argc, argv, QStringLiteral("trace-plot-limits-760"));
			automatic();
			CHECK(view->property("valueAuto").toBool() && words().size() == 1);
			// Two bounds on one number are one line with both names.
			traces.setLimits({{volts, {0, 300}}});
			fit();
			CHECK(words() == QStringList({QStringLiteral("max \u00b7 high limit 300 V"), QStringLiteral("min \u00b7 low limit 0 V")}) && legible());
			// Close together, four pixels apart at any font's height: each keeps
			// its words, side by side. (On one row of pixels they are one line.)
			const double fourPixels = std::ceil((high() - low()) / view->property("valuesArea").toRectF().height() * 4);
			traces.setLimits({{volts, {fourPixels, 300 - fourPixels}}});
			settle(200);
			CHECK(words().size() == 4 && legible());
			shot(window, argc, argv, QStringLiteral("trace-plot-limits-close-760"));
			// A negative multiplier turns the curve over, its bounds with it:
			// the words stay outside what they bound.
			traces.setLimits({});
			CHECK(traces.setAppearance(volts, QString(), -1, 0));
			settle(200);
			fit();
			CHECK(words() == QStringList({QStringLiteral("min 0 V"), QStringLiteral("max 300 V")}));
			const auto turned = lines().last().toMap();
			CHECK(turned.value(QStringLiteral("label")).toRectF().top() > turned.value(QStringLiteral("y")).toDouble());
			CHECK(traces.setAppearance(volts, QString(), 1, 0));
			automatic();
			// With a second number on the axis the lines would name no curve:
			// none, until one is focused - or stacked, each in its lane.
			CHECK(traces.plot(gainPath).isEmpty());
			traces.setLimits({{volts, {none, middle}}});
			settle(300);
			CHECK(lines().isEmpty() && !view->property("limitsKnown").toBool());
			view->setProperty("focusedPath", volts);
			settle(200);
			CHECK(words().size() == 1 && view->property("limitsKnown").toBool());
			view->setProperty("focusedPath", QString());
			traces.setStacked(true);
			settle(300);
			if (view->property("stackFits").toBool()) {
				fit();
				CHECK(words().size() == 3);
				QRectF lane;
				for (const auto& shownLane : view->property("numberLanes").toList())
					if (shownLane.toMap().value(QStringLiteral("path")).toString() == volts)
						lane = shownLane.toMap().value(QStringLiteral("rect")).toRectF();
				for (const auto& line : lines())
					CHECK(line.toMap().value(QStringLiteral("path")).toString() == volts &&
					      line.toMap().value(QStringLiteral("y")).toDouble() >= lane.top() &&
					      line.toMap().value(QStringLiteral("y")).toDouble() <= lane.bottom());
				shot(window, argc, argv, QStringLiteral("trace-plot-limits-stacked-760"));
				automatic();
			}
			traces.setStacked(false);
			traces.unplot(gainPath);
			settle(300);
			// The Plot's own switch, in the graph's menu; the words stay in the
			// tooltip. A project keeps it; one from before shows the lines.
			CHECK(words().size() == 1 && traces.showLimits());
			auto* limitSwitch = window->findChild<QObject*>(QStringLiteral("plotShowLimits"));
			CHECK(limitSwitch && limitSwitch->property("checked").toBool());
			QMetaObject::invokeMethod(limitSwitch, "triggered");
			settle(200);
			CHECK(!traces.showLimits() && lines().isEmpty() && !view->property("limitsKnown").toBool());
			CHECK(traces.capture().value(QStringLiteral("showLimits")) == QVariant(false) && !traces.boundsWords(volts).isEmpty());
			CHECK(!limitSwitch->property("checked").toBool());
			auto older = traces.capture();
			older.remove(QStringLiteral("showLimits"));
			CHECK(traces.restore(older) && traces.showLimits());
			settle(200);
			CHECK(words().size() == 1);
			// Moving smoothly is the Plot's own switch too, kept the same way and
			// no step of Undo; with animations off it is off, whatever is chosen.
			auto* glideSwitch = window->findChild<QObject*>(QStringLiteral("plotMenuGlide"));
			CHECK(glideSwitch && glideSwitch->property("checked").toBool() && glideSwitch->property("able").toBool());
			// Here the processor draws, and what it draws moves on in steps: the menu has no such item (MS-1).
			CHECK(!glideSwitch->property("offered").toBool() && glideSwitch->property("height").toReal() == 0);
			CHECK(view->property("glide").toBool() && traces.glide());
			QMetaObject::invokeMethod(glideSwitch, "triggered");
			CHECK(!traces.glide() && !view->property("glide").toBool() && !glideSwitch->property("checked").toBool());
			CHECK(traces.capture().value(QStringLiteral("glide")) == QVariant(false));
			older = traces.capture();
			older.remove(QStringLiteral("glide"));
			CHECK(traces.restore(older) && traces.glide() && view->property("glide").toBool());
			auto* plotItem = window->findChild<QObject*>(QStringLiteral("plotGraphMenu"))->parent();
			while (plotItem && !plotItem->property("reducedMotion").isValid())
				plotItem = plotItem->parent();
			CHECK(plotItem);
			const auto motion = plotItem->property("reducedMotion");
			plotItem->setProperty("reducedMotion", true);
			CHECK(!view->property("glide").toBool() && traces.glide() && !glideSwitch->property("able").toBool());
			plotItem->setProperty("reducedMotion", motion);
			CHECK(view->property("glide").toBool() && glideSwitch->property("able").toBool());
			// A state has none, whatever it was given.
			traces.setLimits({{QStringLiteral("device.Ready"), {0, 1}}});
			CHECK(traces.bounds(QStringLiteral("device.Ready")).isEmpty() && traces.boundsWords(QStringLiteral("device.Ready")).isEmpty());
			traces.setLimits({});
			traces.clearRange(volts);
			traces.setUnit(volts, QString());
			settle(300);
			CHECK(lines().isEmpty() && traces.boundsWords(volts).isEmpty());
		}
		// LP-1d. A bool has a lane of its own under the numbers, named by its
		// leaf; it is never on their axis.
		CHECK(view->property("laneLabels").toStringList() == QStringList({QStringLiteral("Ready")}));
		const QRegularExpression seconds(QStringLiteral("^\\d\\d:\\d\\d:\\d\\d$"));
		const auto timeLabels = view->property("timeLabels").toStringList();
		CHECK(timeLabels.size() >= 3);
		for (const auto& label : timeLabels)
			CHECK(seconds.match(label).hasMatch());
		CHECK(!view->property("valueLabels").toStringList().isEmpty());
		shot(window, argc, argv, QStringLiteral("trace-plot-760"));
		// The Measure toggle is a segment as the spans are: no taller than
		// they, so the header keeps its height when the first curve comes.
		CHECK(shown(content, "plotMeasureToggle")->height() == shown(content, "plotPreset_10")->height() &&
		      shown(content, "plotFollow")->parentItem()->height() == headerBefore);
		// Only whole time labels: one the edge would cut is left out.
		CHECK(labelsWhole(view));

		// Following, the right edge is the newest reading: it rests while
		// nothing comes and moves with the next one; unticked, it holds.
		const double before = view->property("rightUtcMs").toDouble();
		settle(300);
		CHECK(view->property("rightUtcMs").toDouble() == before);
		traces.append(frame(ux::WatchTraces::nowNs(), {{2, 0, bits(S::Boolean, 1, 1)}}));
		settle(150);
		CHECK(view->property("rightUtcMs").toDouble() > before + 150);
		auto* follow = shown(content, "plotFollow");
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
		                  follow->mapToScene(QPointF(follow->width() / 2, follow->height() / 2)).toPoint());
		settle();
		CHECK(!view->property("following").toBool() && !follow->property("checked").toBool());
		const double held = view->property("rightUtcMs").toDouble();
		traces.append(frame(ux::WatchTraces::nowNs(), {{1, 0, bits(S::F32, 4, floatBits(8.0f))}}));
		settle(300);
		CHECK(view->property("rightUtcMs").toDouble() == held);
		CHECK(view->setProperty("following", true));
		settle();
		CHECK(follow->property("checked").toBool());

		// Under a second, the labels carry the decimals the step needs.
		CHECK(view->setProperty("spanSeconds", 1.0));
		settle(120);
		const QRegularExpression tenths(QStringLiteral("^\\d\\d:\\d\\d:\\d\\d\\.\\d$"));
		const auto fine = view->property("timeLabels").toStringList();
		CHECK(!fine.isEmpty());
		for (const auto& label : fine)
			CHECK(tenths.match(label).hasMatch());
		CHECK(view->setProperty("spanSeconds", 60.0));

		// More readings than two a pixel: each pixel's extremes, not every one.
		const qint64 dense = ux::WatchTraces::nowNs();
		for (int i = 0; i < 20000; ++i)
			traces.append(frame(dense - 50'000'000'000 + qint64(i) * 2'500'000,
			                    {{3, 1, bits(S::S16, 2, quint64(qint16(i % 200 - 100)) & 0xffff)}}));
		CHECK(traces.plot(QStringLiteral("device.Config.Gain")).isEmpty());
		settle(200);
		CHECK(view->property("drawnCurves").toInt() == 3 && view->property("rawCurves").toInt() == 2);
		const auto area = view->property("plotArea").toRectF();
		CHECK(area.width() > 400 && view->property("drawnPoints").toInt() < 400 + int(area.width() * window->effectiveDevicePixelRatio()) * 4 + 8);
		shot(window, argc, argv, QStringLiteral("trace-plot-dense-760"));

		// LP-1d. An enum's lane names its states where they fit; its chip says
		// the state in words, a code no name has as "Code 7".
		traces.setPaths(5, {{1, QStringLiteral("device.Voltage")}, {2, QStringLiteral("device.Ready")},
		                    {gain, QStringLiteral("device.Config.Gain")}, {10, QStringLiteral("device.Mode")}},
		                {{QStringLiteral("device.Ready"), true}, {QStringLiteral("device.Mode"), true}});
		traces.setStates(QStringLiteral("device.Mode"), {{0, QStringLiteral("Idle")}, {1, QStringLiteral("Run")}});
		const qint64 modeAt = ux::WatchTraces::nowNs();
		for (int i = 0; i < 20; ++i)
			traces.append(frame(modeAt - 20'000'000'000 + qint64(i) * 1'000'000'000,
			                    {{10, 0, bits(S::U8, 1, quint64(i < 10 ? 0 : i < 18 ? 1 : 7), true)}}));
		CHECK(traces.categorical(QStringLiteral("device.Mode")) &&
		      traces.stateText(QStringLiteral("device.Mode"), 1.0) == QStringLiteral("Run") &&
		      traces.stateText(QStringLiteral("device.Mode"), 7.0) == QStringLiteral("Code 7") &&
		      traces.stateText(QStringLiteral("device.Voltage"), 1.0).isEmpty());
		// An enum's code past the range of a qint64 is cut to it, never an
		// out-of-range conversion (review finding 12).
		CHECK(traces.stateText(QStringLiteral("device.Mode"), 1e19) == QStringLiteral("Code 9223372036854775807") &&
		      traces.stateText(QStringLiteral("device.Mode"), -1e19) == QStringLiteral("Code -9223372036854775808"));
		CHECK(traces.plot(QStringLiteral("device.Mode")).isEmpty());
		settle(400);
		CHECK(view->property("laneLabels").toStringList() == QStringList({QStringLiteral("Ready"), QStringLiteral("Mode")}));
		const auto states = view->property("laneStates").toStringList();
		CHECK(states.contains(QStringLiteral("Idle")) && states.contains(QStringLiteral("Run")));
		const auto modeValues = all(content, "plotChipValue");
		CHECK(modeValues.size() == 4 && modeValues[3]->property("text").toString() == QStringLiteral("Code 7"));
		shot(window, argc, argv, QStringLiteral("trace-plot-lanes-760"));
		traces.unplot(QStringLiteral("device.Mode"));
		settle();

		// LP-1b. Nine minutes kept, so there is somewhere to go.
		traces.append(frame(dense - 540'000'000'000, {{3, 1, bits(S::S16, 2, 0)}}));
		settle(150);
		// A preset sets the span and follows the newest again.
		const auto span = [view] { return view->property("spanSeconds").toDouble(); };
		const auto following = [view] { return view->property("following").toBool(); };
		click(window, shown(content, "plotPreset_10"));
		settle();
		CHECK(span() == 10 && following() && view->property("preset").toInt() == 10 &&
		      shown(content, "plotPreset_10")->property("checked").toBool() && !named(content, "plotBehind"));
		click(window, shown(content, "plotPreset_0"));
		settle(150);
		CHECK(view->property("showAll").toBool() && view->property("preset").toInt() == 0 && following());
		click(window, shown(content, "plotPreset_60"));
		settle(150);
		CHECK(span() == 60 && !view->property("showAll").toBool() && view->property("preset").toInt() == 60);
		// A drag pans back in time and stops following; the chip in the
		// corner says how far behind and follows again.
		const auto middle = view->mapToScene(QPointF(view->width() / 2, view->height() / 2)).toPoint();
		QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, middle);
		QTest::mouseMove(window, middle + QPoint(100, 0));
		QTest::mouseMove(window, middle + QPoint(200, 0));
		QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, middle + QPoint(200, 0));
		settle(200);
		CHECK(!following() && view->property("preset").toInt() == 60 && view->property("behindSeconds").toDouble() > 10);
		auto* behind = shown(content, "plotBehind");
		CHECK(behind->property("text").toString().endsWith(QStringLiteral(" behind · Follow (End)")) &&
		      !shown(content, "plotFollow")->property("checked").toBool());
		shot(window, argc, argv, QStringLiteral("trace-plot-behind-760"));
		click(window, behind);
		settle(150);
		CHECK(following() && !named(content, "plotBehind"));
		// Keys on the graph: + zooms in about the middle and leaves every
		// preset; End follows; Left pans a tenth back; Space holds and
		// follows; Home goes to the oldest reading kept; 4 and 2 choose.
		view->forceActiveFocus(Qt::TabFocusReason);
		QTest::keyClick(window, Qt::Key_Plus);
		settle();
		CHECK(std::abs(span() - 48) < 1e-6 && view->property("preset").toInt() == -1 && !following() &&
		      !shown(content, "plotPreset_60")->property("checked").toBool());
		QTest::keyClick(window, Qt::Key_End);
		settle(150);
		CHECK(following());
		QTest::keyClick(window, Qt::Key_Left);
		settle(150);
		CHECK(!following() && std::abs(view->property("behindSeconds").toDouble() - 4.8) < 0.2);
		QTest::keyClick(window, Qt::Key_Space);
		settle();
		CHECK(following());
		QTest::keyClick(window, Qt::Key_Space);
		settle();
		CHECK(!following());
		const double newestUtc = view->property("rightUtcMs").toDouble();
		QTest::keyClick(window, Qt::Key_Home);
		settle(150);
		CHECK(!following() && view->property("rightUtcMs").toDouble() < newestUtc);
		QTest::keyClick(window, Qt::Key_4);
		settle(150);
		CHECK(view->property("showAll").toBool() && following());
		QTest::keyClick(window, Qt::Key_2);
		settle(150);
		CHECK(span() == 60 && following());
		// The wheel zooms about the pointer: the time under it stays.
		{
			const auto area = view->property("plotArea").toRectF();
			const QPointF at(area.left() + area.width() * 0.25, area.center().y());
			QWheelEvent wheel(at, view->mapToGlobal(at), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
			                  Qt::NoScrollPhase, false);
			QCoreApplication::sendEvent(view, &wheel);
			settle(150);
			CHECK(std::abs(span() - 48) < 1e-6 && !following() &&
			      std::abs(view->property("behindSeconds").toDouble() - 0.75 * 12) < 0.3);
		}
		// The zoom buttons, out and in.
		click(window, shown(content, "plotZoomOut"));
		settle();
		CHECK(std::abs(span() - 60) < 1e-6);
		click(window, shown(content, "plotZoomIn"));
		settle();
		CHECK(std::abs(span() - 48) < 1e-6);
		// Out no further than what is kept: there it is All, and held All
		// stands still while readings come.
		for (int i = 0; i < 12; ++i)
			click(window, shown(content, "plotZoomOut"));
		settle(150);
		CHECK(view->property("showAll").toBool() && view->property("preset").toInt() == 0 && !following());
		const double heldRight = view->property("rightUtcMs").toDouble();
		traces.append(frame(ux::WatchTraces::nowNs(), {{3, 1, bits(S::S16, 2, 5)}}));
		settle(150);
		CHECK(view->property("rightUtcMs").toDouble() == heldRight && view->property("behindSeconds").toDouble() > 0);
		// A pan may run into time with no readings, but one reading always
		// stays in view: back a long way, the right edge stops at the oldest
		// reading kept; Home puts that reading at the left edge.
		click(window, shown(content, "plotPreset_60"));
		settle(150);
		for (int i = 0; i < 200; ++i)
			QMetaObject::invokeMethod(view, "pan", Q_ARG(qreal, -0.5));
		settle(150);
		const auto oldestUtc = [&] {
			qint64 oldest = 0;
			for (const auto& path : traces.plotted())
				if (const auto* kept = traces.readings(path); kept && !kept->empty())
					oldest = oldest ? std::min(oldest, kept->front().ns) : kept->front().ns;
			return double(traces.anchor().utcMs) + double(oldest - traces.anchor().monotonicNs) / 1e6;
		};
		CHECK(std::abs(view->property("rightUtcMs").toDouble() - oldestUtc()) < 2);
		QMetaObject::invokeMethod(view, "toOldest");
		settle(150);
		CHECK(std::abs(view->property("rightUtcMs").toDouble() - (oldestUtc() + 60'000)) < 2);
		// The keys' focus frame is round the graph.
		view->forceActiveFocus(Qt::TabFocusReason);
		settle();
		CHECK(shown(content, "plotFocus"));
		click(window, shown(content, "plotPreset_60"));
		settle(150);
		CHECK(following() && span() == 60);

		// LP-1c. The cursor follows the pointer, snapped to a reading; its
		// time shows under the axis, each chip its value there.
		CHECK(view->setProperty("following", false));
		settle(150);
		const auto plotArea = view->property("plotArea").toRectF();
		const auto pointAt = [&](qreal part) {
			return view->mapToScene(QPointF(plotArea.left() + plotArea.width() * part, plotArea.center().y())).toPoint();
		};
		// Two moves: the first enters the window as offscreen delivers it.
		QTest::mouseMove(window, pointAt(0.55));
		settle(60);
		QTest::mouseMove(window, pointAt(0.6));
		settle(150);
		CHECK(view->property("cursorShown").toBool() && shown(content, "plotCursorChip"));
		const QRegularExpression clock(QStringLiteral("^\\d\\d:\\d\\d:\\d\\d\\.\\d{3}$"));
		CHECK(clock.match(shown(content, "plotCursorText")->property("text").toString()).hasMatch());
		QVariant gainAt;
		CHECK(QMetaObject::invokeMethod(view, "valueAt", Q_RETURN_ARG(QVariant, gainAt), Q_ARG(QString, QStringLiteral("device.Config.Gain"))));
		const auto cursorValues = all(content, "plotChipValue");
		CHECK(gainAt.isValid() && cursorValues.size() == 3 &&
		      cursorValues[2]->property("text").toString() ==
		          QString::number(qint64(gainAt.toDouble())).replace(QLatin1Char('-'), QChar(0x2212)));
		// Snapped: the cursor's time is a reading's time exactly.
		const auto* gainReadings = traces.readings(QStringLiteral("device.Config.Gain"));
		const double cursorMs = view->property("cursorUtcMs").toDouble();
		bool onReading = false;
		for (const auto& reading : *gainReadings)
			onReading = onReading || std::abs(traces.anchor().utcMs + double(reading.ns - traces.anchor().monotonicNs) / 1e6 - cursorMs) < 1e-3;
		CHECK(onReading);
		shot(window, argc, argv, QStringLiteral("trace-plot-cursor-760"));
		// A click pins a reference there; the cursor then says the time since
		// it and each chip its value's difference; Esc takes it away.
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pointAt(0.6));
		settle(150);
		CHECK(view->property("referenceShown").toBool() && shown(content, "plotReferenceChip") &&
		      !view->property("following").toBool());
		QTest::mouseMove(window, pointAt(0.3));
		settle(150);
		CHECK(shown(content, "plotCursorText")->property("text").toString().startsWith(QStringLiteral("Δ −")));
		const auto deltas = all(content, "plotChipDelta");
		CHECK(deltas.size() == 2 && deltas[1]->property("text").toString().startsWith(QStringLiteral("Δ ")));
		shot(window, argc, argv, QStringLiteral("trace-plot-reference-760"));
		// A state never shows a difference, with a reading at the pointer or without.
		QTest::mouseMove(window, pointAt(0.05));
		settle(150);
		CHECK(all(content, "plotChipDelta").size() == 2);
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		CHECK(!view->property("referenceShown").toBool() && all(content, "plotChipDelta").isEmpty());
		// Shift+Right steps the cursor to the next reading.
		const double cursorBefore = view->property("cursorUtcMs").toDouble();
		QTest::keyClick(window, Qt::Key_Right, Qt::ShiftModifier);
		settle();
		CHECK(view->property("cursorUtcMs").toDouble() > cursorBefore);
		// Without a cursor, Shift+Left starts on the newest reading in view.
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		CHECK(!view->property("cursorShown").toBool());
		QTest::keyClick(window, Qt::Key_Left, Qt::ShiftModifier);
		settle();
		CHECK(view->property("cursorShown").toBool() &&
		      std::abs(view->property("cursorUtcMs").toDouble() - view->property("rightUtcMs").toDouble()) < 1);
		// Enter pins a reference where the keyboard's cursor is.
		QTest::keyClick(window, Qt::Key_Return);
		settle();
		CHECK(view->property("referenceShown").toBool());
		QTest::keyClick(window, Qt::Key_Escape);
		settle();
		// Off the graph, the cursor goes; the chips show the newest reading.
		QTest::mouseMove(window, QPoint(4, 4));
		settle(150);
		CHECK(!view->property("cursorShown").toBool() && !named(content, "plotCursorChip"));
		CHECK(view->setProperty("following", true));
		settle(150);

		// LP-1e. Ctrl and the wheel zoom the values about the pointer, by hand:
		// the time stays, and "Auto (A)" offers the fit back.
		{
			const auto valuesArea = view->property("valuesArea").toRectF();
			const double spanBefore = view->property("spanSeconds").toDouble();
			const auto labelsBefore = view->property("valueLabels").toStringList();
			const QPointF inside(valuesArea.center());
			QWheelEvent zoomIn(inside, view->mapToGlobal(inside), QPoint(), QPoint(0, 240), Qt::NoButton, Qt::ControlModifier,
			                   Qt::NoScrollPhase, false);
			QCoreApplication::sendEvent(view, &zoomIn);
			settle(150);
			CHECK(!view->property("valueAuto").toBool() && view->property("spanSeconds").toDouble() == spanBefore &&
			      view->property("valueLabels").toStringList() != labelsBefore && shown(content, "plotAuto"));
			shot(window, argc, argv, QStringLiteral("trace-plot-values-zoomed-760"));
			// A fits them again.
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_A);
			settle(150);
			CHECK(view->property("valueAuto").toBool() && !named(content, "plotAuto"));
			// The wheel over the value labels zooms the values too.
			const QPointF labels(valuesArea.left() - 8, valuesArea.center().y());
			QWheelEvent overLabels(labels, view->mapToGlobal(labels), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
			                       Qt::NoScrollPhase, false);
			QCoreApplication::sendEvent(view, &overLabels);
			settle(150);
			CHECK(!view->property("valueAuto").toBool() && view->property("spanSeconds").toDouble() == spanBefore);
			// Up pans them a tenth; the Follow and the time are left as they are.
			const auto manualLabels = view->property("valueLabels").toStringList();
			QTest::keyClick(window, Qt::Key_Up);
			settle(150);
			CHECK(view->property("valueLabels").toStringList() != manualLabels && view->property("following").toBool());
			// A double-click on the value labels fits them again.
			QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, view->mapToScene(labels).toPoint());
			settle(150);
			CHECK(view->property("valueAuto").toBool());
			// A drag over the value labels pans them.
			const auto fittedLabels = view->property("valueLabels").toStringList();
			const auto from = view->mapToScene(labels).toPoint();
			QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
			QTest::mouseMove(window, from + QPoint(0, 30));
			QTest::mouseMove(window, from + QPoint(0, 60));
			QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(0, 60));
			settle(150);
			CHECK(!view->property("valueAuto").toBool() && view->property("valueLabels").toStringList() != fittedLabels &&
			      !view->property("referenceShown").toBool());
			QTest::keyClick(window, Qt::Key_A);
			settle(150);
			// S3-E. Value range in the graph menu: the values between two typed
			// numbers, the time left as it is; a refusal said under the fields;
			// a comma taken for the decimal point; A fits them again.
			{
				const auto centre = view->mapToScene(view->property("plotArea").toRectF().center()).toPoint();
				QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, centre);
				settle(300);
				auto* graphMenu = window->findChild<QObject*>(QStringLiteral("plotGraphMenu"));
				auto* rangeItem = shown(content, "plotMenuValueRange");
				CHECK(graphMenu && rangeItem && rangeItem->property("text").toString() == QStringLiteral("Value range\u2026") &&
				      rangeItem->property("enabled").toBool());
				if (rangeItem)
					QMetaObject::invokeMethod(rangeItem, "triggered");
				if (graphMenu)
					QMetaObject::invokeMethod(graphMenu, "close");
				settle(250);
				auto* from = shown(content, "plotValueFrom");
				auto* to = shown(content, "plotValueTo");
				CHECK(from && to && from->hasActiveFocus() && !from->property("text").toString().isEmpty() &&
				      shown(content, "plotValueRangeTitle")->property("text").toString() == QStringLiteral("Value range"));
				if (from && to) {
					from->setProperty("text", QStringLiteral("5"));
					to->setProperty("text", QStringLiteral("2"));
					click(window, shown(content, "plotValueApply"));
					settle(150);
					auto* refusal = shown(content, "plotValueRangeRefusal");
					CHECK(refusal && refusal->property("text").toString() == QStringLiteral("From must be below To.") &&
					      view->property("valueAuto").toBool());
					shot(window, argc, argv, QStringLiteral("trace-plot-value-range-refused-760"));
					from->setProperty("text", QStringLiteral("-2,5"));
					to->setProperty("text", QStringLiteral("12"));
					from->forceActiveFocus(Qt::TabFocusReason);
					QTest::keyClick(window, Qt::Key_Return);
					settle(250);
				}
				CHECK(!named(content, "plotValueFrom") && !view->property("valueAuto").toBool() &&
				      view->property("valueLow").toDouble() == -2.5 && view->property("valueHigh").toDouble() == 12.0 &&
				      view->property("spanSeconds").toDouble() == spanBefore && shown(content, "plotAuto"));
				shot(window, argc, argv, QStringLiteral("trace-plot-value-range-760"));
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_A);
				settle(150);
				CHECK(view->property("valueAuto").toBool());
			}
			// A click on a chip's name fits the values to that curve alone:
			// Voltage, 1 to 8, not Gain's -100 to 100.
			auto* voltageName = all(content, "plotChipName").first();
			click(window, voltageName);
			settle(200);
			CHECK(view->property("focusedPath").toString() == QStringLiteral("device.Voltage") &&
			      shown(content, "plotFitted")->property("text").toString() == QStringLiteral("Fitted to device.Voltage"));
			double highest = -1e9;
			for (const auto& label : view->property("valueLabels").toStringList())
				highest = std::max(highest, label.toDouble());
			CHECK(highest < 20);
			shot(window, argc, argv, QStringLiteral("trace-plot-focused-760"));
			click(window, voltageName);
			settle(200);
			CHECK(view->property("focusedPath").toString().isEmpty() && !named(content, "plotFitted"));
			// The cursor's chip never covers the reference's: beside it.
			CHECK(view->setProperty("following", false));
			settle(150);
			const auto area = view->property("plotArea").toRectF();
			const auto at = view->mapToScene(QPointF(area.left() + area.width() * 0.5, area.center().y())).toPoint();
			QTest::mouseMove(window, at + QPoint(-20, 0));
			settle(60);
			QTest::mouseMove(window, at);
			settle(100);
			QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at);
			settle(150);
			QTest::mouseMove(window, at + QPoint(3, 0));
			settle(150);
			auto* cursorChip = shown(content, "plotCursorChip");
			auto* referenceChip = shown(content, "plotReferenceChip");
			const double cx = cursorChip->x(), cw = cursorChip->width(), rx = referenceChip->x(), rw = referenceChip->width();
			CHECK(cx >= rx + rw + 3.5 || cx + cw <= rx - 3.5);
			shot(window, argc, argv, QStringLiteral("trace-plot-chips-apart-760"));
			QTest::keyClick(window, Qt::Key_Escape);
			QTest::mouseMove(window, QPoint(4, 4));
			CHECK(view->setProperty("following", true));
			settle(150);
		}

		// LP-1f. A curve's look: its colour, k and b, kept for its path; a
		// colour not #rrggbb or a k or b not finite is refused and changes
		// nothing.
		{
			const QString voltage = QStringLiteral("device.Voltage");
			CHECK(!traces.setAppearance(voltage, QStringLiteral("red"), 1, 0) &&
			      !traces.setAppearance(voltage, QString(), std::numeric_limits<double>::quiet_NaN(), 0) &&
			      !traces.setAppearance(voltage, QString(), 1, std::numeric_limits<double>::infinity()) &&
			      traces.multiplier(voltage) == 1 && traces.color(voltage).isEmpty());
			QColor drawnIn;
			CHECK(QMetaObject::invokeMethod(view, "curveColor", Q_RETURN_ARG(QColor, drawnIn), Q_ARG(QString, voltage)) &&
			      drawnIn == QColor(QStringLiteral("#58a6ff")));
			const auto valueBefore = all(content, "plotChipValue").first()->property("text").toString();
			CHECK(traces.setAppearance(voltage, QStringLiteral("#FF7E8F"), 100, 0.5) && traces.color(voltage) == QStringLiteral("#ff7e8f"));
			settle(150);
			CHECK(QMetaObject::invokeMethod(view, "curveColor", Q_RETURN_ARG(QColor, drawnIn), Q_ARG(QString, voltage)) &&
			      drawnIn == QColor(QStringLiteral("#ff7e8f")));
			// The chip says how it is drawn, and still gives the reading.
			CHECK(all(content, "plotChipTransform").size() == 1 &&
			      all(content, "plotChipValue").first()->property("text").toString() == valueBefore);
			bool tagged = false;
			for (auto* child : all(content, "plotChipTransform").first()->childItems())
				tagged = tagged || child->property("text").toString() == QStringLiteral("×100 +0.5");
			CHECK(tagged);
			// Focused, the values fit the drawn curve: 100 x 1..8 + 0.5.
			view->setProperty("focusedPath", voltage);
			settle(200);
			double highest = -1e9;
			for (const auto& label : view->property("valueLabels").toStringList())
				highest = std::max(highest, QString(label).remove(QChar(',')).toDouble());
			CHECK(highest > 300);
			shot(window, argc, argv, QStringLiteral("trace-plot-transformed-760"));
			view->setProperty("focusedPath", QString());
			settle(150);

			// Measurement points: none by default, every number's with the
			// Plot's setting, none on a curve that hides its own.
			CHECK(view->property("drawnDots").toInt() == 0);
			traces.setShowPoints(true);
			settle(200);
			const int allDots = view->property("drawnDots").toInt();
			CHECK(allDots > 0 && traces.pointsShown(voltage));
			shot(window, argc, argv, QStringLiteral("trace-plot-points-760"));
			traces.setPoints(voltage, 2);
			settle(200);
			const int hidden = view->property("drawnDots").toInt();
			CHECK(hidden < allDots && !traces.pointsShown(voltage));
			traces.setShowPoints(false);
			traces.setPoints(voltage, 1);
			settle(200);
			CHECK(view->property("drawnDots").toInt() == allDots - hidden);
			traces.setPoints(voltage, 0);
			settle(200);
			CHECK(view->property("drawnDots").toInt() == 0);

			// What a project keeps: the curves in order and their looks.
			const auto saved = traces.capture();
			const auto order = traces.plotted();
			traces.unplot(voltage);
			CHECK(traces.setAppearance(voltage, QString(), 1, 0));
			traces.setShowPoints(true);
			CHECK(traces.restore(saved) && traces.plotted() == order && traces.multiplier(voltage) == 100 &&
			      traces.offset(voltage) == 0.5 && traces.color(voltage) == QStringLiteral("#ff7e8f") && !traces.showPoints());
			// A saved look that is not one is skipped; the rest is restored.
			auto damaged = saved;
			damaged[QStringLiteral("curves")] = QVariantMap{{voltage, QVariantMap{{QStringLiteral("color"), QStringLiteral("blue")}}}};
			CHECK(!traces.restore(damaged) && traces.plotted() == order);
			CHECK(traces.setAppearance(voltage, QString(), 1, 0) && all(content, "plotChipTransform").isEmpty());
			settle(150);

			// The chip's colour mark opens its settings: a swatch, k and b, Apply.
			click(window, all(content, "plotChipSettings").first());
			settle(300);
			auto* colorField = shown(content, "plotCurveColor");
			CHECK(colorField->property("text").toString() == QStringLiteral("#58a6ff"));
			shot(window, argc, argv, QStringLiteral("trace-plot-curve-settings-760"));
			click(window, shown(content, "plotColorPreset_4"));
			shown(content, "plotCurveMultiplier")->setProperty("text", QStringLiteral("2"));
			shown(content, "plotCurveOffset")->setProperty("text", QStringLiteral("-1.5"));
			settle();
			CHECK(colorField->property("text").toString() == QStringLiteral("#ff7e8f"));
			click(window, shown(content, "plotCurveApply"));
			settle(300);
			CHECK(!named(content, "plotCurveColor") && traces.multiplier(voltage) == 2 && traces.offset(voltage) == -1.5 &&
			      traces.color(voltage) == QStringLiteral("#ff7e8f"));
			// Not a number: said in words, Apply off; Cancel changes nothing.
			click(window, all(content, "plotChipSettings").first());
			settle(300);
			shown(content, "plotCurveMultiplier")->setProperty("text", QStringLiteral("abc"));
			settle();
			CHECK(shown(content, "plotCurveSettingsProblem")->property("text").toString() ==
			      QStringLiteral("Enter finite numbers for k and b.") &&
			      !shown(content, "plotCurveApply")->property("enabled").toBool());
			click(window, shown(content, "plotCurveCancel"));
			settle(300);
			CHECK(!named(content, "plotCurveColor") && traces.multiplier(voltage) == 2);
			// Its palette colour and Reset transform make it plain again.
			click(window, all(content, "plotChipSettings").first());
			settle(300);
			click(window, shown(content, "plotColorPreset_0"));
			click(window, shown(content, "plotCurveResetTransform"));
			click(window, shown(content, "plotCurveApply"));
			settle(300);
			CHECK(traces.color(voltage).isEmpty() && traces.multiplier(voltage) == 1 && traces.offset(voltage) == 0);

			// The chip's menu (right-click): its points shown.
			auto* chipName = all(content, "plotChipName").first();
			QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
			                  chipName->mapToScene(QPointF(chipName->width() / 2, chipName->height() / 2)).toPoint());
			settle(300);
			click(window, shown(content, "plotChipPointsShow"));
			settle(300);
			CHECK(traces.points(voltage) == 1 && !named(content, "plotChipPointsShow"));
			CHECK(history.undoText() == QStringLiteral("Change the points of %1").arg(voltage));
			traces.setPoints(voltage, 0);
			// NT-1: the chip's menu copies the curve's path, as every window does.
			QGuiApplication::clipboard()->clear();
			QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
			                  chipName->mapToScene(QPointF(chipName->width() / 2, chipName->height() / 2)).toPoint());
			settle(300);
			click(window, shown(content, "plotChipCopyPath"));
			settle(200);
			CHECK(QGuiApplication::clipboard()->text() == voltage && !named(content, "plotChipCopyPath"));
			// The graph's menu (right-click): every curve's points.
			const auto graph = view->property("plotArea").toRectF();
			QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
			                  view->mapToScene(QPointF(graph.left() + graph.width() * 0.3, graph.center().y())).toPoint());
			settle(300);
			// The menu is taller than this 360 px window: chosen as a key would.
			QMetaObject::invokeMethod(shown(content, "plotShowPoints"), "triggered");
			if (auto* menu = window->findChild<QObject*>(QStringLiteral("plotGraphMenu")))
				QMetaObject::invokeMethod(menu, "close");
			settle(300);
			CHECK(traces.showPoints() && view->property("drawnDots").toInt() > 0);
			CHECK(history.undoText() == QStringLiteral("Show measurement points"));
			traces.setShowPoints(false);
			settle(150);

			// LP-1g. The graph's menu: Follow off and on, a reference pinned
			// where it was opened and removed, every curve off and back.
			const auto openGraphMenu = [&](double part) {
				QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
				                  view->mapToScene(QPointF(graph.left() + graph.width() * part, graph.center().y())).toPoint());
				settle(300);
			};
			openGraphMenu(0.3);
			click(window, shown(content, "plotMenuFollow"));
			settle(200);
			CHECK(!view->property("following").toBool());
			openGraphMenu(0.4);
			click(window, shown(content, "plotMenuPin"));
			settle(200);
			CHECK(view->property("referenceShown").toBool());
			openGraphMenu(0.4);
			// Below this window's edge too.
			QMetaObject::invokeMethod(shown(content, "plotMenuUnpin"), "triggered");
			if (auto* menu = window->findChild<QObject*>(QStringLiteral("plotGraphMenu")))
				QMetaObject::invokeMethod(menu, "close");
			settle(300);
			CHECK(!view->property("referenceShown").toBool());
			openGraphMenu(0.4);
			click(window, shown(content, "plotMenuFollow"));
			settle(200);
			CHECK(view->property("following").toBool());
			const auto before = traces.capture();
			QHash<QString, int> colours;
			for (const auto& path : order)
				colours.insert(path, traces.colorIndex(path));
			const auto steps = history.count();
			openGraphMenu(0.4);
			// The menu is taller than this 360 px window: the item is chosen
			// as a key would choose it, and the menu closed.
			QMetaObject::invokeMethod(shown(content, "plotMenuRemoveAll"), "triggered");
			if (auto* menu = window->findChild<QObject*>(QStringLiteral("plotGraphMenu")))
				QMetaObject::invokeMethod(menu, "close");
			settle(200);
			CHECK(traces.plotted().isEmpty() && traces.count(voltage) > 0 && shown(content, "plotEmpty"));
			// One step (UR-1): Undo puts every curve back in its place, with
			// its colour; a project's Plot put back records nothing.
			CHECK(history.count() == steps + 1 && history.undoText() == QStringLiteral("Remove all curves from the Plot"));
			CHECK(history.undo() && traces.plotted() == order);
			for (const auto& path : order)
				CHECK(traces.colorIndex(path) == colours.value(path));
			CHECK(traces.restore(before) && traces.plotted() == order && history.count() == steps + 1);
			settle(200);
			// A stop, then readings again: a band where nothing was read.
			CHECK(view->property("drawnGaps").toInt() == 0);
			traces.breakAll();
			CHECK(traces.pauses().size() == 1 && traces.pauses().back().toNs == 0);
			settle(700);
			traces.append(frame(ux::WatchTraces::nowNs(), {{1, 0, bits(S::F32, 4, floatBits(7.5f))}, {2, 0, bits(S::Boolean, 1, 1)}}));
			settle(300);
			CHECK(traces.pauses().back().toNs > traces.pauses().back().fromNs + 500'000'000);
			CHECK(view->property("drawnGaps").toInt() == 1);
			shot(window, argc, argv, QStringLiteral("trace-plot-gap-760"));
			// The band is too narrow for its caption: hovering it says it.
			{
				const auto area = view->property("plotArea").toRectF();
				double hoverX = -1;
				QString bandWords;
				for (double x = area.left(); x < area.right() && hoverX < 0; x += 1) {
					QString words;
					CHECK(QMetaObject::invokeMethod(view, "gapCaptionAt", Q_RETURN_ARG(QString, words), Q_ARG(qreal, x)));
					if (!words.isEmpty()) {
						hoverX = x;
						bandWords = words;
					}
				}
				CHECK(hoverX >= 0);
				const auto at = view->mapToScene(QPointF(hoverX + 1, area.center().y())).toPoint();
				QTest::mouseMove(window, at + QPoint(-6, 0));
				QTest::mouseMove(window, at);
				settle(600);
				CHECK(withText(content, bandWords));
				QTest::mouseMove(window, QPoint(4, 4));
				settle(100);
			}
			// A recording shown run after run (TR-4): the time between two runs a
			// band captioned with its hours, in place of the live pauses.
			{
				const std::deque<ux::WatchTraces::Pause> live(traces.pauses().begin(), traces.pauses().end());
				const auto now = ux::WatchTraces::nowNs();
				traces.setRecordedPauses({{now - 5'000'000'000, now - 1'000'000'000, ux::WatchTraces::PauseReason::NotRecorded}});
				settle(300);
				CHECK(traces.pauses().size() == 1 && view->property("drawnGaps").toInt() == 1);
				const auto area = view->property("plotArea").toRectF();
				QString words;
				for (double x = area.left(); x < area.right() && words.isEmpty(); x += 1)
					CHECK(QMetaObject::invokeMethod(view, "gapWordsAt", Q_RETURN_ARG(QString, words), Q_ARG(qreal, x)));
				const QRegularExpression said(QStringLiteral("^No recording \\d\\d:\\d\\d(:\\d\\d)?\u2013\\d\\d:\\d\\d(:\\d\\d)?$"));
				if (!said.match(words).hasMatch())
					std::fprintf(stderr, "gap words: %s\n", qPrintable(words));
				CHECK(said.match(words).hasMatch());
				shot(window, argc, argv, QStringLiteral("trace-plot-run-gap-760"));
				// Another device after the break, or one that does not say which it is: the band says it.
				const std::pair<ux::SameDevice, const char*> others[]{{ux::SameDevice::Yes, "^Disconnected \\d\\d:\\d\\d:\\d\\d$"},
				                                                     {ux::SameDevice::No, "^Disconnected \\d\\d:\\d\\d:\\d\\d, then another device$"},
				                                                     {ux::SameDevice::NotSaid, "^Disconnected \\d\\d:\\d\\d:\\d\\d, then perhaps another device$"}};
				for (const auto& [next, form] : others) {
					traces.setRecordedPauses({{.fromNs = now - 5'000'000'000, .toNs = now - 1'000'000'000, .reason = ux::WatchTraces::PauseReason::Disconnected, .next = next}});
					settle(300);
					QString there;
					for (double x = area.left(); x < area.right() && there.isEmpty(); x += 1)
						CHECK(QMetaObject::invokeMethod(view, "gapWordsAt", Q_RETURN_ARG(QString, there), Q_ARG(qreal, x)));
					if (!QRegularExpression(QLatin1String(form)).match(there).hasMatch())
						std::fprintf(stderr, "gap words: %s\n", qPrintable(there));
					CHECK(QRegularExpression(QLatin1String(form)).match(there).hasMatch());
				}
				traces.setRecordedPauses(live);
				settle(200);
				CHECK(traces.pauses().size() == live.size());
			}
			// Delete on a chip's settings button takes that curve off.
			auto* settingsButton = all(content, "plotChipSettings").first();
			settingsButton->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_Delete);
			settle(200);
			CHECK(!traces.isPlotted(voltage) && traces.plotted().size() == order.size() - 1);
			CHECK(history.undoText() == QStringLiteral("Remove %1 from the Plot").arg(voltage) && history.undo() &&
			      traces.plotted() == order);
			QTest::mouseMove(window, QPoint(4, 4));
			settle(150);
		}

		// LP-1h. The time axis from the start of reading: labels in time since
		// the first reading of this run, the cursor chip with both times; its
		// menu brings the time of day back. (The fixture appended readings
		// older than its first frame, so this view starts below zero.)
		{
			const auto clockLabels = view->property("timeLabels").toStringList();
			CHECK(shown(content, "plotTimeTitle")->property("text").toString().startsWith(QStringLiteral("Time of day")));
			view->setProperty("fromStart", true);
			settle(200);
			const auto since = view->property("timeLabels").toStringList();
			bool elapsed = !since.isEmpty();
			for (const auto& label : since)
				elapsed = elapsed && (label.endsWith(QStringLiteral(" s")) || label.count(QLatin1Char(':')) == 1);
			CHECK(elapsed && since != clockLabels && view->property("originUtcMs").toDouble() > 0 &&
			      view->property("originUtcMs").toDouble() <= view->property("rightUtcMs").toDouble());
			CHECK(shown(content, "plotTimeTitle")->property("text").toString().startsWith(QStringLiteral("From start")));
			shot(window, argc, argv, QStringLiteral("trace-plot-from-start-760"));
			// One fixed start: the first reading of this run (the anchor), not
			// the end of the stop before; panned back across that stop it stays,
			// and the CSV's seconds count from it as the axis does.
			const double origin = view->property("originUtcMs").toDouble();
			CHECK(!traces.pauses().empty() && traces.pauses().back().toNs > traces.anchor().monotonicNs &&
			      origin == double(traces.anchor().utcMs) && labelsWhole(view));
			QMetaObject::invokeMethod(view, "pan", Q_ARG(qreal, -0.25));
			settle(150);
			const double stopEndUtc = double(traces.anchor().utcMs) + double(traces.pauses().back().toNs - traces.anchor().monotonicNs) / 1e6;
			CHECK(!view->property("following").toBool() && view->property("rightUtcMs").toDouble() < stopEndUtc &&
			      view->property("originUtcMs").toDouble() == origin && labelsWhole(view));
			QString csv;
			CHECK(QMetaObject::invokeMethod(view, "valuesText", Q_RETURN_ARG(QString, csv), Q_ARG(bool, true)));
			const auto csvRows = csv.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
			CHECK(csvRows.size() > 2);
			for (const auto& row : {csvRows[1], csvRows.last()}) {
				const auto fields = row.split(QLatin1Char(','));
				const auto at = QDateTime::fromString(fields[0], QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
				CHECK(at.isValid() && std::abs(fields[1].toDouble() * 1000 - (double(at.toMSecsSinceEpoch()) - origin)) < 1.5);
			}
			CHECK(view->setProperty("following", true));
			settle(150);
			click(window, shown(content, "plotTimeTitle"));
			settle(300);
			click(window, shown(content, "plotAxisTimeOfDay"));
			settle(200);
			CHECK(!view->property("fromStart").toBool() &&
			      shown(content, "plotTimeTitle")->property("text").toString().startsWith(QStringLiteral("Time of day")));
		}

		// A narrow dock: as the Plot narrows the zoom buttons go, then the spans
		// fold into one "1 min ▾" button, then Follow becomes its icon, and last
		// the axis switch says "Clock ▾"; Back and Measure stay. At every width
		// nothing in the header overlaps another control or is cut, the axis
		// switch stays in the graph under its labels, the graph keeps its least
		// height, and what went is reached by key or menu.
		{
			auto* plotRoot = qobject_cast<QQuickItem*>(window->findChild<QObject*>(QStringLiteral("tracePlot")));
			auto* header = shown(content, "plotBack")->parentItem();
			auto* graph = shown(content, "plotGraph");
			CHECK(plotRoot && graph == view->parentItem());
			const auto sceneRect = [](QQuickItem* item) { return item->mapRectToScene(QRectF(0, 0, item->width(), item->height())); };
			const auto step = [&] { return plotRoot->property("narrowStep").toInt(); };
			const auto laidOut = [&] {
				QList<QQuickItem*> controls;
				for (auto* child : header->childItems())
					if (child->isVisible() && !child->objectName().isEmpty())
						controls << child;
				for (auto* control : controls) {
					const auto at = sceneRect(control);
					if (at.left() < -0.5 || at.right() > plotRoot->width() + 0.5 || at.width() < 1)
						return false;
					for (auto* other : controls)
						if (other != control && at.intersects(sceneRect(other)))
							return false;
				}
				const auto axis = sceneRect(shown(content, "plotTimeTitle"));
				if (!sceneRect(graph).adjusted(-0.5, -0.5, 0.5, 0.5).contains(axis))
					return false;
				for (const auto& label : view->property("timeLabelRects").toList())
					if (view->mapRectToScene(label.toRectF()).intersects(axis))
						return false;
				return labelsWhole(view) && sceneRect(graph).right() <= plotRoot->width() + 0.5 &&
				       graph->height() >= plotRoot->property("graphMinimumHeight").toDouble() - 0.5;
			};
			const auto words = [&](const char* name) { return shown(content, name)->property("text").toString(); };
			// Narrowing step by step: one thing gives way at a time, in order.
			int previous = 0, narrowest = 0;
			QList<int> reached;
			for (int width = 760; width >= 180; width -= 10) {
				window->setWidth(width);
				settle(80);
				const int now = step();
				CHECK(now >= previous && now <= 4);
				previous = now;
				if (!reached.contains(now))
					reached << now;
				CHECK((named(content, "plotZoomIn") != nullptr) == (now < 1) && (named(content, "plotZoomOut") != nullptr) == (now < 1) &&
				      (named(content, "plotPresets") != nullptr) == (now < 2) && (named(content, "plotSpanButton") != nullptr) == (now >= 2) &&
				      (named(content, "plotFollow") != nullptr) == (now < 3) && (named(content, "plotFollowIcon") != nullptr) == (now >= 3) &&
				      shown(content, "plotBack") && shown(content, "plotMeasureToggle") &&
				      words("plotTimeTitle").startsWith(now >= 4 ? QStringLiteral("Clock") : QStringLiteral("Time of day")));
				// While the header can hold its controls at all, nothing is cut.
				if (plotRoot->property("headerRoom").toDouble() >= plotRoot->property("headerMinimum").toDouble())
					CHECK(laidOut());
				if (now == 4) {
					narrowest = width;
					break;
				}
			}
			CHECK(reached == QList<int>({0, 1, 2, 3, 4}) && narrowest > 0);
			// At the narrowest: zoom by key, the spans from the button's menu
			// and by key, Follow from its icon and by End, the axis by its menu.
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_Plus);
			settle(150);
			CHECK(std::abs(span() - 48) < 1e-6 && !following() && words("plotSpanButton") == QStringLiteral("48 s ▾"));
			QTest::keyClick(window, Qt::Key_Minus);
			settle(150);
			CHECK(std::abs(span() - 60) < 1e-6);
			click(window, shown(content, "plotSpanButton"));
			settle(300);
			click(window, shown(content, "plotSpanItem_600"));
			settle(200);
			CHECK(view->property("preset").toInt() == 600 && following() && words("plotSpanButton") == QStringLiteral("10 min ▾"));
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_2);
			settle(150);
			CHECK(view->property("preset").toInt() == 60 && words("plotSpanButton") == QStringLiteral("1 min ▾"));
			auto* followIcon = shown(content, "plotFollowIcon");
			click(window, followIcon);
			settle(150);
			CHECK(!following() && !followIcon->property("switchedOn").toBool());
			click(window, followIcon);
			settle(150);
			CHECK(following() && followIcon->property("switchedOn").toBool() &&
			      followIcon->property("text").toString() + QStringLiteral(" (") + followIcon->property("shortcutText").toString() +
			              QLatin1Char(')') == QStringLiteral("Follow the newest reading (End)"));
			CHECK(view->setProperty("following", false));
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_End);
			settle(150);
			CHECK(following() && followIcon->property("switchedOn").toBool());
			click(window, shown(content, "plotTimeTitle"));
			settle(300);
			click(window, shown(content, "plotAxisFromStart"));
			settle(200);
			CHECK(view->property("fromStart").toBool() && words("plotTimeTitle") == QStringLiteral("Start ▾"));
			click(window, shown(content, "plotTimeTitle"));
			settle(300);
			click(window, shown(content, "plotAxisTimeOfDay"));
			settle(200);
			CHECK(!view->property("fromStart").toBool() && words("plotTimeTitle") == QStringLiteral("Clock ▾"));
			// 760, 480 and 320: laid out whole, and a cursor at the right edge
			// puts its chip beside the axis switch, not over it.
			for (const int width : {760, 480, 320}) {
				window->setWidth(width);
				settle(250);
				CHECK(laidOut());
				const auto area = view->property("plotArea").toRectF();
				const auto edge = view->mapToScene(QPointF(area.right() - 3, area.center().y())).toPoint();
				QTest::mouseMove(window, edge + QPoint(-6, 0));
				QTest::mouseMove(window, edge);
				settle(150);
				CHECK(!sceneRect(shown(content, "plotCursorChip")).intersects(sceneRect(shown(content, "plotTimeTitle"))));
				if (width < 760)
					shot(window, argc, argv, QStringLiteral("trace-plot-header-%1").arg(width));
				auto* back = shown(content, "plotBack");
				QTest::mouseMove(window, back->mapToScene(QPointF(back->width() + 12, back->height() / 2)).toPoint());
				settle(100);
			}
			window->setWidth(760);
			settle(250);
			CHECK(step() == 0 && following());

			// A host's words that change as it works, in the trailing slot: near
			// the width where the spans fold, the header folds at once when the
			// words grow and stays folded when they shrink - it no longer folds
			// and unfolds on every change. A change of the Plot's own width
			// still takes the step afresh, both ways.
			{
				QQmlComponent tagComponent(&engine);
				tagComponent.setData("import QtQuick; import QtQuick.Controls; Label { text: \"Rec\" }", QUrl());
				std::unique_ptr<QQuickItem> tag(qobject_cast<QQuickItem*>(tagComponent.create()));
				auto* trailingSlot = plotRoot->findChild<QQuickItem*>(QStringLiteral("plotTrailing"));
				CHECK(tag && trailingSlot);
				tag->setParentItem(trailingSlot);
				const QString shortWords = QStringLiteral("Rec");
				const QString longWords = QStringLiteral("12,345 reads not saved yet");
				const auto spansShown = [&] { return named(content, "plotPresets") != nullptr; };
				int threshold = 0, shortStep = 0, longStep = 0;
				for (int width = 760; width >= 240; width -= 4) {
					tag->setProperty("text", shortWords);
					window->setWidth(width);
					settle(40);
					shortStep = step();
					tag->setProperty("text", longWords);
					settle(40);
					longStep = step();
					CHECK(longStep >= shortStep);
					if (shortStep <= 1 && longStep >= 2) {
						threshold = width;
						break;
					}
				}
				CHECK(threshold > 0 && !spansShown());
				// Short and long, over and over: the step never comes down, the
				// spans stay folded, the header keeps its controls whole.
				for (int i = 0; i < 12; ++i) {
					tag->setProperty("text", i % 2 == 0 ? shortWords : longWords);
					settle(40);
					CHECK(step() == longStep && !spansShown());
				}
				tag->setProperty("text", shortWords);
				settle(40);
				CHECK(step() == longStep && plotRoot->property("narrowNeed").toInt() == shortStep);
				// The Plot's own width takes the step afresh: a pixel wider, the
				// step the short words need and the spans back; the long words
				// fold them again, and narrower still takes what it needs.
				const auto need = [&] { return plotRoot->property("narrowNeed").toInt(); };
				window->setWidth(threshold + 1);
				settle(80);
				CHECK(step() == need() && step() <= 1 && spansShown());
				window->setWidth(threshold);
				settle(80);
				CHECK(step() == need() && step() == shortStep && spansShown());
				tag->setProperty("text", longWords);
				settle(40);
				CHECK(step() >= 2 && !spansShown());
				window->setWidth(threshold - 120);
				settle(80);
				CHECK(step() == need() && step() >= longStep && !spansShown());
				window->setWidth(760);
				settle(80);
				CHECK(step() == 0 && spansShown());
				tag.reset();
				window->setWidth(700);
				settle(80);
				window->setWidth(760);
				settle(150);
				CHECK(step() == 0 && following());
			}
		}

		// Analysis: Ctrl and a drag draw a box, and its release zooms the time
		// to its width and the values to its height; Backspace goes back to the
		// view before it, and the Back button says when there is none.
		{
			CHECK(view->setProperty("following", false));
			settle(150);
			const double spanBefore = view->property("spanSeconds").toDouble();
			const auto area = view->property("plotArea").toRectF();
			const auto from = view->mapToScene(QPointF(area.left() + area.width() * 0.3, area.top() + area.height() * 0.2)).toPoint();
			const auto to = view->mapToScene(QPointF(area.left() + area.width() * 0.5, area.top() + area.height() * 0.6)).toPoint();
			QTest::mousePress(window, Qt::LeftButton, Qt::ControlModifier, from);
			QTest::mouseMove(window, (from + to) / 2);
			QTest::mouseMove(window, to);
			settle(100);
			CHECK(view->property("boxShown").toBool());
			// Its size on a chip at the corner under the pointer: outside the
			// box, inside the plot area.
			const auto caption = view->property("boxCaptionRect").toRectF();
			const auto corner = view->mapFromScene(QPointF(to));
			CHECK(!caption.isEmpty() && area.contains(caption) && caption.left() >= corner.x() && caption.top() >= corner.y() &&
			      caption.left() - corner.x() < 12 && caption.top() - corner.y() < 12);
			shot(window, argc, argv, QStringLiteral("trace-plot-box-760"));
			QTest::mouseRelease(window, Qt::LeftButton, Qt::ControlModifier, to);
			settle(200);
			CHECK(!view->property("boxShown").toBool() && !view->property("following").toBool() &&
			      !view->property("valueAuto").toBool() && view->property("spanSeconds").toDouble() < spanBefore * 0.3 &&
			      view->property("canGoBack").toBool() && shown(content, "plotBack")->property("enabled").toBool());
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_Backspace);
			settle(200);
			CHECK(view->property("valueAuto").toBool() && qFuzzyCompare(view->property("spanSeconds").toDouble(), spanBefore));
			// A level drag, no taller than a pixel: the time only, the values
			// left fitted.
			QTest::qWait(700);
			QTest::mousePress(window, Qt::LeftButton, Qt::ControlModifier, from);
			QTest::mouseMove(window, QPoint(to.x(), from.y()));
			QTest::mouseRelease(window, Qt::LeftButton, Qt::ControlModifier, QPoint(to.x(), from.y()));
			settle(200);
			CHECK(view->property("valueAuto").toBool() && view->property("spanSeconds").toDouble() < spanBefore * 0.3);
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_Backspace);
			settle(200);
			// Everything gone back on: the button says there is nothing left.
			while (view->property("canGoBack").toBool())
				QMetaObject::invokeMethod(view, "goBack");
			settle(100);
			CHECK(!shown(content, "plotBack")->property("enabled").toBool());
			CHECK(view->setProperty("following", true));
			settle(150);
		}

		// Analysis: the numbers stacked in lanes of their own (L). A lane each,
		// apart, in the order plotted, each fitted to its own number with its
		// own labels; the cursor's dot on each number in its lane at its
		// reading; a click on a lane's name focuses it; a box and the keys act
		// on the lane under the pointer, and Back takes it back. The traces keep
		// it (a project) and it is one step to undo. Too short for 40 px a
		// lane, the numbers share one axis again and L says why.
		{
			auto* plotRoot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			const auto plottedBefore = traces.plotted();
			const QString voltage = QStringLiteral("device.Voltage"), gainPath = QStringLiteral("device.Config.Gain");
			for (const auto& path : {voltage, gainPath})
				if (!traces.plotted().contains(path))
					CHECK(traces.plot(path).isEmpty());
			CHECK(view->setProperty("following", false));
			settle(200);
			CHECK(view->property("stackFits").toBool() && view->property("numberLanes").toList().isEmpty() &&
			      !view->property("stacked").toBool());
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_L);
			settle(300);
			CHECK(traces.stacked() && view->property("stacked").toBool());
			// One step, the newest.
			CHECK(history.undoText() == QStringLiteral("Stack the numbers in lanes") &&
			      traces.capture().value(QStringLiteral("stacked")).toBool());
			QStringList numbers;
			for (const auto& path : traces.plotted())
				if (!traces.categorical(path))
					numbers << path;
			auto lanes = view->property("numberLanes").toList();
			CHECK(numbers.size() >= 2 && lanes.size() == numbers.size() && view->property("valueAuto").toBool());
			const auto valuesArea = view->property("valuesArea").toRectF();
			const auto lane = [&](int i) { return view->property("numberLanes").toList().value(i).toMap(); };
			// A lane fitted to its own number: its readings in view, drawn as
			// k x value + b, inside its values with no more than the margins.
			const auto fitted = [&](int i) {
				const auto drawn = lane(i);
				const auto path = drawn.value(QStringLiteral("path")).toString();
				QVariantMap measured;
				if (!QMetaObject::invokeMethod(view, "statistics", Q_RETURN_ARG(QVariantMap, measured), Q_ARG(QString, path)))
					return false;
				const double k = traces.multiplier(path), b = traces.offset(path);
				const double one = k * measured.value(QStringLiteral("min")).toDouble() + b,
				             other = k * measured.value(QStringLiteral("max")).toDouble() + b;
				const double low = drawn.value(QStringLiteral("low")).toDouble(), high = drawn.value(QStringLiteral("high")).toDouble();
				return measured.value(QStringLiteral("count")).toInt() > 1 && low <= std::min(one, other) &&
				       high >= std::max(one, other) && high - low <= std::abs(other - one) * 1.25 + 1e-9;
			};
			QRectF above;
			for (int i = 0; i < lanes.size(); ++i) {
				const auto drawn = lanes[i].toMap();
				const auto path = drawn.value(QStringLiteral("path")).toString();
				const auto rect = drawn.value(QStringLiteral("rect")).toRectF();
				const auto values = drawn.value(QStringLiteral("valueRect")).toRectF();
				// Its own lane: at least 40 px, inside the numbers' part, under
				// the one above and never over it, its values inside it.
				CHECK(path == numbers[i] && rect.height() >= 40 && rect.top() >= valuesArea.top() - 0.5 &&
				      rect.bottom() <= valuesArea.bottom() + 0.5 && !rect.intersects(above) &&
				      (i == 0 || rect.top() >= above.bottom() - 0.01) && rect.contains(values));
				// Its own values: fitted to its own readings in view, drawn as
				// k x value + b, with labels of its own.
				QVariantMap measured;
				CHECK(QMetaObject::invokeMethod(view, "statistics", Q_RETURN_ARG(QVariantMap, measured), Q_ARG(QString, path)));
				const double k = traces.multiplier(path), b = traces.offset(path);
				const double drawnMin = std::min(k * measured.value(QStringLiteral("min")).toDouble() + b,
				                                 k * measured.value(QStringLiteral("max")).toDouble() + b);
				const double drawnMax = std::max(k * measured.value(QStringLiteral("min")).toDouble() + b,
				                                 k * measured.value(QStringLiteral("max")).toDouble() + b);
				const double low = drawn.value(QStringLiteral("low")).toDouble(), high = drawn.value(QStringLiteral("high")).toDouble();
				CHECK(measured.value(QStringLiteral("count")).toInt() > 1 && low <= drawnMin && high >= drawnMax &&
				      high - low <= (drawnMax - drawnMin) * 1.25 + 1e-9);
				const auto labels = drawn.value(QStringLiteral("labels")).toStringList();
				CHECK(labels.size() >= 2 && labels.size() <= 4);
				above = rect;
			}
			// The two numbers apart: one axis would hold both.
			CHECK(lane(0).value(QStringLiteral("high")).toDouble() < lane(1).value(QStringLiteral("high")).toDouble() ||
			      lane(0).value(QStringLiteral("low")).toDouble() > lane(1).value(QStringLiteral("low")).toDouble());
			CHECK(!named(content, "plotFittedChip") || !shown(content, "plotFittedChip")->isVisible());
			// The cursor: a dot on each number, in its lane, at its reading.
			const auto area = view->property("plotArea").toRectF();
			const auto middle = view->mapToScene(QPointF(area.left() + area.width() * 0.6, lane(0).value(QStringLiteral("rect")).toRectF().center().y())).toPoint();
			QTest::mouseMove(window, middle + QPoint(-5, 0));
			QTest::mouseMove(window, middle);
			settle(200);
			CHECK(view->property("cursorShown").toBool());
			for (int i = 0; i < numbers.size(); ++i) {
				const auto drawn = lane(i);
				const auto values = drawn.value(QStringLiteral("valueRect")).toRectF();
				const double low = drawn.value(QStringLiteral("low")).toDouble(), high = drawn.value(QStringLiteral("high")).toDouble();
				const double y = drawn.value(QStringLiteral("cursorY")).toDouble();
				QVariant at;
				CHECK(QMetaObject::invokeMethod(view, "valueAt", Q_RETURN_ARG(QVariant, at), Q_ARG(QString, numbers[i])) && at.isValid());
				const double expected = traces.multiplier(numbers[i]) * at.toDouble() + traces.offset(numbers[i]);
				const double read = high - (y - values.top()) / values.height() * (high - low);
				CHECK(y >= drawn.value(QStringLiteral("rect")).toRectF().top() && y <= drawn.value(QStringLiteral("rect")).toRectF().bottom() &&
				      std::abs(read - expected) <= (high - low) * 0.01);
			}
			shot(window, argc, argv, QStringLiteral("trace-plot-stacked-760"));
			// A click on a lane's name focuses its curve, again unfocuses it.
			const auto name = view->mapToScene(lane(1).value(QStringLiteral("nameRect")).toRectF().center()).toPoint();
			QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, name);
			settle(150);
			CHECK(view->property("focusedPath").toString() == numbers[1]);
			QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, name);
			settle(150);
			CHECK(view->property("focusedPath").toString().isEmpty());
			// A box in the second lane zooms its values and leaves the first.
			const double secondBeforeBox = lane(1).value(QStringLiteral("high")).toDouble() - lane(1).value(QStringLiteral("low")).toDouble();
			const auto second = lane(1).value(QStringLiteral("valueRect")).toRectF();
			const auto from = view->mapToScene(QPointF(area.left() + area.width() * 0.3, second.top() + second.height() * 0.2)).toPoint();
			const auto to = view->mapToScene(QPointF(area.left() + area.width() * 0.5, second.top() + second.height() * 0.7)).toPoint();
			QTest::mousePress(window, Qt::LeftButton, Qt::ControlModifier, from);
			QTest::mouseMove(window, (from + to) / 2);
			QTest::mouseMove(window, to);
			settle(100);
			CHECK(view->property("boxShown").toBool() && view->property("boxCaptionRect").toRectF().isValid());
			QTest::mouseRelease(window, Qt::LeftButton, Qt::ControlModifier, to);
			settle(250);
			const double secondSpan = lane(1).value(QStringLiteral("high")).toDouble() - lane(1).value(QStringLiteral("low")).toDouble();
			// The first lane still fits its own readings, now in the boxed time.
			CHECK(!view->property("valueAuto").toBool() && secondSpan < secondBeforeBox * 0.6 && secondSpan > secondBeforeBox * 0.4 &&
			      fitted(0));
			// Stacked, the lane boxed says it is by hand on its own Auto chip,
			// after its name, not over it; the shared "Auto (A)" is not shown.
			const auto secondAuto = QStringLiteral("plotLaneAuto_") + lane(1).value(QStringLiteral("path")).toString();
			auto* autoButton = shown(content, qPrintable(secondAuto));
			CHECK(autoButton && autoButton->mapToItem(view, QPointF(0, 0)).x() >= lane(1).value(QStringLiteral("nameRect")).toRectF().right() &&
			      !named(content, "plotAuto") && lane(1).value(QStringLiteral("manual")).toBool() &&
			      !lane(0).value(QStringLiteral("manual")).toBool());
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_Backspace);
			settle(250);
			CHECK(view->property("valueAuto").toBool());
			// Up over the first lane moves its values, not the second's.
			const auto firstCentre = view->mapToScene(QPointF(area.center().x(), lane(0).value(QStringLiteral("rect")).toRectF().center().y())).toPoint();
			QTest::mouseMove(window, firstCentre);
			settle(100);
			const auto secondBefore = lane(1);
			const double firstLow = lane(0).value(QStringLiteral("low")).toDouble();
			QTest::keyClick(window, Qt::Key_Up);
			settle(250);
			CHECK(lane(0).value(QStringLiteral("low")).toDouble() > firstLow &&
			      lane(1).value(QStringLiteral("low")) == secondBefore.value(QStringLiteral("low")) && !view->property("valueAuto").toBool());
			// A fits every lane again.
			QTest::keyClick(window, Qt::Key_A);
			settle(250);
			CHECK(view->property("valueAuto").toBool());
			// S3-E. A chip's Lane range: that lane between two typed numbers,
			// the other left fitted; the graph menu's Range of every lane.
			{
				const auto second = lane(1).value(QStringLiteral("path")).toString();
				auto* chipMenu = window->findChild<QObject*>(QStringLiteral("plotChipMenu"));
				CHECK(chipMenu && QMetaObject::invokeMethod(chipMenu, "openFor", Q_ARG(QVariant, second)));
				settle(300);
				auto* laneItem = shown(content, "plotChipValueRange");
				CHECK(laneItem && laneItem->property("text").toString() == QStringLiteral("Lane range\u2026"));
				if (laneItem)
					QMetaObject::invokeMethod(laneItem, "triggered");
				if (chipMenu)
					QMetaObject::invokeMethod(chipMenu, "close");
				settle(250);
				auto* from = shown(content, "plotValueFrom");
				auto* to = shown(content, "plotValueTo");
				CHECK(from && to && shown(content, "plotValueRangeTitle")->property("text").toString() == QStringLiteral("Range of ") + second);
				if (from && to) {
					from->setProperty("text", QStringLiteral("0"));
					to->setProperty("text", QStringLiteral("10"));
					click(window, shown(content, "plotValueApply"));
					settle(250);
				}
				CHECK(lane(1).value(QStringLiteral("low")).toDouble() == 0.0 && lane(1).value(QStringLiteral("high")).toDouble() == 10.0 &&
				      lane(1).value(QStringLiteral("manual")).toBool() && !lane(0).value(QStringLiteral("manual")).toBool());
				shot(window, argc, argv, QStringLiteral("trace-plot-lane-range-760"));
				// Every lane at once, from the graph menu; Backspace undoes it.
				QString why;
				CHECK(QMetaObject::invokeMethod(view, "setValueRange", Q_RETURN_ARG(QString, why), Q_ARG(qreal, -1.0), Q_ARG(qreal, 1.0),
				                                Q_ARG(QString, QString())) && why.isEmpty());
				settle(200);
				bool every = true;
				for (int i = 0; i < view->property("numberLanes").toList().size(); ++i)
					every = every && lane(i).value(QStringLiteral("low")).toDouble() == -1.0 && lane(i).value(QStringLiteral("high")).toDouble() == 1.0;
				CHECK(every);
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_Backspace);
				settle(250);
				CHECK(lane(1).value(QStringLiteral("high")).toDouble() == 10.0 && !lane(0).value(QStringLiteral("manual")).toBool());
				CHECK(QMetaObject::invokeMethod(view, "setValueRange", Q_RETURN_ARG(QString, why), Q_ARG(qreal, 0.0), Q_ARG(qreal, 1.0),
				                                Q_ARG(QString, QStringLiteral("device.NoSuch"))) &&
				      why == QStringLiteral("device.NoSuch has no lane of numbers."));
				QTest::keyClick(window, Qt::Key_A);
				settle(250);
				CHECK(view->property("valueAuto").toBool());
			}
			// Too short for a 40 px lane each: one axis again, and L says why.
			const int tall = window->height();
			window->setHeight(170);
			settle(300);
			CHECK(!view->property("stackFits").toBool() && view->property("numberLanes").toList().isEmpty() &&
			      !view->property("valueLabels").toStringList().isEmpty());
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_L);
			settle(150);
			CHECK(!traces.stacked());
			QTest::keyClick(window, Qt::Key_L);
			settle(150);
			CHECK(!traces.stacked() &&
			      plotRoot->property("notice").toString() ==
			          QStringLiteral("Too many numbers to stack at this height. Make the Plot taller or remove a curve."));
			plotRoot->setProperty("notice", QString());
			window->setHeight(tall);
			settle(300);
			// One step: undo stacks them again, and undo once more puts them on
			// one axis.
			CHECK(history.undoText() == QStringLiteral("Put the numbers on one axis") && history.undo() && traces.stacked());
			settle(200);
			CHECK(view->property("numberLanes").toList().size() == numbers.size());
			CHECK(history.undo() && !traces.stacked());
			settle(200);
			CHECK(view->property("numberLanes").toList().isEmpty() && view->property("valueAuto").toBool());
			for (const auto& path : traces.plotted())
				if (!plottedBefore.contains(path))
					traces.unplot(path);
			CHECK(view->setProperty("following", true));
			settle(150);
		}

		// Analysis: the readings in view as text for a spreadsheet and as a
		// CSV file, and the picture onto the clipboard, each said once.
		{
			auto* plotRoot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			CHECK(plotRoot);
			int readings = 0;
			CHECK(QMetaObject::invokeMethod(view, "readingsInRange", Q_RETURN_ARG(int, readings)) && readings > 0);
			QString text;
			CHECK(QMetaObject::invokeMethod(view, "valuesText", Q_RETURN_ARG(QString, text), Q_ARG(bool, false)));
			const auto lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
			CHECK(lines.size() == readings + 1 && lines.first().startsWith(QStringLiteral("Time of day\tSeconds from start\t")) &&
			      lines.first().contains(QStringLiteral("device.Voltage")));
			// A state in words, a number as read.
			CHECK(text.contains(QStringLiteral("\ttrue")) || text.contains(QStringLiteral("\tfalse")));
			CHECK(QMetaObject::invokeMethod(plotRoot, "copyValues"));
			settle(50);
			CHECK(QGuiApplication::clipboard()->text() == text &&
			      plotRoot->property("notice").toString().startsWith(QStringLiteral("Copied ")));
			const auto file = QDir::temp().filePath(QStringLiteral("telemetry-plot-check.csv"));
			QFile::remove(file);
			QVariant savedOk;
			CHECK(QMetaObject::invokeMethod(plotRoot, "saveValuesTo", Q_RETURN_ARG(QVariant, savedOk),
			                                Q_ARG(QVariant, QVariant(QUrl::fromLocalFile(file)))) && savedOk.toBool());
			QFile csv(file);
			const bool saved = csv.open(QIODevice::ReadOnly);
			const auto written = saved ? QString::fromUtf8(csv.readAll()) : QString();
			CHECK(saved && written.startsWith(QStringLiteral("Time of day,Seconds from start,")) &&
			      written.count(QLatin1Char('\n')) == readings + 1);
			csv.close();
			QFile::remove(file);
			CHECK(plotRoot->property("notice").toString().startsWith(QStringLiteral("Saved ")));
			CHECK(plotRoot->property("noticeKind").toString() == QStringLiteral("done"));
			// A recording, or another database, is no place for a table: it stays as it is.
			const auto held = QByteArray("SQLite format 3\0", 16) + "readings of a night";
			const auto beside = file + QStringLiteral("-wal");
			for (const auto& [target, bytes] : {std::pair(file, held), std::pair(file, QByteArray("not written out yet")), std::pair(beside, QByteArray("not written out yet"))}) {
				for (const auto& [name, content] : {std::pair(file, target == beside ? held : bytes), std::pair(beside, QByteArray("not written out yet"))}) {
					QFile out(name);
					if (name == beside && bytes == held)
						continue; // nobody has it open
					CHECK(out.open(QIODevice::WriteOnly) && out.write(content) == content.size());
				}
				CHECK(QMetaObject::invokeMethod(plotRoot, "saveValuesTo", Q_RETURN_ARG(QVariant, savedOk), Q_ARG(QVariant, QVariant(QUrl::fromLocalFile(target)))) && !savedOk.toBool());
				QFile kept(target);
				CHECK(kept.open(QIODevice::ReadOnly) && kept.readAll() == bytes);
				CHECK(plotRoot->property("notice").toString() == target + QStringLiteral(" could not be written: it is a recording or another database, and a table does not take its place; give the table another name") &&
				      plotRoot->property("noticeKind").toString() == QStringLiteral("refusal"));
			}
			CHECK(QFile::remove(file) && QFile::remove(beside));
			// And where neither is any more it is written.
			CHECK(QMetaObject::invokeMethod(plotRoot, "saveValuesTo", Q_RETURN_ARG(QVariant, savedOk), Q_ARG(QVariant, QVariant(QUrl::fromLocalFile(file)))) && savedOk.toBool() &&
			      QFile::remove(file));
			settle(300);
			// The picture: the graph with its chips, without the toolbar, the
			// notice line or the pointer's cursor.
			const auto middle = view->mapToScene(view->property("plotArea").toRectF().center()).toPoint();
			QTest::mouseMove(window, middle + QPoint(-5, 0));
			QTest::mouseMove(window, middle);
			settle(100);
			CHECK(view->property("cursorShown").toBool());
			QGuiApplication::clipboard()->clear();
			CHECK(QMetaObject::invokeMethod(plotRoot, "copyPicture"));
			CHECK(!view->property("cursorShown").toBool());
			CHECK(QTest::qWaitFor([] { return !QGuiApplication::clipboard()->image().isNull(); }, 3000));
			auto* picture = shown(content, "plotPicture");
			auto* follow = shown(content, "plotFollow");
			const auto image = QGuiApplication::clipboard()->image();
			const double ratio = window->effectiveDevicePixelRatio();
			CHECK(std::abs(image.height() - picture->height() * ratio) <= 1 &&
			      image.height() < qobject_cast<QQuickItem*>(plotRoot)->height() * ratio - 8 &&
			      picture->mapToScene(QPointF(0, 0)).y() >= follow->mapToScene(QPointF(0, follow->height())).y());
			CHECK(plotRoot->property("notice").toString() == QStringLiteral("Copied the picture."));
			// "Copied …" leaves on its own after five seconds.
			QElapsedTimer noticeShown;
			noticeShown.start();
			CHECK(QTest::qWaitFor([plotRoot] { return plotRoot->property("notice").toString().isEmpty(); }, 7000));
			CHECK(noticeShown.elapsed() >= 4500 && !named(content, "plotNotice"));
		}

		// Analysis: the measurements. M turns the chips into a table of every
		// curve over the time in view; a reference and an end (Shift and a
		// click) make the range theirs, shaded; a state gives its shares of
		// the time; Min and Max put the cursor on their reading.
		{
			auto* plotRoot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			CHECK(view->setProperty("following", false));
			settle(150);
			CHECK(plotRoot->setProperty("measuring", true));
			settle(300);
			CHECK(shown(content, "plotMeasure") && !named(content, "plotLegend") &&
			      all(content, "plotMeasureRow").size() == traces.plotted().size());
			CHECK(shown(content, "plotMeasureRange")->property("text").toString().startsWith(QStringLiteral("In view · ")));
			const auto stat = [&](const QString& path) {
				QVariantMap out;
				CHECK(QMetaObject::invokeMethod(view, "statistics", Q_RETURN_ARG(QVariantMap, out), Q_ARG(QString, path)));
				return out;
			};
			const auto voltage = stat(QStringLiteral("device.Voltage"));
			const double low = voltage.value("min").toDouble(), high = voltage.value("max").toDouble(),
			             mean = voltage.value("mean").toDouble();
			CHECK(voltage.value("count").toInt() > 0 && low <= mean && mean <= high &&
			      qFuzzyCompare(voltage.value("peakToPeak").toDouble() + 1, high - low + 1) && voltage.value("deviation").toDouble() >= 0);
			const auto ready = stat(QStringLiteral("device.Ready"));
			double shares = 0;
			for (const auto& share : ready.value("shares").toList())
				shares += share.toMap().value("share").toDouble();
			CHECK(ready.value("count").toInt() > 0 && std::abs(shares - 1) < 1e-9 && ready.value("changes").toInt() >= 0);
			CHECK(shown(content, "plotMeasureShares")->property("text").toString().contains(QStringLiteral("% of the time")));
			// Min puts the cursor on the lowest reading.
			CHECK(QMetaObject::invokeMethod(view, "putCursorAt", Q_ARG(qreal, voltage.value("minUtcMs").toDouble())));
			settle(100);
			CHECK(view->property("cursorShown").toBool() &&
			      std::abs(view->property("cursorUtcMs").toDouble() - voltage.value("minUtcMs").toDouble()) < 1);
			// A reference, then Shift and a click: the end; the range is theirs.
			const auto area = view->property("plotArea").toRectF();
			const auto at = [&](double part) {
				return view->mapToScene(QPointF(area.left() + area.width() * part, area.center().y())).toPoint();
			};
			QTest::mouseMove(window, at(0.4) + QPoint(-5, 0));
			QTest::mouseMove(window, at(0.4));
			settle(60);
			QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, at(0.4));
			settle(60);
			QTest::mouseMove(window, at(0.6) + QPoint(-5, 0));
			QTest::mouseMove(window, at(0.6));
			settle(60);
			QTest::mouseClick(window, Qt::LeftButton, Qt::ShiftModifier, at(0.6));
			settle(200);
			QVariantMap range;
			CHECK(QMetaObject::invokeMethod(view, "measureRange", Q_RETURN_ARG(QVariantMap, range)));
			CHECK(view->property("referenceShown").toBool() && view->property("endShown").toBool() && range.value("pinned").toBool() &&
			      range.value("seconds").toDouble() > 0 &&
			      shown(content, "plotMeasureRange")->property("text").toString().startsWith(QStringLiteral("Reference to end · ")));
			// The end's chip: how long after the reference, then its time of
			// day, beside the reference's chip; the cursor's chip steps aside
			// while the cursor sits on the end.
			const QRegularExpression endWords(QStringLiteral("^Δ \\d+\\.\\d{3} s · \\d\\d:\\d\\d:\\d\\d\\.\\d{3}$"));
			auto* endChip = shown(content, "plotEndChip");
			// The reference's chip beside it, or merged into it when they crowd.
			auto* referenceChip = named(content, "plotReferenceChip");
			CHECK(endWords.match(shown(content, "plotEndText")->property("text").toString()).hasMatch() &&
			      (!referenceChip || endChip->x() >= referenceChip->x() + referenceChip->width() + 3.5 ||
			       endChip->x() + endChip->width() <= referenceChip->x() - 3.5) &&
			      view->property("cursorUtcMs").toDouble() == view->property("endUtcMs").toDouble() && !named(content, "plotCursorChip"));
			CHECK(shown(content, "plotMeasureTitle_now")->property("text").toString() == QStringLiteral("At cursor"));
			// The pointer up to the table: the cursor goes, and the first column
			// gives the readings at the end, Δ the end minus the reference.
			auto* rangeCaption = shown(content, "plotMeasureRange");
			const auto onCaption = rangeCaption->mapToScene(QPointF(rangeCaption->width() / 2, rangeCaption->height() / 2)).toPoint();
			QTest::mouseMove(window, onCaption);
			settle(200);
			CHECK(!view->property("cursorShown").toBool() && shown(content, "plotEndChip") &&
			      shown(content, "plotMeasureTitle_now")->property("text").toString() == QStringLiteral("At end"));
			const auto rowOf = [&](const QString& path) {
				for (auto* row : all(content, "plotMeasureRow"))
					if (row->property("path").toString() == path)
						return row;
				throw std::runtime_error("no Measure row for " + path.toStdString());
			};
			const auto cellText = [](QQuickItem* row, const char* name) { return shown(row, name)->property("text").toString(); };
			const auto plotText = [&](const char* function, const QVariant& value) {
				QVariant out;
				CHECK(QMetaObject::invokeMethod(plotRoot, function, Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, value)));
				return out.toString();
			};
			const QString voltagePath = QStringLiteral("device.Voltage");
			QVariant atEnd, atReference;
			CHECK(QMetaObject::invokeMethod(view, "endValue", Q_RETURN_ARG(QVariant, atEnd), Q_ARG(QString, voltagePath)) &&
			      QMetaObject::invokeMethod(view, "referenceValue", Q_RETURN_ARG(QVariant, atReference), Q_ARG(QString, voltagePath)) &&
			      atEnd.isValid() && atReference.isValid());
			auto* voltageRow = rowOf(voltagePath);
			CHECK(cellText(voltageRow, "plotMeasure_now") == plotText("valueText", atEnd) &&
			      cellText(voltageRow, "plotMeasure_delta") == plotText("deltaText", QVariant(atEnd.toDouble() - atReference.toDouble())));
			// The Unit column (VL-3f §9.3): only while a unit is declared; the
			// figures stay bare numbers and the row says the unit once.
			CHECK(!named(content, "plotMeasureUnitTitle"));
			traces.setUnit(voltagePath, QStringLiteral("V"));
			settle(200);
			voltageRow = rowOf(voltagePath);
			CHECK(shown(content, "plotMeasureUnitTitle") && cellText(voltageRow, "plotMeasureUnit") == QStringLiteral("V") &&
			      cellText(voltageRow, "plotMeasure_now") == plotText("valueText", atEnd));
			traces.setUnit(voltagePath, QString());
			settle(200);
			voltageRow = rowOf(voltagePath);
			CHECK(!named(content, "plotMeasureUnitTitle"));
			// A state gives its reading in words and no Δ; its shares span the
			// figures after them.
			auto* readyRow = rowOf(QStringLiteral("device.Ready"));
			auto* measure = shown(content, "plotMeasure");
			const double cell = measure->property("cell").toDouble();
			const auto readyNow = cellText(readyRow, "plotMeasure_now");
			CHECK((readyNow == QStringLiteral("true") || readyNow == QStringLiteral("false")) &&
			      cellText(readyRow, "plotMeasure_delta").isEmpty() && measure->property("columns").toInt() == 7 &&
			      std::abs(shown(readyRow, "plotMeasureShares")->width() - cell * 5) < 0.5);
			// Mean and Std dev to one decimal more than Min and Max; the × kept
			// apart from the last figure.
			const auto decimals = [](const QString& text) {
				const auto at = text.indexOf(QLatin1Char('.'));
				return at < 0 ? 0 : int(text.size() - at - 1);
			};
			for (auto* row : {voltageRow, rowOf(QStringLiteral("device.Config.Gain"))}) {
				const int places = std::max(decimals(cellText(row, "plotMeasure_min")), decimals(cellText(row, "plotMeasure_max"))) + 1;
				auto* last = shown(row, "plotMeasure_std");
				auto* remove = shown(row, "plotMeasureRemove");
				CHECK(decimals(cellText(row, "plotMeasure_mean")) == places && decimals(cellText(row, "plotMeasure_std")) == places &&
				      remove->x() - (last->x() + last->width()) >= 3);
			}
			// Min and Max are links: the pointing hand, and what a click does.
			auto* minimum = shown(voltageRow, "plotMeasure_min");
			QTest::mouseMove(window, minimum->mapToScene(QPointF(minimum->width() - 4, minimum->height() / 2)).toPoint());
			settle(900);
			CHECK(withText(content, QStringLiteral("Put the cursor on this reading, ")) &&
			      window->cursor().shape() == Qt::PointingHandCursor);
			QTest::mouseMove(window, onCaption);
			settle(200);
			// A column hidden under the pointer destroys the cell it hovers: the
			// row's tooltip must not stay off for good with that cell's count.
			{
				auto* columnLayout = window->findChild<QObject*>(QStringLiteral("plotMeasureColumnLayout"));
				CHECK(columnLayout);
				QTest::mouseMove(window, minimum->mapToScene(QPointF(minimum->width() - 5, minimum->height() / 2)).toPoint());
				QTest::mouseMove(window, minimum->mapToScene(QPointF(minimum->width() - 4, minimum->height() / 2)).toPoint());
				settle(300);
				CHECK(rowOf(voltagePath)->property("extremeHovers").toInt() == 1);
				CHECK(QMetaObject::invokeMethod(columnLayout, "setShown", Q_ARG(QString, QStringLiteral("mean")), Q_ARG(bool, false)));
				settle(300);
				QTest::mouseMove(window, onCaption);
				settle(200);
				CHECK(rowOf(voltagePath)->property("extremeHovers").toInt() == 0);
				CHECK(QMetaObject::invokeMethod(columnLayout, "reset"));
				settle(300);
				voltageRow = rowOf(voltagePath);
			}
			// A curve drawn ×k+b says so after its name, as its chip does; the
			// figures stay the readings.
			CHECK(traces.setAppearance(voltagePath, QString(), 2, 0));
			settle(150);
			bool scaled = false;
			for (auto* child : shown(voltageRow, "plotMeasureTransform")->childItems())
				scaled = scaled || child->property("text").toString() == QStringLiteral("×2");
			CHECK(scaled && cellText(voltageRow, "plotMeasure_now") == plotText("valueText", atEnd));
			shot(window, argc, argv, QStringLiteral("trace-plot-measure-760"));
			CHECK(traces.setAppearance(voltagePath, QString(), 1, 0));
			// Narrower: the Name column keeps nine body characters, five figures
			// beside it, then three (At…, Min, Max); the row's tooltip gives the
			// others. Three are the least: at a 320 px dock the Name takes what
			// they leave, and the row is still whole inside the Plot.
			const auto narrowed = [&](int width, int columns, const QStringList& tip, bool nameKept = true) {
				window->setWidth(width);
				settle(300);
				auto* row = rowOf(voltagePath);
				auto* nameText = shown(row, "plotMeasureName");
				auto* remove = shown(row, "plotMeasureRemove");
				const double name = nameText->parentItem()->width();
				CHECK(measure->property("columns").toInt() == columns &&
				      (nameKept ? name >= measure->property("nameWidth").toDouble() - 0.5 : name > 0) &&
				      remove->x() + remove->width() <= row->width() + 0.5 &&
				      remove->mapToScene(QPointF(remove->width(), 0)).x() <= window->width() + 0.5);
				const auto hidden = row->property("hidden").toString();
				CHECK(hidden.split(QStringLiteral(" · ")).size() == tip.size());
				for (int i = 0; i < tip.size(); ++i)
					CHECK(hidden.split(QStringLiteral(" · "))[i].startsWith(tip[i] + QLatin1Char(' ')));
				QTest::mouseMove(window, nameText->mapToScene(QPointF(4, nameText->height() / 2)).toPoint());
				settle(900);
				CHECK(withText(content, hidden));
				QTest::mouseMove(window, rangeCaption->mapToScene(QPointF(8, rangeCaption->height() / 2)).toPoint());
				settle(100);
			};
			narrowed(560, 5, {QStringLiteral("Pk-pk"), QStringLiteral("Std dev")});
			CHECK(named(rowOf(voltagePath), "plotMeasure_delta") && !named(rowOf(voltagePath), "plotMeasure_pkpk"));
			narrowed(400, 3, {QStringLiteral("Δ"), QStringLiteral("Mean"), QStringLiteral("Pk-pk"), QStringLiteral("Std dev")});
			narrowed(320, 3, {QStringLiteral("Δ"), QStringLiteral("Mean"), QStringLiteral("Pk-pk"), QStringLiteral("Std dev")}, false);
			CHECK(!named(rowOf(voltagePath), "plotMeasure_delta") && named(rowOf(voltagePath), "plotMeasure_max"));
			shot(window, argc, argv, QStringLiteral("trace-plot-measure-320"));
			window->setWidth(760);
			settle(300);
			// CO-1c: the Measure table's columns the user arranges. Std dev moved
			// before the reading: the titles and every row's cells together, a
			// state's shares over the widest run left (Min to Pk-pk); Min hidden,
			// then in the row's tooltip; Mean widened; Reset gives the table back.
			{
				auto* layout = measure->findChild<QObject*>(QStringLiteral("plotMeasureColumnLayout"));
				CHECK(layout && layout->property("key").toString() == QStringLiteral("plot.measure") &&
				      shown(content, "plotMeasureColumnHeader"));
				const auto left = [](QQuickItem* item) { return item->mapToScene(QPointF{}).x(); };
				const auto lined = [&](const char* key) {
					auto* title = shown(content, (QStringLiteral("plotMeasureTitle_") + QLatin1String(key)).toUtf8().constData());
					for (auto* row : all(content, "plotMeasureRow")) {
						auto* cell = named(row, (QStringLiteral("plotMeasure_") + QLatin1String(key)).toUtf8().constData());
						if (cell && cell->isVisible() && std::abs(left(cell) - left(title)) > 0.5)
							return false;
					}
					return true;
				};
				bool done = false;
				CHECK(QMetaObject::invokeMethod(layout, "move", Q_RETURN_ARG(bool, done), Q_ARG(QString, QStringLiteral("std")),
				                                Q_ARG(int, 2)));
				settle(150);
				CHECK(done && left(shown(content, "plotMeasureTitle_std")) < left(shown(content, "plotMeasureTitle_now")) &&
				      lined("std") && lined("now") && lined("min"));
				auto* shares = shown(rowOf(QStringLiteral("device.Ready")), "plotMeasureShares");
				CHECK(std::abs(shares->width() - cell * 4) < 0.5 &&
				      std::abs(left(shares) - left(shown(content, "plotMeasureTitle_min"))) < 0.5);
				CHECK(QMetaObject::invokeMethod(layout, "setShown", Q_RETURN_ARG(bool, done), Q_ARG(QString, QStringLiteral("min")),
				                                Q_ARG(bool, false)));
				settle(150);
				CHECK(done && !named(content, "plotMeasureTitle_min") &&
				      rowOf(voltagePath)->property("hidden").toString().contains(QStringLiteral("Min ")) && lined("max"));
				CHECK(QMetaObject::invokeMethod(layout, "setWidthEms", Q_RETURN_ARG(bool, done), Q_ARG(QString, QStringLiteral("mean")),
				                                Q_ARG(double, 12.0)));
				settle(150);
				CHECK(done && shown(content, "plotMeasureTitle_mean")->width() > cell + 20 && lined("mean") && lined("pkpk"));
				shot(window, argc, argv, QStringLiteral("trace-plot-measure-arranged"));
				bool reset = false;
				CHECK(QMetaObject::invokeMethod(layout, "reset", Q_RETURN_ARG(bool, reset)));
				settle(150);
				CHECK(reset && named(content, "plotMeasureTitle_min") &&
				      left(shown(content, "plotMeasureTitle_now")) < left(shown(content, "plotMeasureTitle_std")) &&
				      std::abs(shown(rowOf(QStringLiteral("device.Ready")), "plotMeasureShares")->width() - cell * 5) < 0.5);
			}
			// The designer's later list for the Measure table and the pins.
			// Column titles say what they are on hover.
			{
				const auto hoverTip = [&](QQuickItem* target, const QString& prefix) {
					const auto centre = target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
					QTest::mouseMove(window, centre + QPoint(-3, 0));
					QTest::mouseMove(window, centre);
					settle(900);
					const bool found = withText(content, prefix) != nullptr;
					QTest::mouseMove(window, QPoint(4, 4));
					settle(100);
					return found;
				};
				CHECK(hoverTip(shown(content, "plotMeasureTitle_mean"), QStringLiteral("Mean of the ")));
				CHECK(hoverTip(shown(content, "plotMeasureTitle_pkpk"), QStringLiteral("Peak to peak: Max − Min")));
				CHECK(hoverTip(shown(content, "plotMeasureTitle_std"), QStringLiteral("Spread about the mean: the AC RMS of the readings")));
				CHECK(hoverTip(shown(content, "plotMeasureTitle_delta"), QStringLiteral("Change from the reference")));
			}
			// Failed reads go in the range caption.
			{
				QVariantMap range;
				CHECK(QMetaObject::invokeMethod(view, "measureRange", Q_RETURN_ARG(QVariantMap, range)));
				const int failedBefore = range.value("failed").toInt();
				const auto anchor = traces.anchor();
				for (int part = 1; part <= 2; ++part) {
					const double utc = range.value("fromUtcMs").toDouble() +
					                   (range.value("toUtcMs").toDouble() - range.value("fromUtcMs").toDouble()) * part / 3;
					traces.append(frame(anchor.monotonicNs + qint64((utc - double(anchor.utcMs)) * 1e6),
					                    {{1, 0, bits(S::F32, 4, floatBits(9.0f))}}, false));
				}
				settle(300);
				CHECK(shown(content, "plotMeasureRange")->property("text").toString()
				          .endsWith(QStringLiteral(" · %1 failed reads").arg(failedBefore + 2)));
			}
			// The graph's menu: the pins together, and Pin end without a reference.
			{
				const auto area = view->property("plotArea").toRectF();
				const auto openMenu = [&](double part) {
					QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
					                  view->mapToScene(QPointF(area.left() + area.width() * part, area.center().y())).toPoint());
					settle(300);
				};
				const auto closeMenu = [&]() {
					if (auto* menu = window->findChild<QObject*>(QStringLiteral("plotGraphMenu")))
						QMetaObject::invokeMethod(menu, "close");
					settle(150);
				};
				const auto menuY = [&](const char* name) {
					auto* item = shown(content, name);
					return item->mapToScene(QPointF(0, 0)).y();
				};
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_Escape);
				settle(100);
				QTest::keyClick(window, Qt::Key_Escape);
				settle(100);
				CHECK(!view->property("referenceShown").toBool() && !view->property("endShown").toBool());
				openMenu(0.3);
				CHECK(menuY("plotMenuPin") < menuY("plotMenuPinEnd") && menuY("plotMenuPinEnd") < menuY("plotMenuUnpinEnd") &&
				      menuY("plotMenuUnpinEnd") < menuY("plotMenuUnpin") && menuY("plotMenuUnpin") < menuY("plotMenuMeasure"));
				CHECK(shown(content, "plotMenuPinEnd")->property("enabled").toBool() &&
				      !shown(content, "plotMenuUnpinEnd")->property("enabled").toBool() &&
				      !shown(content, "plotMenuUnpin")->property("enabled").toBool());
				// No reference: Pin end pins one first.
				QMetaObject::invokeMethod(shown(content, "plotMenuPinEnd"), "triggered");
				closeMenu();
				CHECK(view->property("referenceShown").toBool() && !view->property("endShown").toBool());
				auto* saveDialog = window->findChild<QObject*>(QStringLiteral("plotSaveDialog"));
				CHECK(saveDialog && saveDialog->property("title").toString() == QStringLiteral("Save the values in view"));
				openMenu(0.6);
				QMetaObject::invokeMethod(shown(content, "plotMenuPinEnd"), "triggered");
				closeMenu();
				CHECK(view->property("endShown").toBool());
				// The save dialog follows the range.
				CHECK(saveDialog->property("title").toString() == QStringLiteral("Save the values from the reference to the end"));
				openMenu(0.6);
				CHECK(shown(content, "plotMenuUnpinEnd")->property("enabled").toBool());
				QMetaObject::invokeMethod(shown(content, "plotMenuUnpinEnd"), "triggered");
				closeMenu();
				CHECK(!view->property("endShown").toBool() && view->property("referenceShown").toBool() &&
				      saveDialog->property("title").toString() == QStringLiteral("Save the values in view"));
				openMenu(0.6);
				QMetaObject::invokeMethod(shown(content, "plotMenuPinEnd"), "triggered");
				closeMenu();
				CHECK(view->property("endShown").toBool());
			}
			// The end's chip at 320 px: never over the reference's chip or the
			// axis switch; merged into one chip when they would collide.
			{
				const auto apart = [](QQuickItem* a, QQuickItem* b) {
					return a->x() + a->width() <= b->x() || b->x() + b->width() <= a->x();
				};
				const QRegularExpression endWords(QStringLiteral("^Δ \\d+\\.\\d{3} s · \\d\\d:\\d\\d:\\d\\d\\.\\d{3}$"));
				for (const int width : {760, 320}) {
					window->setWidth(width);
					settle(400);
					auto* endChip = shown(content, "plotEndChip");
					auto* axis = shown(content, "plotTimeTitle");
					auto* referenceChip = named(content, "plotReferenceChip");
					CHECK(apart(endChip, axis) && (!referenceChip || apart(endChip, referenceChip)) &&
					      (!referenceChip || apart(referenceChip, axis)) && endChip->x() >= 0 &&
					      endChip->x() + endChip->width() <= endChip->parentItem()->width());
					CHECK(endWords.match(shown(content, "plotEndText")->property("text").toString()).hasMatch());
					if (width == 320)
						CHECK(!referenceChip);
				}
				window->setWidth(760);
				settle(400);
			}
			// The Menu key on a focused Measure row opens the chip menu.
			{
				auto* row = rowOf(voltagePath);
				row->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_Menu);
				settle(300);
				auto* chipMenu = window->findChild<QObject*>(QStringLiteral("plotChipMenu"));
				CHECK(chipMenu && chipMenu->property("visible").toBool() && chipMenu->property("path").toString() == voltagePath);
				CHECK(shown(content, "plotChipMinimum") && shown(content, "plotChipMaximum"));
				QMetaObject::invokeMethod(chipMenu, "close");
				settle(150);
			}
			// Many curves: the rows stop at 40 % of the Plot's height and
			// scroll, and the graph keeps its room.
			for (int i = 0; i < 12; ++i)
				CHECK(traces.plot(QStringLiteral("device.Many%1").arg(i)).isEmpty());
			settle(300);
			{
				auto* rows = shown(content, "plotMeasureRows");
				const double rowHeight = all(content, "plotMeasureRow").first()->height();
				const double rowsCap = std::max(3 * rowHeight, qobject_cast<QQuickItem*>(plotRoot)->height() * 0.4);
				CHECK(rows->height() <= rowsCap + 0.5 && rows->property("contentHeight").toDouble() > rows->height() + rowHeight &&
				      view->height() >= plotRoot->property("graphMinimumHeight").toDouble() - 0.5);
				shot(window, argc, argv, QStringLiteral("trace-plot-measure-many-760"));
			}
			for (int i = 0; i < 12; ++i)
				traces.unplot(QStringLiteral("device.Many%1").arg(i));
			settle(200);
			// Esc: the end first, then the reference.
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_Escape);
			settle(100);
			CHECK(!view->property("endShown").toBool() && view->property("referenceShown").toBool());
			QTest::keyClick(window, Qt::Key_Escape);
			settle(100);
			CHECK(!view->property("referenceShown").toBool());
			// M turns it off again.
			QTest::keyClick(window, Qt::Key_M);
			settle(200);
			CHECK(!plotRoot->property("measuring").toBool() && shown(content, "plotLegend"));
			QTest::mouseMove(window, QPoint(4, 4));
			CHECK(view->setProperty("following", true));
			settle(150);
		}

		// Analysis: Ctrl+Right and Ctrl+Left step the cursor from change to
		// change of the states (device.Ready flips every five seconds); past
		// the last, the notice says so.
		{
			auto* plotRoot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			CHECK(view->setProperty("following", false));
			QMetaObject::invokeMethod(view, "hideCursor");
			settle(150);
			view->forceActiveFocus(Qt::TabFocusReason);
			QTest::keyClick(window, Qt::Key_Right, Qt::ControlModifier);
			settle(100);
			CHECK(view->property("cursorShown").toBool());
			const double first = view->property("cursorUtcMs").toDouble();
			QTest::keyClick(window, Qt::Key_Right, Qt::ControlModifier);
			settle(100);
			const double second = view->property("cursorUtcMs").toDouble();
			CHECK(second > first);
			QTest::keyClick(window, Qt::Key_Left, Qt::ControlModifier);
			settle(100);
			CHECK(std::abs(view->property("cursorUtcMs").toDouble() - first) < 1);
			// Focused on the state, past its last change: said in words.
			view->setProperty("focusedPath", QStringLiteral("device.Ready"));
			bool stepped = true;
			for (int i = 0; i < 40 && stepped; ++i)
				CHECK(QMetaObject::invokeMethod(view, "stepChange", Q_RETURN_ARG(bool, stepped), Q_ARG(int, 1)));
			settle(100);
			CHECK(!stepped && plotRoot->property("notice").toString().startsWith(QStringLiteral("No change of device.Ready after ")) &&
			      plotRoot->property("noticeKind").toString() == QStringLiteral("find"));
			// One that finds its change takes those words away.
			CHECK(QMetaObject::invokeMethod(view, "stepChange", Q_RETURN_ARG(bool, stepped), Q_ARG(int, -1)) && stepped &&
			      plotRoot->property("notice").toString().isEmpty());
			view->setProperty("focusedPath", QString());
			QMetaObject::invokeMethod(view, "hideCursor");
			CHECK(view->setProperty("following", true));
			settle(150);
		}

		// A drop passes text over and plots the rest; the notice counts what
		// was text and stays until its ×. Dropped alone, text has its own
		// sentence.
		{
			auto* plotRoot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			const QString ready = QStringLiteral("device.Ready"), name = QStringLiteral("device.Name"),
			              label = QStringLiteral("device.Label"), gainPath = QStringLiteral("device.Config.Gain");
			traces.setPaths(6, {{1, QStringLiteral("device.Voltage")}, {2, ready}, {gain, gainPath}, {10, QStringLiteral("device.Mode")},
			                    {11, name}, {12, label}},
			                {{ready, true}, {QStringLiteral("device.Mode"), true}});
			traces.append(frame(ux::WatchTraces::nowNs(), {{11, 0, ux::WatchValueBits{}}, {12, 0, ux::WatchValueBits{}}}));
			CHECK(!traces.refusal(name).isEmpty() && !traces.refusal(label).isEmpty() && traces.refusal(ready).isEmpty());
			const auto order = traces.plotted();
			const auto drop = [&](const QStringList& paths) {
				QVariant plottedAny;
				CHECK(QMetaObject::invokeMethod(plotRoot, "dropPaths", Q_RETURN_ARG(QVariant, plottedAny),
				                                Q_ARG(QVariant, QVariant(QVariantMap{{QStringLiteral("from"), QStringLiteral("watchlist")},
				                                                                     {QStringLiteral("paths"), paths}}))));
				return plottedAny.toBool();
			};
			traces.unplot(ready);
			traces.unplot(gainPath);
			CHECK(drop({ready, name, gainPath}) && traces.plotted() == order &&
			      plotRoot->property("notice").toString() == QStringLiteral("1 of 3 values is text and was not plotted.") &&
			      plotRoot->property("noticeKind").toString() == QStringLiteral("refusal"));
			// What was plotted is one step of the history.
			CHECK(history.undoText() == QStringLiteral("Plot 2 values"));
			traces.unplot(ready);
			traces.unplot(gainPath);
			CHECK(drop({ready, name, label, gainPath}) && traces.plotted() == order &&
			      plotRoot->property("notice").toString() == QStringLiteral("2 of 4 values are text and were not plotted."));
			CHECK(!drop({name}) && plotRoot->property("notice").toString() == traces.refusal(name));
			settle(100);
			click(window, shown(content, "plotNoticeClose"));
			settle();
			CHECK(plotRoot->property("notice").toString().isEmpty());
		}

		// The chip's × takes a value off the Plot; its readings stay.
		const auto removes = all(content, "plotChipRemove");
		CHECK(removes.size() == 3);
		QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
		                  removes[0]->mapToScene(QPointF(removes[0]->width() / 2, removes[0]->height() / 2)).toPoint());
		settle();
		CHECK(traces.plotted() == QStringList({QStringLiteral("device.Ready"), QStringLiteral("device.Config.Gain")}) &&
		      traces.count(QStringLiteral("device.Voltage")) == 67);
		// Plotted again, it keeps its colour; a colour another curve took
		// meanwhile is never shared.
		CHECK(traces.plot(QStringLiteral("device.Voltage")).isEmpty() && traces.colorIndex(QStringLiteral("device.Voltage")) == 0);
		traces.unplot(QStringLiteral("device.Config.Gain"));
		CHECK(traces.plot(QStringLiteral("device.Other")).isEmpty() && traces.colorIndex(QStringLiteral("device.Other")) == 2);
		CHECK(traces.plot(QStringLiteral("device.Config.Gain")).isEmpty() && traces.colorIndex(QStringLiteral("device.Config.Gain")) == 3);

		// Sixteen curves at most, the seventeenth refused in words.
		for (int i = 0; traces.plotted().size() < ux::WatchTraces::limit; ++i)
			CHECK(traces.plot(QStringLiteral("device.Extra%1").arg(i)).isEmpty());
		CHECK(traces.plot(QStringLiteral("device.More")) ==
		      QStringLiteral("The Plot holds 16 curves. Remove one to plot device.More."));
		settle();

		// A value that leaves the Watchlist breaks its line there; its
		// readings stay.
		traces.setPaths(2, {{2, QStringLiteral("device.Ready")}, {gain, QStringLiteral("device.Config.Gain")}});
		CHECK(traces.count(QStringLiteral("device.Voltage")) == 68 && !traces.latest(QStringLiteral("device.Voltage")).isValid());
		CHECK(!traces.watched(QStringLiteral("device.Voltage")) && traces.watched(QStringLiteral("device.Ready")) &&
		      !std::isnan(traces.lastReadUtcMs(QStringLiteral("device.Voltage"))));
		settle(600);
		{
			bool since = false;
			for (auto* chip : all(content, "plotChip")) {
				auto* name = named(chip, "plotChipName");
				auto* value = named(chip, "plotChipValue");
				if (name && value && name->property("path").toString() == QStringLiteral("device.Voltage"))
					since = value->property("text").toString().startsWith(QStringLiteral("not read since "));
			}
			CHECK(since);
			CHECK(view->property("drawnEnds").toInt() >= 1);
			// Sixteen chips: three rows of them, then they scroll, and the
			// graph keeps its room.
			auto* legendScroll = shown(content, "plotLegendScroll");
			const double legendCap = 3 * all(content, "plotChip").first()->height() + 2 * shown(content, "plotLegend")->property("spacing").toDouble();
			CHECK(legendScroll->height() <= legendCap + 0.5 && legendScroll->property("contentHeight").toDouble() > legendScroll->height() &&
			      view->height() > 150);
			shot(window, argc, argv, QStringLiteral("trace-plot-not-read-760"));
		}

		// The gestures slice: how the user moves, zooms and fits the graph,
		// with real mouse and wheel events through the window. A drag moves
		// the time and the values by its direction, the axes' labels each move
		// their own axis, the wheel zooms the time (Ctrl the values, Shift
		// moves), a right drag zooms to a box, a double-click or F fits all,
		// Esc and a lost grab end a gesture, and All is a starting view, never
		// a lock. Five minutes of a voltage (a spike at 4:30), a current and a
		// bool, two a second; each check starts from 1 min following, Auto and
		// no pins unless it says otherwise.
		{
			ux::WatchTraces rig;
			const QString volts = QStringLiteral("rig.Voltage"), ready = QStringLiteral("rig.Ready"), amps = QStringLiteral("rig.Current"),
			              extra = QStringLiteral("rig.Extra");
			rig.setPaths(1, {{1, volts}, {2, ready}, {3, amps}, {4, extra}}, {{ready, true}});
			const qint64 rigStart = ux::WatchTraces::nowNs() - 300'000'000'000;
			const auto rigFrame = [&](int i) {
				const float voltage = i == 540 ? 400.0f : 10.0f + 5.0f * float(std::sin(i / 20.0));
				rig.append(frame(rigStart + qint64(i) * 500'000'000,
				                 {{1, 0, bits(S::F32, 4, floatBits(voltage))}, {2, 0, bits(S::Boolean, 1, quint64((i / 20) % 2))},
				                  {3, 0, bits(S::F32, 4, floatBits(100.0f + float(i % 50)))}, {4, 0, bits(S::F32, 4, floatBits(-float(i % 7)))}}));
			};
			for (int i = 0; i < 600; ++i)
				rigFrame(i);
			CHECK(rig.plot(volts).isEmpty() && rig.plot(ready).isEmpty() && rig.plot(amps).isEmpty());
			engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &rig);
			settle(300);
			auto* graphMenu = window->findChild<QObject*>(QStringLiteral("plotGraphMenu"));
			CHECK(graphMenu && view->isVisible());
			const auto prop = [&](const char* name) { return view->property(name); };
			const auto plotRect = [&] { return view->property("plotArea").toRectF(); };
			const auto numbersRect = [&] { return view->property("valuesArea").toRectF(); };
			// A point of the graph over the numbers, by parts of its width and of
			// the numbers' height; of the value labels; of the time labels.
			const auto inGraph = [&](double across, double down) {
				const auto area = plotRect(), numbers = numbersRect();
				return view->mapToScene(QPointF(area.left() + area.width() * across, numbers.top() + numbers.height() * down)).toPoint();
			};
			const auto onValueLabels = [&](double down = 0.5) {
				const auto numbers = numbersRect();
				return view->mapToScene(QPointF(numbers.left() - 10, numbers.top() + numbers.height() * down)).toPoint();
			};
			const auto onTimeLabels = [&](double across = 0.3) {
				const auto area = plotRect();
				return view->mapToScene(QPointF(area.left() + area.width() * across, area.bottom() + 6)).toPoint();
			};
			const auto drag = [&](Qt::MouseButton button, QPoint from, std::initializer_list<QPoint> moves,
			                      Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
				QTest::mousePress(window, button, modifiers, from);
				QPoint to = from;
				for (const auto& move : moves) {
					to = from + move;
					QTest::mouseMove(window, to);
				}
				QTest::mouseRelease(window, button, modifiers, to);
				settle(120);
			};
			// A wheel through the window, so Qt Quick picks the item and the
			// chips on top are in its path.
			const auto wheel = [&](QPoint at, QPoint angle, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
				const QPointF scene(at);
				QWheelEvent event(scene, window->mapToGlobal(scene), QPoint(), angle, Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
				QCoreApplication::sendEvent(window, &event);
				settle(80);
			};
			const auto rightMs = [&] { return view->property("rightUtcMs").toDouble(); };
			const auto low = [&] { return view->property("valueLow").toDouble(); };
			const auto high = [&] { return view->property("valueHigh").toDouble(); };
			const auto utcOf = [&](qint64 ns) { return double(rig.anchor().utcMs) + double(ns - rig.anchor().monotonicNs) / 1e6; };
			const auto about = [](double value, double expected, double share) {
				return std::abs(value - expected) <= std::abs(expected) * share + 1e-6;
			};
			const auto evaluate = [](QObject* target, const char* source) {
				QQmlExpression code(qmlContext(target), target, QString::fromLatin1(source));
				return code.evaluate();
			};
			const auto fresh = [&] {
				QTest::mouseMove(window, QPoint(4, 4));
				view->setProperty("focusedPath", QString());
				QMetaObject::invokeMethod(view, "clearReference");
				QMetaObject::invokeMethod(view, "hideCursor");
				QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, 60));
				QMetaObject::invokeMethod(view, "autoValues");
				view->forceActiveFocus(Qt::TabFocusReason);
				settle(150);
			};

			// 1. Sideways with a wobble: the time only; Follow off at once.
			fresh();
			{
				const double before = rightMs(), width = plotRect().width();
				drag(Qt::LeftButton, inGraph(0.5, 0.5), {{20, 3}, {120, 3}});
				CHECK(!following() && prop("valueAuto").toBool() && about(before - rightMs(), 120 / width * 60'000, 0.02) &&
				      !prop("referenceShown").toBool() && shown(content, "plotBehind"));
			}
			// 2. Up or down: the values only, Manual at once; Follow stays and no
			// reference is pinned.
			fresh();
			{
				const double low0 = low(), high0 = high(), height = numbersRect().height();
				drag(Qt::LeftButton, inGraph(0.5, 0.5), {{2, 20}, {2, 70}});
				const double shift = (high0 - low0) * 70 / height;
				CHECK(following() && prop("preset").toInt() == 60 && !prop("valueAuto").toBool() && shown(content, "plotAuto") &&
				      about(low() - low0, shift, 0.02) && about(high() - high0, shift, 0.02) && !prop("referenceShown").toBool());
				CHECK(evaluate(shown(content, "plotAuto"), "Accessible.description").toString() ==
				      QStringLiteral("A, or a double-click on the value labels"));
			}
			// 3. Diagonal: both.
			fresh();
			drag(Qt::LeftButton, inGraph(0.5, 0.4), {{30, 30}, {80, 80}});
			CHECK(!following() && !prop("valueAuto").toBool());
			// 4. Sideways, then 24 px down: the values join from there.
			fresh();
			{
				const auto from = inGraph(0.5, 0.3);
				QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
				QTest::mouseMove(window, from + QPoint(30, 0));
				QTest::mouseMove(window, from + QPoint(60, 10));
				settle(120);
				CHECK(!following() && prop("valueAuto").toBool());
				const double low1 = low(), high1 = high(), height = numbersRect().height();
				QTest::mouseMove(window, from + QPoint(60, 40));
				settle(120);
				const double shift = (high1 - low1) * (40 - 24) / height;
				CHECK(!prop("valueAuto").toBool() && about(low() - low1, shift, 0.02) && about(high() - high1, shift, 0.02));
				QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(60, 40));
				settle(120);
			}
			// 5. Under 4 px either way is a click and pins; 4 px is a drag and
			// does not.
			fresh();
			{
				const auto at = inGraph(0.4, 0.5);
				QTest::mouseMove(window, at + QPoint(-6, 0));
				QTest::mouseMove(window, at);
				drag(Qt::LeftButton, at, {{3, 3}});
				CHECK(prop("referenceShown").toBool());
				const double pinned = prop("referenceUtcMs").toDouble();
				drag(Qt::LeftButton, inGraph(0.7, 0.5), {{4, 0}});
				CHECK(prop("referenceShown").toBool() && prop("referenceUtcMs").toDouble() == pinned);
				QMetaObject::invokeMethod(view, "clearReference");
			}
			// 6. A drag that begins in a bool's lane: no values to move, so an
			// upright start moves nothing until the time joins at 24 px.
			fresh();
			{
				const auto area = plotRect(), numbers = numbersRect();
				CHECK(area.bottom() - numbers.bottom() > 8);
				const auto from = view->mapToScene(QPointF(area.left() + area.width() * 0.5, (numbers.bottom() + area.bottom()) / 2)).toPoint();
				QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
				QTest::mouseMove(window, from + QPoint(5, 60));
				settle(120);
				CHECK(prop("valueAuto").toBool() && following());
				QTest::mouseMove(window, from + QPoint(40, 60));
				settle(120);
				CHECK(!following() && prop("valueAuto").toBool());
				QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(40, 60));
				settle(120);
			}
			// 7. The value labels: the values, Follow kept.
			fresh();
			drag(Qt::LeftButton, onValueLabels(), {{0, 30}, {0, 60}});
			CHECK(!prop("valueAuto").toBool() && following());
			// 8. The time labels: the time, never the values.
			fresh();
			drag(Qt::LeftButton, onTimeLabels(), {{50, 20}, {100, 40}});
			CHECK(!following() && prop("valueAuto").toBool());
			// 9. The middle button: both, no lock; a middle click does nothing.
			fresh();
			drag(Qt::MiddleButton, inGraph(0.5, 0.4), {{50, 20}, {100, 40}});
			CHECK(!following() && !prop("valueAuto").toBool());
			fresh();
			QTest::mouseClick(window, Qt::MiddleButton, Qt::NoModifier, inGraph(0.5, 0.4));
			settle(200);
			CHECK(!graphMenu->property("visible").toBool() && !prop("referenceShown").toBool() && following());
			// 10. Esc mid-drag: the view as it was at the press, not a step back,
			// and the rest of the press does nothing.
			fresh();
			{
				while (prop("canGoBack").toBool())
					QMetaObject::invokeMethod(view, "goBack");
				view->setProperty("showAll", false);
				view->setProperty("spanSeconds", 60.0);
				view->setProperty("following", true);
				// Focus and unfocus: Auto again with no step taken.
				view->setProperty("focusedPath", volts);
				view->setProperty("focusedPath", QString());
				settle(150);
				CHECK(!prop("canGoBack").toBool() && following() && prop("valueAuto").toBool());
				const double before = rightMs();
				const auto from = inGraph(0.5, 0.5);
				QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
				QTest::mouseMove(window, from + QPoint(60, 0));
				QTest::mouseMove(window, from + QPoint(120, 0));
				settle(100);
				CHECK(!following() && rightMs() < before && prop("canGoBack").toBool() && window->cursor().shape() == Qt::ClosedHandCursor);
				QTest::keyClick(window, Qt::Key_Escape);
				settle(100);
				CHECK(following() && rightMs() == before && !prop("canGoBack").toBool() && !named(content, "plotBehind"));
				QTest::mouseMove(window, from + QPoint(200, 0));
				QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(200, 0));
				settle(100);
				CHECK(following() && rightMs() == before && !prop("canGoBack").toBool() && !prop("referenceShown").toBool());
				// Esc during a box: the box goes, nothing is zoomed.
				QTest::mousePress(window, Qt::LeftButton, Qt::ControlModifier, from);
				QTest::mouseMove(window, from + QPoint(40, 30));
				QTest::mouseMove(window, from + QPoint(80, 60));
				settle(100);
				CHECK(prop("boxShown").toBool());
				QTest::keyClick(window, Qt::Key_Escape);
				settle(100);
				CHECK(!prop("boxShown").toBool());
				QTest::mouseRelease(window, Qt::LeftButton, Qt::ControlModifier, from + QPoint(80, 60));
				settle(100);
				CHECK(span() == 60 && following() && prop("valueAuto").toBool() && !prop("canGoBack").toBool());
			}
			// 11. The grab lost mid-box (a popup, Alt+Tab): the box dropped,
			// nothing zoomed.
			fresh();
			{
				const auto from = inGraph(0.3, 0.3);
				QTest::mousePress(window, Qt::LeftButton, Qt::ControlModifier, from);
				QTest::mouseMove(window, from + QPoint(40, 30));
				QTest::mouseMove(window, from + QPoint(80, 60));
				settle(100);
				CHECK(prop("boxShown").toBool() && prop("boxCaption").toString().contains(QStringLiteral(" s × ")));
				view->ungrabMouse();
				settle(100);
				CHECK(!prop("boxShown").toBool() && span() == 60);
				QTest::mouseRelease(window, Qt::LeftButton, Qt::ControlModifier, from + QPoint(80, 60));
				settle(100);
				CHECK(!prop("boxShown").toBool() && span() == 60 && following());
			}
			// A second button during a drag is ignored until every button is up;
			// the wheel is ignored while a button is held.
			fresh();
			{
				const double before = rightMs(), width = plotRect().width();
				const auto from = inGraph(0.5, 0.5);
				QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
				QTest::mouseMove(window, from + QPoint(50, 0));
				QTest::mousePress(window, Qt::RightButton, Qt::NoModifier, from + QPoint(50, 0));
				QTest::mouseMove(window, from + QPoint(100, 0));
				wheel(from + QPoint(100, 0), {0, 120});
				QTest::mouseRelease(window, Qt::RightButton, Qt::NoModifier, from + QPoint(100, 0));
				QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(100, 0));
				settle(200);
				CHECK(span() == 60 && !graphMenu->property("visible").toBool() && !prop("boxShown").toBool() &&
				      about(before - rightMs(), 100 / width * 60'000, 0.02));
			}

			// 12. All is a starting view, never a lock (the owner's word): a
			// sideways drag moves the time at once, by the time dragged, and
			// leaves All for the span of everything kept; the picture runs past
			// either end until one reading is left in view.
			fresh();
			{
				QTest::keyClick(window, Qt::Key_4);
				settle(150);
				const double newest = utcOf(rig.newestNs()), oldest = utcOf(rigStart), allMs = newest - oldest, width = plotRect().width();
				CHECK(prop("showAll").toBool() && following() && std::abs(rightMs() - newest) < 1);
				drag(Qt::LeftButton, inGraph(0.5, 0.5), {{100, 0}, {200, 0}});
				CHECK(rightMs() < newest && prop("preset").toInt() != 0 && !prop("showAll").toBool() && !following() &&
				      about(newest - rightMs(), 200 / width * allMs, 0.02) && about(span() * 1000, allMs, 0.001));
				// Far past the window either way (the grab follows the pointer).
				pastTheWindow = true;
				drag(Qt::LeftButton, inGraph(0.5, 0.5), {{100, 0}, {5000, 0}});
				CHECK(std::abs(rightMs() - oldest) < 1);
				drag(Qt::LeftButton, inGraph(0.5, 0.5), {{-100, 0}, {-5000, 0}});
				pastTheWindow = false;
				CHECK(std::abs(rightMs() - (newest + span() * 1000)) < 1 &&
				      shown(content, "plotBehind")->property("text").toString() == QStringLiteral("Follow (End)"));
			}
			// The wheel at All narrows the span about the pointer.
			fresh();
			{
				QTest::keyClick(window, Qt::Key_4);
				settle(150);
				const double allMs = utcOf(rig.newestNs()) - utcOf(rigStart);
				const auto area = plotRect();
				const auto at = inGraph(0.25, 0.5);
				const double part = (view->mapFromScene(QPointF(at)).x() - area.left()) / area.width();
				const double timeAt = rightMs() - allMs + allMs * part;
				wheel(at, {0, 120});
				const double narrowed = span() * 1000;
				CHECK(!prop("showAll").toBool() && prop("preset").toInt() == -1 && about(narrowed, allMs * 0.8, 0.001) &&
				      std::abs(rightMs() - narrowed + narrowed * part - timeAt) <= allMs / area.width());
			}
			// A drag on the time axis at All: along it the time moves and All gives
			// way to the span of everything kept; across it, up, the time is
			// stretched (half the span for a hundred pixels); down at All, nothing.
			fresh();
			{
				QTest::keyClick(window, Qt::Key_4);
				settle(150);
				const double newest = rightMs(), allMs = utcOf(rig.newestNs()) - utcOf(rigStart);
				drag(Qt::LeftButton, onTimeLabels(0.4), {{60, 0}, {150, 0}});
				CHECK(!prop("showAll").toBool() && prop("preset").toInt() == -1 && rightMs() < newest - 1 && about(span() * 1000, allMs, 0.001) &&
				      !following());
				QTest::keyClick(window, Qt::Key_4);
				settle(150);
				drag(Qt::LeftButton, onTimeLabels(0.4), {{0, -20}, {0, -100}});
				CHECK(!prop("showAll").toBool() && about(span() * 1000, allMs / 2, 0.01) && !following());
				QTest::keyClick(window, Qt::Key_4);
				settle(150);
				drag(Qt::LeftButton, onTimeLabels(0.4), {{0, 10}, {0, 40}});
				CHECK(prop("showAll").toBool() && following());
			}
			// 13. A span longer than what is kept moves too: 20 s kept, 1 min shown.
			{
				ux::WatchTraces brief;
				brief.setPaths(1, {{1, volts}});
				const qint64 briefStart = ux::WatchTraces::nowNs() - 20'000'000'000;
				for (int i = 0; i <= 40; ++i)
					brief.append(frame(briefStart + qint64(i) * 500'000'000, {{1, 0, bits(S::F32, 4, floatBits(float(i % 5)))}}));
				CHECK(brief.plot(volts).isEmpty());
				engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &brief);
				settle(300);
				fresh();
				const double before = rightMs();
				drag(Qt::LeftButton, inGraph(0.5, 0.5), {{50, 0}, {100, 0}});
				CHECK(rightMs() < before - 1000 && !following() && span() == 60);
				// One reading kept: at All everything clamps, and dragged either
				// way the reading stays in view.
				ux::WatchTraces single;
				single.setPaths(1, {{1, volts}});
				const qint64 only = ux::WatchTraces::nowNs() - 5'000'000'000;
				single.append(frame(only, {{1, 0, bits(S::F32, 4, floatBits(2.0f))}}));
				CHECK(single.plot(volts).isEmpty());
				engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &single);
				settle(300);
				QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, 0));
				settle(150);
				const double reading = double(single.anchor().utcMs) + double(only - single.anchor().monotonicNs) / 1e6;
				// A second of span: three hundred pixels either way more than
				// reach both ends.
				bool clampedLeft = false, clampedRight = false;
				for (const int dx : {200, 300, 300, -300, -300, -300}) {
					drag(Qt::LeftButton, inGraph(0.5, 0.5), {{dx / 4, 0}, {dx, 0}});
					const double right = rightMs(), left = right - span() * 1000;
					CHECK(!following() && left <= reading + 1 && right >= reading - 1);
					clampedLeft = clampedLeft || std::abs(right - reading) < 1;
					clampedRight = clampedRight || std::abs(left - reading) < 1;
				}
				CHECK(clampedLeft && clampedRight);
				engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &rig);
				settle(300);
			}
			// 14. Zooming out at All changes nothing and leaves Follow on: the
			// wheel and the header's minus alike.
			fresh();
			QTest::keyClick(window, Qt::Key_4);
			settle(150);
			wheel(inGraph(0.5, 0.5), {0, -120});
			CHECK(following() && prop("showAll").toBool());
			click(window, shown(content, "plotZoomOut"));
			settle(150);
			CHECK(following() && prop("showAll").toBool());

			// 15. The wheel zooms the time about the pointer.
			fresh();
			{
				const auto area = plotRect();
				const auto at = inGraph(0.25, 0.5);
				const double part = (view->mapFromScene(QPointF(at)).x() - area.left()) / area.width();
				const double timeAt = rightMs() - 60'000 + 60'000 * part;
				wheel(at, {0, 120});
				CHECK(std::abs(span() - 48) < 1e-6 && !following() &&
				      std::abs(rightMs() - 48'000 + 48'000 * part - timeAt) <= 48'000 / area.width());
			}
			// 16. Shift and the wheel, a sideways wheel, Alt and a sideways wheel:
			// the time moves a tenth a notch, wheel down later.
			for (const auto& [angle, modifiers] : std::initializer_list<std::pair<QPoint, Qt::KeyboardModifiers>>{
			         {QPoint(0, -120), Qt::ShiftModifier}, {QPoint(-120, 0), Qt::NoModifier}, {QPoint(-120, 0), Qt::AltModifier}}) {
				fresh();
				const double before = rightMs();
				wheel(inGraph(0.5, 0.5), angle, modifiers);
				CHECK(span() == 60 && about(rightMs() - before, 6'000, 0.001) && !following());
			}
			// 17. Ctrl and the wheel: the values about the pointer, Follow kept.
			fresh();
			{
				const auto numbers = numbersRect();
				const auto at = inGraph(0.5, 0.3);
				const double part = (view->mapFromScene(QPointF(at)).y() - numbers.top()) / numbers.height();
				const double valueAt = high() - (high() - low()) * part;
				wheel(at, {0, 120}, Qt::ControlModifier);
				CHECK(span() == 60 && following() && !prop("valueAuto").toBool() &&
				      std::abs(high() - (high() - low()) * part - valueAt) <= (high() - low()) / numbers.height());
			}
			// 18. Ctrl, Shift and the wheel: the values move a tenth, wheel down lower.
			fresh();
			{
				const double low0 = low(), high0 = high(), tenth = (high0 - low0) * 0.1;
				wheel(inGraph(0.5, 0.5), {0, -120}, Qt::ControlModifier | Qt::ShiftModifier);
				CHECK(following() && !prop("valueAuto").toBool() && about(low0 - low(), tenth, 0.001) && about(high0 - high(), tenth, 0.001));
			}
			// 19. Over the value labels the wheel zooms the values, Shift moves them.
			fresh();
			{
				const double range0 = high() - low();
				wheel(onValueLabels(), {0, 120});
				CHECK(!prop("valueAuto").toBool() && about(high() - low(), range0 * 0.8, 0.001) && span() == 60 && following());
				const double low1 = low(), range1 = high() - low();
				wheel(onValueLabels(), {0, -120}, Qt::ShiftModifier);
				CHECK(about(low1 - low(), range1 * 0.1, 0.001) && about(high() - low(), range1, 0.001) && span() == 60);
			}
			// 20. Over the time labels the wheel zooms the time; Ctrl changes nothing there.
			fresh();
			wheel(onTimeLabels(), {0, 120});
			CHECK(std::abs(span() - 48) < 1e-6 && prop("valueAuto").toBool());
			fresh();
			wheel(onTimeLabels(), {0, 120}, Qt::ControlModifier);
			CHECK(std::abs(span() - 48) < 1e-6 && prop("valueAuto").toBool());
			// 21. A touchpad's run of fractional notches: one zoom, one step back.
			fresh();
			QTest::qWait(700);
			for (int i = 0; i < 4; ++i)
				wheel(inGraph(0.5, 0.5), {0, 30});
			CHECK(std::abs(span() - 48) < 1e-6);
			QTest::keyClick(window, Qt::Key_Backspace);
			settle(150);
			CHECK(span() == 60 && following());
			// 22. A native pinch: the values about the fingers, as Ctrl and the wheel.
			fresh();
			{
				const QPointF at(inGraph(0.5, 0.5));
				QNativeGestureEvent pinch(Qt::ZoomNativeGesture, QPointingDevice::primaryPointingDevice(), 2, at, at, window->mapToGlobal(at), 0.25,
				                          QPointF());
				QCoreApplication::sendEvent(window, &pinch);
				settle(100);
				const bool delivered = !prop("valueAuto").toBool();
				if (!delivered) {
					// This platform's window passes no pinch on: to the view, as
					// Qt Quick would.
					QNativeGestureEvent direct(Qt::ZoomNativeGesture, QPointingDevice::primaryPointingDevice(), 2, view->mapFromScene(at), at,
					                           window->mapToGlobal(at), 0.25, QPointF());
					QCoreApplication::sendEvent(view, &direct);
					settle(100);
				}
				std::fprintf(stderr, "Native pinch through the window: %s\n", delivered ? "delivered" : "not delivered, sent to the view");
				CHECK(!prop("valueAuto").toBool() && span() == 60 && following());
			}

			// 23. A right click opens the graph's menu at the pointer; a right
			// drag zooms to a box, as Ctrl and a drag do, and opens no menu.
			fresh();
			{
				QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, inGraph(0.5, 0.5));
				settle(300);
				CHECK(graphMenu->property("visible").toBool() &&
				      shown(content, "plotMenuFitAll")->property("text").toString() == QStringLiteral("Fit all\tF"));
				QMetaObject::invokeMethod(graphMenu, "close");
				settle(200);
				const auto from = inGraph(0.3, 0.3), to = inGraph(0.6, 0.7);
				const double boxed = double(to.x() - from.x()) / plotRect().width() * 60;
				drag(Qt::RightButton, from, {(to - from) / 2, to - from});
				CHECK(about(span(), boxed, 0.02) && !prop("valueAuto").toBool() && !following() && !graphMenu->property("visible").toBool());
			}
			// 24. A box narrower than 8 px: only the values, and Follow stays.
			fresh();
			{
				const auto from = inGraph(0.5, 0.15);
				QTest::mousePress(window, Qt::RightButton, Qt::NoModifier, from);
				QTest::mouseMove(window, from + QPoint(2, 40));
				QTest::mouseMove(window, from + QPoint(3, 80));
				settle(100);
				CHECK(prop("boxShown").toBool() && prop("boxCaption").toString().endsWith(QStringLiteral(" tall")) &&
				      window->cursor().shape() == Qt::CrossCursor);
				QTest::mouseRelease(window, Qt::RightButton, Qt::NoModifier, from + QPoint(3, 80));
				settle(150);
				CHECK(span() == 60 && following() && !prop("valueAuto").toBool() && !graphMenu->property("visible").toBool());
			}
			// 26. A double-click fits all and keeps the pins: its own first click
			// (which moved the reference) is undone.
			const auto voltsChip = [&] {
				for (auto* name : all(content, "plotChipName"))
					if (name->property("path").toString() == volts)
						return name;
				throw std::runtime_error("no chip for rig.Voltage");
			};
			const auto pinZoomFocus = [&] {
				fresh();
				const auto pin = inGraph(0.3, 0.5);
				QTest::mouseMove(window, pin + QPoint(-6, 0));
				QTest::mouseMove(window, pin);
				QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pin);
				settle(120);
				wheel(inGraph(0.5, 0.5), {0, 120});
				click(window, voltsChip());
				settle(120);
				wheel(inGraph(0.5, 0.5), {0, 120}, Qt::ControlModifier);
				CHECK(prop("referenceShown").toBool() && !following() && std::abs(span() - 48) < 1e-6 && !prop("valueAuto").toBool() &&
				      prop("focusedPath").toString() == volts);
				return prop("referenceUtcMs").toDouble();
			};
			{
				const double reference = pinZoomFocus();
				const auto at = inGraph(0.6, 0.5);
				QTest::mouseMove(window, at);
				QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, at);
				settle(150);
				CHECK(prop("referenceShown").toBool() && prop("referenceUtcMs").toDouble() == reference && prop("showAll").toBool() &&
				      following() && prop("valueAuto").toBool() && prop("focusedPath").toString().isEmpty());
			}
			// 27. F does the same; Backspace brings back the view before it,
			// the focus too.
			{
				const double reference = pinZoomFocus();
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_F);
				settle(150);
				CHECK(prop("referenceShown").toBool() && prop("referenceUtcMs").toDouble() == reference && prop("showAll").toBool() &&
				      following() && prop("valueAuto").toBool() && prop("focusedPath").toString().isEmpty());
				QTest::keyClick(window, Qt::Key_Backspace);
				settle(150);
				CHECK(!prop("showAll").toBool() && std::abs(span() - 48) < 1e-6 && !following() && !prop("valueAuto").toBool() &&
				      prop("focusedPath").toString() == volts && prop("referenceUtcMs").toDouble() == reference);
				QMetaObject::invokeMethod(view, "clearReference");
			}
			// 28. A double-click on the value labels fits only the values.
			fresh();
			wheel(inGraph(0.5, 0.5), {0, 120}, Qt::ControlModifier);
			CHECK(!prop("valueAuto").toBool());
			QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, onValueLabels());
			settle(150);
			CHECK(prop("valueAuto").toBool() && span() == 60 && following());
			// 29. A double-click on the time labels: the time to All, following;
			// Manual values kept.
			fresh();
			wheel(inGraph(0.5, 0.5), {0, 120}, Qt::ControlModifier);
			wheel(inGraph(0.5, 0.5), {0, 120});
			CHECK(!following() && std::abs(span() - 48) < 1e-6 && !prop("valueAuto").toBool());
			QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, onTimeLabels());
			settle(150);
			CHECK(prop("showAll").toBool() && following() && !prop("valueAuto").toBool() && !prop("referenceShown").toBool());

			// 30. After a zoom no segment is lit; End follows at the span in
			// view; a preset sets its span and follows, Manual values kept.
			fresh();
			{
				wheel(inGraph(0.5, 0.5), {0, 120}, Qt::ControlModifier);
				wheel(inGraph(0.5, 0.5), {0, 120});
				bool lit = false;
				for (const char* name : {"plotPreset_10", "plotPreset_60", "plotPreset_600", "plotPreset_0"})
					lit = lit || shown(content, name)->property("checked").toBool();
				CHECK(!lit && std::abs(span() - 48) < 1e-6 && !following());
				QTest::keyClick(window, Qt::Key_End);
				settle(150);
				CHECK(following() && std::abs(span() - 48) < 1e-6);
				click(window, shown(content, "plotPreset_60"));
				settle(150);
				CHECK(span() == 60 && following() && !prop("valueAuto").toBool());
			}
			// 31. After a pan the span's segment stays lit; clicked again, it follows.
			fresh();
			drag(Qt::LeftButton, inGraph(0.5, 0.5), {{50, 0}, {100, 0}});
			CHECK(!following() && shown(content, "plotPreset_60")->property("checked").toBool());
			click(window, shown(content, "plotPreset_60"));
			settle(150);
			CHECK(following() && span() == 60);
			// 32. Nothing but the user moves the view: held after a pan, new
			// readings and another curve leave the span, the edge, Follow and
			// Manual values as they were.
			fresh();
			{
				wheel(inGraph(0.5, 0.5), {0, 120}, Qt::ControlModifier);
				drag(Qt::LeftButton, inGraph(0.5, 0.5), {{50, 0}, {100, 0}});
				const double right = rightMs(), held = span(), low0 = low(), high0 = high();
				CHECK(!following() && !prop("valueAuto").toBool());
				for (int i = 600; i < 650; ++i)
					rigFrame(i);
				CHECK(rig.plot(extra).isEmpty());
				settle(300);
				CHECK(rightMs() == right && span() == held && !following() && !prop("valueAuto").toBool() && low() == low0 && high() == high0);
				rig.unplot(extra);
				settle(150);
			}
			// 33. Auto never narrows while a button is held: the time dragged so
			// the spike leaves the view, the values stand until the release.
			fresh();
			{
				CHECK(high() >= 400);
				const double range0 = high() - low(), width = plotRect().width();
				const auto from = inGraph(0.95, 0.5);
				QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
				QTest::mouseMove(window, from + QPoint(-20, 0));
				QTest::mouseMove(window, from + QPoint(-int(width * 0.9), 0));
				settle(250);
				CHECK(!following() && high() - low() >= range0 - 1e-9);
				QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(-int(width * 0.9), 0));
				settle(250);
				CHECK(high() - low() < range0 * 0.8);
			}
			// 34. While a button is held the value-label column keeps its width:
			// the labels gain a digit, the plot does not slide; it refits on the
			// release.
			fresh();
			{
				rig.unplot(volts);
				CHECK(rig.setAppearance(amps, QString(), 1, 9'999'840));
				settle(300);
				fresh();
				const auto longest = [&] {
					qsizetype most = 0;
					for (const auto& label : prop("valueLabels").toStringList())
						most = std::max(most, label.size());
					return most;
				};
				CHECK(longest() <= 7);
				const double left = plotRect().left();
				const int down = int(numbersRect().height());
				const auto from = inGraph(0.5, 0.3);
				QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
				QTest::mouseMove(window, from + QPoint(2, 20));
				QTest::mouseMove(window, from + QPoint(2, down));
				settle(250);
				CHECK(longest() >= 8 && plotRect().left() == left && following());
				QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(2, down));
				settle(250);
				CHECK(plotRect().left() > left);
				CHECK(rig.setAppearance(amps, QString(), 1, 0) && rig.plot(volts).isEmpty());
				settle(300);
			}
			// 35-36. Stacked: each lane is Auto or Manual on its own, with its own
			// Auto chip after its name; A fits every lane. A drag up or down in a
			// lane moves that lane alone, Follow kept.
			fresh();
			{
				QTest::keyClick(window, Qt::Key_L);
				settle(300);
				const auto lane = [&](int i) { return view->property("numberLanes").toList().value(i).toMap(); };
				const auto chipOf = [&](int i) { return (QStringLiteral("plotLaneAuto_") + lane(i).value(QStringLiteral("path")).toString()).toUtf8(); };
				const auto laneCentre = [&](int i) {
					const auto rect = lane(i).value(QStringLiteral("valueRect")).toRectF();
					return view->mapToScene(rect.center()).toPoint();
				};
				CHECK(rig.stacked() && prop("numberLanes").toList().size() == 2 && !named(content, chipOf(0).constData()) &&
				      !named(content, chipOf(1).constData()));
				wheel(laneCentre(1), {0, 120}, Qt::ControlModifier);
				CHECK(named(content, chipOf(1).constData()) && !named(content, chipOf(0).constData()) && !named(content, "plotAuto") &&
				      !prop("valueAuto").toBool() && lane(1).value(QStringLiteral("manual")).toBool());
				auto* laneChip = shown(content, chipOf(1).constData());
				CHECK(laneChip->property("text").toString() == QStringLiteral("Auto") &&
				      evaluate(laneChip, "Accessible.name").toString() ==
				          QStringLiteral("Fit the values of %1 again").arg(lane(1).value(QStringLiteral("path")).toString()) &&
				      evaluate(laneChip, "ToolTip.text").toString() == QStringLiteral("Fit this lane's values again. A fits every lane.") &&
				      laneChip->mapToItem(view, QPointF(0, 0)).x() >= lane(1).value(QStringLiteral("nameRect")).toRectF().right());
				click(window, laneChip);
				settle(150);
				CHECK(!lane(1).value(QStringLiteral("manual")).toBool() && prop("valueAuto").toBool() && !named(content, chipOf(1).constData()));
				wheel(laneCentre(0), {0, 120}, Qt::ControlModifier);
				wheel(laneCentre(1), {0, 120}, Qt::ControlModifier);
				CHECK(named(content, chipOf(0).constData()) && named(content, chipOf(1).constData()));
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_A);
				settle(150);
				CHECK(prop("valueAuto").toBool() && !named(content, chipOf(0).constData()) && !named(content, chipOf(1).constData()));
				// 36.
				const double firstLow = lane(0).value(QStringLiteral("low")).toDouble();
				const auto second = lane(1);
				drag(Qt::LeftButton, laneCentre(0), {{2, 20}, {2, 50}});
				CHECK(lane(0).value(QStringLiteral("low")).toDouble() > firstLow && lane(0).value(QStringLiteral("manual")).toBool() &&
				      lane(1).value(QStringLiteral("low")) == second.value(QStringLiteral("low")) &&
				      lane(1).value(QStringLiteral("high")) == second.value(QStringLiteral("high")) && following());
				// 37, on a lane's name: the pointing hand.
				const auto name = view->mapToScene(lane(1).value(QStringLiteral("nameRect")).toRectF().center()).toPoint();
				QTest::mouseMove(window, name + QPoint(-2, 0));
				QTest::mouseMove(window, name);
				settle(100);
				CHECK(window->cursor().shape() == Qt::PointingHandCursor && prop("hoverRegion").toString() == QStringLiteral("laneName"));
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_L);
				settle(300);
				CHECK(!rig.stacked() && prop("numberLanes").toList().isEmpty());
			}
			// 37. Each part's shape: a cross on the graph, ↕ on the value labels,
			// ↔ on the time labels, a closed hand while the picture is dragged,
			// the axis' own shape while an axis is dragged, and the part's shape
			// again on the release.
			fresh();
			{
				const auto hover = [&](QPoint at) {
					QTest::mouseMove(window, at + QPoint(-3, 0));
					QTest::mouseMove(window, at);
					settle(100);
					return window->cursor().shape();
				};
				CHECK(hover(inGraph(0.5, 0.5)) == Qt::CrossCursor && prop("hoverRegion").toString() == QStringLiteral("graph"));
				CHECK(hover(onValueLabels()) == Qt::SizeVerCursor && prop("hoverRegion").toString() == QStringLiteral("values"));
				CHECK(hover(onTimeLabels()) == Qt::SizeHorCursor && prop("hoverRegion").toString() == QStringLiteral("time"));
				const auto from = inGraph(0.5, 0.5);
				hover(from);
				QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
				QTest::mouseMove(window, from + QPoint(30, 0));
				QTest::mouseMove(window, from + QPoint(60, 0));
				settle(100);
				CHECK(window->cursor().shape() == Qt::ClosedHandCursor && prop("hoverRegion").toString().isEmpty());
				QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(60, 0));
				settle(100);
				CHECK(window->cursor().shape() == Qt::CrossCursor);
				const auto labels = onValueLabels();
				hover(labels);
				QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, labels);
				QTest::mouseMove(window, labels + QPoint(0, 30));
				settle(100);
				CHECK(window->cursor().shape() == Qt::SizeVerCursor);
				QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, labels + QPoint(0, 30));
				settle(100);
				CHECK(window->cursor().shape() == Qt::SizeVerCursor);
			}
			// 38. Each axis says on hover what it does.
			fresh();
			{
				const auto tipFor = [&](QPoint at, const QString& words) {
					QTest::mouseMove(window, at + QPoint(0, -3));
					QTest::mouseMove(window, at);
					settle(900);
					auto* tip = withText(content, words);
					return tip && tip->property("text").toString() == words;
				};
				CHECK(tipFor(onValueLabels(), QStringLiteral("Drag to move the values, wheel to zoom them, double-click to fit them (A).")));
				CHECK(tipFor(onTimeLabels(),
				             QStringLiteral("Drag to move the time, wheel to zoom it, double-click to show everything kept (4).")));
				QTest::mouseMove(window, QPoint(4, 4));
				settle(100);
			}
			// 39. The words: the graph's description, Follow's, the graph's menu
			// in its order, and the hint on the empty Plot.
			fresh();
			{
				CHECK(evaluate(view, "Accessible.description").toString() ==
				      QStringLiteral("Drag moves the picture; the wheel zooms the time, Control and the wheel the values; Shift and the wheel move "
				                     "the time; a right-drag or Control and a drag zoom to a box; a double-click or F fits everything. Arrows pan, "
				                     "plus and minus zoom, Shift+arrows step the cursor, Enter pins a reference, Home goes to the oldest reading, "
				                     "End follows, 1 to 4 choose the span; Up and Down move the values, Control with them zooms the values, A fits "
				                     "them again, Shift+A with their limits; L stacks the numbers in lanes of their own."));
				auto* followBox = shown(content, "plotFollow");
				CHECK(evaluate(followBox, "ToolTip.text").toString() ==
				          QStringLiteral("Keep the newest readings in view. Moving or zooming the time stops it; End brings it back.") &&
				      evaluate(followBox, "Accessible.description").toString() ==
				          QStringLiteral("Keep the newest readings in view (End). Moving or zooming the time stops following; reading goes on."));
				QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, inGraph(0.5, 0.5));
				settle(300);
				const auto item = [&](const char* name) { return shown(content, name); };
				const auto y = [&](const char* name) { return item(name)->mapToScene(QPointF(0, 0)).y(); };
				CHECK(item("plotMenuFollow")->property("text").toString() == QStringLiteral("Follow\tEnd") &&
				      item("plotMenuFitAll")->property("text").toString() == QStringLiteral("Fit all\tF") &&
				      item("plotMenuFitValues")->property("text").toString() == QStringLiteral("Fit values\tA") &&
				      item("plotMenuBack")->property("text").toString() == QStringLiteral("Go back\tBackspace") &&
				      y("plotMenuFollow") < y("plotMenuFitAll") && y("plotMenuFitAll") < y("plotMenuFitValues") &&
				      y("plotMenuFitValues") < y("plotMenuBack"));
				// Fit values is there while any values are by hand.
				CHECK(!item("plotMenuFitValues")->property("enabled").toBool());
				QMetaObject::invokeMethod(graphMenu, "close");
				settle(200);
				wheel(inGraph(0.5, 0.5), {0, 120}, Qt::ControlModifier);
				QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, inGraph(0.5, 0.5));
				settle(300);
				CHECK(item("plotMenuFitValues")->property("enabled").toBool());
				QMetaObject::invokeMethod(item("plotMenuFitAll"), "triggered");
				QMetaObject::invokeMethod(graphMenu, "close");
				settle(200);
				CHECK(prop("showAll").toBool() && following() && prop("valueAuto").toBool());
				// The empty Plot names the three gestures.
				const auto order = rig.plotted();
				rig.unplotMany(order);
				settle(300);
				CHECK(shown(content, "plotGestureHint")->property("text").toString() ==
				      QStringLiteral("On the graph: drag to move, wheel to zoom, double-click to fit all."));
				for (const auto& path : order)
					CHECK(rig.plot(path).isEmpty());
				settle(300);
			}
			// Back to the fixture the rest of the checks use, following at 1 min.
			fresh();
			engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &traces);
			settle(300);
			QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, 60));
			settle(150);
		}

		// "Clear readings" (the old Trend's Clear): the curves shown lose their
		// readings, stay plotted, and the next reading draws again.
		{
			const QStringList wanted{QStringLiteral("device.Voltage"), QStringLiteral("device.Ready")};
			traces.setPaths(9, {{1, wanted[0]}, {2, wanted[1]}}, {{wanted[1], true}});
			for (const auto& path : wanted)
				if (!traces.isPlotted(path))
					CHECK(traces.plot(path).isEmpty());
			settle(200);
			const auto order = traces.plotted();
			const auto readingsLeft = [&] {
				int left = 0;
				for (const auto& path : order)
					left += traces.count(path);
				return left;
			};
			const auto openMenu = [&] {
				const auto graph = view->property("plotArea").toRectF(), numbers = view->property("valuesArea").toRectF();
				const auto at = view->mapToScene(QPointF(graph.left() + graph.width() * 0.4, numbers.center().y())).toPoint();
				QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, at);
				settle(300);
			};
			const auto closeMenu = [&] {
				if (auto* menu = window->findChild<QObject*>(QStringLiteral("plotGraphMenu")))
					QMetaObject::invokeMethod(menu, "close");
				settle(200);
			};
			CHECK(order.size() >= 2 && readingsLeft() > 0);
			openMenu();
			auto* clearItem = shown(content, "plotMenuClearReadings");
			CHECK(clearItem->property("enabled").toBool());
			QMetaObject::invokeMethod(clearItem, "triggered");
			closeMenu();
			CHECK(readingsLeft() == 0 && traces.plotted() == order && !named(content, "plotEmpty"));
			CHECK(view->property("drawnPoints").toInt() == 0);
			// Nothing left to clear: the item is there and disabled.
			{
				auto* again = window->findChild<QObject*>(QStringLiteral("plotMenuClearReadings"));
				CHECK(again && !again->property("enabled").toBool());
			}
			traces.append(frame(ux::WatchTraces::nowNs(), {{1, 0, bits(S::F32, 4, floatBits(7.0f))}, {2, 0, bits(S::Boolean, 1, 1)}}));
			settle(300);
			CHECK(readingsLeft() == 2 && view->property("drawnPoints").toInt() > 0 && traces.plotted() == order);
			shot(window, argc, argv, QStringLiteral("trace-plot-cleared-760"));
		}

		// TR-2. A recording shown with the same view: two hours of one run,
		// set by the host - past the live ten minutes and 65,536 readings -
		// with a time of day from its anchor, drawn per pixel, its chip never
		// "not read since".
		{
			ux::WatchTraces recorded;
			const qint64 start = 1'000'000'000'000;
			recorded.setAnchor({start, 1'763'200'000'000});
			std::vector<ux::TraceReading> readings;
			for (int i = 0; i < 72'000; ++i)
				readings.push_back({start + qint64(i) * 100'000'000, std::sin(i / 600.0) * 10});
			readings[36'000].value = std::numeric_limits<double>::quiet_NaN();
			recorded.setRecorded(QStringLiteral("run.Speed"), std::move(readings), false);
			recorded.setRecorded(QStringLiteral("run.Running"), {{start, 1}, {start + 3'600'000'000'000, 0}}, true);
			CHECK(recorded.count(QStringLiteral("run.Speed")) == 72'000 && recorded.watched(QStringLiteral("run.Speed")) &&
			      recorded.categorical(QStringLiteral("run.Running")) && recorded.anchor().utcMs == 1'763'200'000'000);
			CHECK(recorded.plot(QStringLiteral("run.Speed")).isEmpty() && recorded.plot(QStringLiteral("run.Running")).isEmpty());
			engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &recorded);
			settle(300);
			CHECK(QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, 0)));
			settle(300);
			// 72,000 readings drawn as each pixel's extremes, over the run's two hours.
			const auto hours = view->property("timeLabels").toStringList();
			CHECK(view->property("showAll").toBool() && view->property("drawnPoints").toInt() > 0 &&
			      view->property("drawnPoints").toInt() < 10'000 && view->property("laneLabels").toStringList().size() == 1 &&
			      !hours.isEmpty() && hours.first() != hours.last());
			bool gone = false;
			for (auto* value : all(content, "plotChipValue"))
				gone = gone || value->property("text").toString().startsWith(QStringLiteral("not read"));
			CHECK(!gone);
			CHECK(labelsWhole(view));
			shot(window, argc, argv, QStringLiteral("trace-plot-recorded-760"));

			// The Trend's words and rules (TR-2): a finished run offers no
			// Follow, the axis counts from the run's start, and a chip with no
			// cursor gives the reading at the right edge of the view, not the
			// run's last.
			auto* trend = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			CHECK(trend && trend->setProperty("recording", true));
			view->setProperty("fromStart", true);
			settle(300);
			CHECK(!named(content, "plotFollow") && !named(content, "plotBehind") && shown(content, "plotPresets"));
			CHECK(shown(content, "plotTimeTitle")->property("text").toString().startsWith(QStringLiteral("From run start (s)")));
			// Being written: Follow is offered again.
			trend->setProperty("writing", true);
			settle(100);
			CHECK(shown(content, "plotFollow"));
			trend->setProperty("writing", false);
			settle(100);
			// Back an hour from the end: the speed's chip reads at the edge.
			CHECK(QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, 600)));
			settle(200);
			CHECK(QMetaObject::invokeMethod(view, "pan", Q_ARG(qreal, -6.0)));
			settle(400);
			QVariant atRight;
			CHECK(QMetaObject::invokeMethod(view, "valueAtRight", Q_RETURN_ARG(QVariant, atRight),
			                                Q_ARG(QString, QStringLiteral("run.Speed"))));
			const auto* speed = recorded.readings(QStringLiteral("run.Speed"));
			CHECK(atRight.isValid() && speed && atRight.toDouble() != speed->back().value);
			bool edge = false;
			for (auto* chip : all(content, "plotChip"))
				if (auto* name = named(chip, "plotChipName"); name && name->property("path").toString() == QStringLiteral("run.Speed"))
					edge = named(chip, "plotChipValue")->property("text").toString() ==
					       QString::number(atRight.toDouble(), 'g', 6).replace(QLatin1Char('-'), QChar(0x2212));
			CHECK(edge);
			// More of a run being written: after its own readings, kept whole;
			// nothing for a path never given.
			const auto before = recorded.count(QStringLiteral("run.Speed"));
			const auto last = speed->back().ns;
			recorded.appendRecorded(QStringLiteral("run.Speed"), {{last + 100'000'000, 3.5}, {last + 200'000'000, 4.5}});
			recorded.appendRecorded(QStringLiteral("run.Missing"), {{last, 1}});
			CHECK(recorded.count(QStringLiteral("run.Speed")) == before + 2 && recorded.latest(QStringLiteral("run.Speed")).toDouble() == 4.5 &&
			      !recorded.readings(QStringLiteral("run.Missing")) && recorded.newestNs() == last + 200'000'000);
			// A data update never undoes the user's time zoom: wheel in, then the
			// host sets and appends readings again.
			{
				QCoreApplication::processEvents();
				CHECK(QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, 0)));
				settle(150);
				const auto area = view->property("plotArea").toRectF();
				const QPointF at(area.left() + area.width() * 0.5, area.center().y());
				for (int i = 0; i < 3; ++i) {
					QWheelEvent wheel(at, view->mapToGlobal(at), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
					                  Qt::NoScrollPhase, false);
					QCoreApplication::sendEvent(view, &wheel);
				}
				settle(150);
				const double zoomed = view->property("spanSeconds").toDouble();
				const double zoomedRight = view->property("rightUtcMs").toDouble();
				CHECK(!view->property("showAll").toBool() && view->property("preset").toInt() != 0 && zoomed < 7000 * 0.6);
				const auto* now = recorded.readings(QStringLiteral("run.Speed"));
				std::vector<ux::TraceReading> again(now->begin(), now->end());
				recorded.setRecorded(QStringLiteral("run.Speed"), again, false);
				settle(150);
				const auto tail = again.back().ns;
				recorded.appendRecorded(QStringLiteral("run.Speed"), {{tail + 100'000'000, 1.0}});
				settle(150);
				CHECK(!view->property("showAll").toBool() && view->property("spanSeconds").toDouble() == zoomed &&
				      view->property("rightUtcMs").toDouble() == zoomedRight);
				// Zoomed in, a step sideways pans and keeps the span.
				QTest::keyClick(window, Qt::Key_Left);
				settle(150);
				CHECK(view->property("spanSeconds").toDouble() == zoomed && view->property("rightUtcMs").toDouble() < zoomedRight);
			}
			// 40-42. The gestures on the Trend. The owner's case: opened at All, the
			// first drag moves the time at once, by the time dragged; a
			// double-click shows the whole run again. A finished run: End puts
			// its end at the right edge at the span in view, Space and H do
			// nothing, Home puts its start at the left edge. A run being written
			// follows as the Plot does, and its next readings leave a held frame.
			{
				const auto area = view->property("plotArea").toRectF();
				const auto at = [&](double across) {
					return view->mapToScene(QPointF(area.left() + area.width() * across, view->property("valuesArea").toRectF().center().y())).toPoint();
				};
				const auto right = [&] { return view->property("rightUtcMs").toDouble(); };
				const double runStart = double(recorded.anchor().utcMs);
				const auto runEnd = [&] { return runStart + double(recorded.newestNs() - recorded.anchor().monotonicNs) / 1e6; };
				const auto dragBy = [&](int dx) {
					const auto from = at(0.5);
					QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
					QTest::mouseMove(window, from + QPoint(dx / 2, 0));
					QTest::mouseMove(window, from + QPoint(dx, 0));
					QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(dx, 0));
					settle(200);
				};
				CHECK(QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, 0)));
				settle(200);
				const double allMs = runEnd() - runStart, before = right();
				CHECK(view->property("showAll").toBool() && std::abs(before - runEnd()) < 1 && !view->property("followable").toBool());
				dragBy(200);
				const double moved = before - right(), expected = 200 / area.width() * allMs;
				CHECK(std::abs(moved - expected) <= expected * 0.02 && !view->property("showAll").toBool() && !named(content, "plotFollow") &&
				      !named(content, "plotBehind"));
				QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, at(0.4));
				settle(200);
				CHECK(view->property("showAll").toBool() && std::abs(right() - runEnd()) < 1 && !view->property("referenceShown").toBool());
				// 41. A finished run's keys.
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_Plus);
				QTest::keyClick(window, Qt::Key_Left);
				settle(150);
				const double zoomed = view->property("spanSeconds").toDouble();
				CHECK(!view->property("showAll").toBool() && right() < runEnd() - 1);
				QTest::keyClick(window, Qt::Key_End);
				settle(150);
				CHECK(std::abs(right() - runEnd()) < 1 && view->property("spanSeconds").toDouble() == zoomed);
				const bool followed = view->property("following").toBool();
				const double rightNow = right();
				for (const auto key : {Qt::Key_Space, Qt::Key_H}) {
					QTest::keyClick(window, key);
					settle(100);
					CHECK(view->property("following").toBool() == followed && right() == rightNow);
				}
				QTest::keyClick(window, Qt::Key_Home);
				settle(150);
				CHECK(std::abs(right() - zoomed * 1000 - runStart) < 1);
				// 42. A run being written: Follow offered; the first time move stops
				// it; new readings leave the held frame; End follows again.
				trend->setProperty("writing", true);
				settle(150);
				CHECK(view->property("followable").toBool());
				QTest::keyClick(window, Qt::Key_End);
				settle(150);
				CHECK(view->property("following").toBool() && shown(content, "plotFollow"));
				dragBy(100);
				CHECK(!view->property("following").toBool() && shown(content, "plotBehind"));
				const double held = right();
				const auto newest = recorded.newestNs();
				recorded.appendRecorded(QStringLiteral("run.Speed"), {{newest + 100'000'000, 2.0}, {newest + 200'000'000, 2.5}});
				settle(200);
				CHECK(right() == held && !view->property("following").toBool());
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_End);
				settle(150);
				CHECK(view->property("following").toBool() && std::abs(right() - runEnd()) < 1);
				trend->setProperty("writing", false);
				settle(150);
			}
			// The host's word over the graph.
			trend->setProperty("message", QStringLiteral("No readings here. Press All to see the whole run."));
			settle(100);
			CHECK(shown(content, "plotMessage")->property("text").toString().startsWith(QStringLiteral("No readings here")));
			trend->setProperty("message", QString());
			// A short dock keeps the chips to one row; the rest scroll.
			for (int i = 0; i < 14; ++i) {
				const auto path = QStringLiteral("run.Extra Value %1").arg(i);
				recorded.setRecorded(path, {{start, double(i)}, {start + 1'000'000'000, double(i)}}, false);
				CHECK(recorded.plot(path).isEmpty());
			}
			window->resize(760, 320);
			settle(400);
			auto* chipScroll = shown(content, "plotLegendScroll");
			CHECK(chipScroll->property("scrolls").toBool() && std::abs(chipScroll->height() - shown(content, "plotChip")->height()) < 1.5);
			const auto oneRow = chipScroll->height();
			shot(window, argc, argv, QStringLiteral("trace-plot-trend-chips-760"));
			window->resize(760, 520);
			settle(400);
			CHECK(shown(content, "plotLegendScroll")->height() > oneRow * 2);
			// A narrow dock: the Trend gives way as the live Plot does, with the
			// host's controls at the ends of the row - the leading keep their width
			// while the Plot's own give way, the trailing go after Follow's icon
			// and before the axis' words; Back and Measure stay.
			trend->setProperty("writing", true);
			QQmlComponent hostControl(&engine);
			hostControl.setData("import QtQuick; Rectangle { implicitWidth: 120; implicitHeight: 20 }", QUrl());
			std::unique_ptr<QQuickItem> leadingControl(qobject_cast<QQuickItem*>(hostControl.create()));
			std::unique_ptr<QQuickItem> trailingControl(qobject_cast<QQuickItem*>(hostControl.create()));
			auto* leadingSlot = trend->findChild<QQuickItem*>(QStringLiteral("plotLeading"));
			auto* trailingSlot = trend->findChild<QQuickItem*>(QStringLiteral("plotTrailing"));
			CHECK(leadingControl && trailingControl && leadingSlot && trailingSlot);
			leadingControl->setParentItem(leadingSlot);
			trailingControl->setParentItem(trailingSlot);
			{
				int previous = 0, trailingWent = 0, briefAt = 0;
				QList<int> reached;
				for (int width = 900; width >= 200; width -= 10) {
					window->resize(width, 320);
					settle(80);
					const int now = trend->property("narrowStep").toInt();
					CHECK(now >= previous);
					previous = now;
					if (!reached.contains(now))
						reached << now;
					const bool trailingShown = named(content, "plotTrailing") != nullptr;
					CHECK(shown(content, "plotLeading") && shown(content, "plotBack") && shown(content, "plotMeasureToggle") &&
					      (named(content, "plotZoomIn") != nullptr) == (now < 1) && (named(content, "plotSpanButton") != nullptr) == (now >= 2) &&
					      (named(content, "plotFollowIcon") != nullptr) == (now >= 3) && (trailingShown || now >= 3) && (!trailingShown || now < 4));
					// Whole while shown: the trailing inside the Plot, the leading at its width.
					if (trailingShown)
						CHECK(trailingControl->mapToScene(QPointF(trailingControl->width(), 0)).x() <= width + 0.5);
					if (trend->property("headerRoom").toDouble() >= trend->property("headerMinimum").toDouble())
						CHECK(leadingControl->width() >= 119.5);
					if (!trailingShown && trailingWent == 0)
						trailingWent = width;
					const bool brief = shown(content, "plotTimeTitle")->property("text").toString().startsWith(QStringLiteral("Start"));
					CHECK(brief == (now >= 4));
					if (now == 4) {
						briefAt = width;
						break;
					}
				}
				CHECK(reached == QList<int>({0, 1, 2, 3, 4}) && briefAt > 0 && trailingWent >= briefAt);
				shot(window, argc, argv, QStringLiteral("trace-plot-trend-narrow"));
			}
			trailingControl.reset();
			leadingControl.reset();
			trend->setProperty("writing", false);
			window->resize(760, 360);
			trend->setProperty("recording", false);
			view->setProperty("fromStart", false);
			engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &traces);
			settle(300);
		}

		// TR-2, another run on the same graph: a curve with an anchor of its
		// own lines up with the run shown on "From run start" and sits at its
		// own time of day on "Time of day"; the cursor, Measure and the clock
		// of a reading use that curve's anchor.
		{
			ux::WatchTraces overlay;
			const qint64 startA = 1'000'000'000'000, startB = 500'000'000'000;
			const qint64 utcA = 1'763'200'000'000, utcB = utcA - 3'600'000; // B an hour earlier
			overlay.setAnchor({startA, utcA});
			const QString here = QStringLiteral("run.Speed"), earlier = QStringLiteral("run.Speed · 18:02");
			std::vector<ux::TraceReading> a, b;
			for (int i = 0; i <= 10; ++i) {
				a.push_back({startA + qint64(i) * 1'000'000'000, double(i)});
				b.push_back({startB + qint64(i) * 1'000'000'000, 100.0 + i});
			}
			overlay.setRecordedAnchor(earlier, {startB, utcB});
			overlay.setRecorded(here, a, false);
			overlay.setRecorded(earlier, b, false);
			CHECK(overlay.plot(here).isEmpty() && overlay.plot(earlier).isEmpty());
			engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &overlay);
			auto* trendRoot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			CHECK(trendRoot && trendRoot->setProperty("recording", true));
			view->setProperty("fromStart", true);
			settle(300);
			CHECK(QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, 0)));
			settle(300);
			// From the start: the same times, whatever the runs' clocks.
			const auto* ra = overlay.readings(here);
			const auto* rb = overlay.readings(earlier);
			CHECK(ra && rb && ra->size() == rb->size() && overlay.shiftNs(earlier) == startA - startB && overlay.shiftNs(here) == 0);
			bool lined = ra && rb && ra->size() == rb->size();
			for (std::size_t i = 0; lined && i < ra->size(); ++i)
				lined = (*ra)[i].ns == (*rb)[i].ns;
			CHECK(lined);
			QMetaObject::invokeMethod(view, "putCursorAt", Q_ARG(qreal, double(utcA) + 3000.0));
			QVariant va, vb;
			CHECK(QMetaObject::invokeMethod(view, "valueAt", Q_RETURN_ARG(QVariant, va), Q_ARG(QString, here)) &&
			      QMetaObject::invokeMethod(view, "valueAt", Q_RETURN_ARG(QVariant, vb), Q_ARG(QString, earlier)));
			CHECK(va.toDouble() == 3.0 && vb.toDouble() == 103.0);
			QVariantMap stats;
			CHECK(QMetaObject::invokeMethod(view, "statistics", Q_RETURN_ARG(QVariantMap, stats), Q_ARG(QString, earlier)));
			CHECK(stats.value(QStringLiteral("min")).toDouble() == 100.0 && stats.value(QStringLiteral("max")).toDouble() == 110.0 &&
			      stats.value(QStringLiteral("minUtcMs")).toDouble() == double(utcA));
			// The clock of its last reading is its own run's, on either axis.
			CHECK(overlay.lastReadUtcMs(earlier) == double(utcB) + 10'000.0 && overlay.lastReadUtcMs(here) == double(utcA) + 10'000.0);
			// Time of day: B sits an hour before A, at its own clock time.
			view->setProperty("fromStart", false);
			settle(300);
			CHECK(overlay.axisFromStart() == false && overlay.shiftNs(earlier) == startA - startB - 3'600'000LL * 1'000'000);
			CHECK(rb->front().ns == ra->front().ns - 3'600'000LL * 1'000'000 && rb->back().ns == ra->front().ns - 3'600'000LL * 1'000'000 + 10'000'000'000);
			QMetaObject::invokeMethod(view, "putCursorAt", Q_ARG(qreal, double(utcB) + 4000.0));
			CHECK(QMetaObject::invokeMethod(view, "valueAt", Q_RETURN_ARG(QVariant, vb), Q_ARG(QString, earlier)));
			CHECK(vb.toDouble() == 104.0);
			CHECK(QMetaObject::invokeMethod(view, "statistics", Q_RETURN_ARG(QVariantMap, stats), Q_ARG(QString, earlier)));
			CHECK(stats.value(QStringLiteral("minUtcMs")).toDouble() == double(utcB));
			// All, on the time of day with a curve an hour away: the wheel zooms the
			// time, and the host's next readings never undo it.
			{
				CHECK(QMetaObject::invokeMethod(view, "choosePreset", Q_ARG(int, 0)));
				settle(200);
				const double allSpan = view->property("spanSeconds").toDouble();
				const auto area = view->property("plotArea").toRectF();
				const QPointF at(area.left() + area.width() * 0.5, area.center().y());
				for (int i = 0; i < 4; ++i) {
					QWheelEvent wheel(at, view->mapToGlobal(at), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
					                  Qt::NoScrollPhase, false);
					QCoreApplication::sendEvent(view, &wheel);
				}
				settle(150);
				const double zoomed = view->property("spanSeconds").toDouble(), zoomedRight = view->property("rightUtcMs").toDouble();
				CHECK(!view->property("showAll").toBool() && zoomed < allSpan && view->property("preset").toInt() != 0);
				overlay.setRecorded(here, std::vector<ux::TraceReading>(ra->begin(), ra->end()), false);
				overlay.appendRecorded(here, {{startA + 11'000'000'000, 11.0}});
				overlay.appendRecorded(earlier, {{startB + 11'000'000'000, 111.0}});
				settle(300);
				CHECK(!view->property("showAll").toBool() && view->property("spanSeconds").toDouble() == zoomed &&
				      view->property("rightUtcMs").toDouble() == zoomedRight);
			}
			// The axis toggled back moves it back; the curve as given never changed.
			view->setProperty("fromStart", true);
			settle(100);
			CHECK(rb->front().ns == ra->front().ns);
			// 43. Overlaid runs share one time axis and one value axis, and every
			// gesture moves them together: Fit all spans the longer run, a drag
			// at All moves the time and keeps both drawn, Ctrl and the wheel zoom
			// the shared axis, the earlier run's curve with it.
			{
				overlay.appendRecorded(earlier, {{startB + 13'000'000'000, 113.0}, {startB + 15'000'000'000, 115.0}});
				settle(200);
				view->forceActiveFocus(Qt::TabFocusReason);
				QTest::keyClick(window, Qt::Key_F);
				settle(200);
				const qint64 first = std::min(ra->front().ns, rb->front().ns), last = std::max(ra->back().ns, rb->back().ns);
				QVariantMap range;
				CHECK(QMetaObject::invokeMethod(view, "measureRange", Q_RETURN_ARG(QVariantMap, range)));
				CHECK(view->property("showAll").toBool() && last - first == rb->back().ns - rb->front().ns && rb->back().ns > ra->back().ns &&
				      std::abs(range.value(QStringLiteral("seconds")).toDouble() - double(last - first) / 1e9) < 1e-6 &&
				      view->property("drawnCurves").toInt() == 2);
				const auto area = view->property("plotArea").toRectF(), numbers = view->property("valuesArea").toRectF();
				const auto from = view->mapToScene(QPointF(area.left() + area.width() * 0.5, numbers.center().y())).toPoint();
				const double before = view->property("rightUtcMs").toDouble();
				QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
				QTest::mouseMove(window, from + QPoint(50, 0));
				QTest::mouseMove(window, from + QPoint(100, 0));
				QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(100, 0));
				settle(200);
				CHECK(view->property("rightUtcMs").toDouble() < before && !view->property("showAll").toBool() &&
				      view->property("drawnCurves").toInt() == 2);
				const double shared = view->property("valueHigh").toDouble() - view->property("valueLow").toDouble();
				CHECK(view->property("valueAuto").toBool() && shared > 100);
				QWheelEvent zoomIn(QPointF(from), window->mapToGlobal(QPointF(from)), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier,
				                   Qt::NoScrollPhase, false);
				QCoreApplication::sendEvent(window, &zoomIn);
				settle(200);
				CHECK(!view->property("valueAuto").toBool() &&
				      std::abs(view->property("valueHigh").toDouble() - view->property("valueLow").toDouble() - shared * 0.8) < shared * 0.001 &&
				      view->property("drawnCurves").toInt() == 2);
				QMetaObject::invokeMethod(view, "autoValues");
				settle(100);
			}
			// Taking the anchor off puts it back on the shared one.
			overlay.setRecordedAnchor(earlier, {});
			CHECK(overlay.shiftNs(earlier) == 0 && rb->front().ns == startB);
			view->setProperty("fromStart", false);
			trendRoot->setProperty("recording", false);
			engine.rootContext()->setContextProperty(QStringLiteral("fixtureTraces"), &traces);
			settle(300);
		}

		// A pinned reference older than the readings kept: Measure says from
		// when it measures. Last, since a reading 11 minutes on moves "now".
		{
			auto* plotRoot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			const QString voltagePath = QStringLiteral("device.Voltage");
			for (const auto& path : traces.plotted())
				if (path != voltagePath)
					traces.unplot(path);
			if (!traces.isPlotted(voltagePath))
				CHECK(traces.plot(voltagePath).isEmpty());
			// Some more of it: the end cannot stand on the reference.
			traces.setPaths(7, {{1, voltagePath}});
			for (int i = 0; i < 8; ++i) {
				traces.append(frame(ux::WatchTraces::nowNs(), {{1, 0, bits(S::F32, 4, floatBits(3.0f))}}));
				QTest::qWait(150);
			}
			CHECK(view->setProperty("following", true));
			settle(300);
			CHECK(view->setProperty("following", false));
			QMetaObject::invokeMethod(view, "hideCursor");
			settle(200);
			QMetaObject::invokeMethod(view, "stepCursor", Q_ARG(int, 0));
			CHECK(view->property("cursorShown").toBool());
			for (int i = 0; i < 5; ++i)
				QMetaObject::invokeMethod(view, "stepCursor", Q_ARG(int, -1));
			QMetaObject::invokeMethod(view, "pinReference");
			CHECK(view->property("referenceShown").toBool());
			for (int i = 0; i < 3; ++i)
				QMetaObject::invokeMethod(view, "stepCursor", Q_ARG(int, 1));
			QMetaObject::invokeMethod(view, "pinEnd");
			CHECK(plotRoot->setProperty("measuring", true));
			settle(300);
			CHECK(view->property("endShown").toBool() && !named(content, "plotMeasureTrimmed"));
			// The Watchlist reads Voltage again, so a frame of it is kept.
			traces.setPaths(7, {{1, voltagePath}});
			traces.append(frame(ux::WatchTraces::nowNs() + 660'000'000'000, {{1, 0, bits(S::F32, 4, floatBits(3.0f))}}));
			settle(300);
			const auto warning = shown(content, "plotMeasureTrimmed")->property("text").toString();
			CHECK(warning.startsWith(QStringLiteral("Readings before ")) &&
			      warning.endsWith(QStringLiteral(" are no longer kept; measured from there.")));
		}

		// NT-1: lanes that read alike take the step above them - twins in
		// nested groups read "channel1/Ready" and "channel2/Ready", not
		// "Ready" twice; a lane alone keeps its leaf.
		{
			const auto one = QStringLiteral("adc/channel1/Ready"), two = QStringLiteral("adc/channel2/Ready"),
			           alone = QStringLiteral("adc/Mode");
			traces.setPaths(8, {{11, one}, {12, two}, {13, alone}}, {{one, true}, {two, true}, {alone, true}});
			traces.append(frame(ux::WatchTraces::nowNs() + 661'000'000'000,
			                    {{11, 0, bits(S::Boolean, 1, 1)}, {12, 0, bits(S::Boolean, 1, 0)}, {13, 0, bits(S::U8, 1, 2)}}));
			CHECK(traces.plot(one).isEmpty() && traces.plot(two).isEmpty() && traces.plot(alone).isEmpty());
			settle(400);
			CHECK(shown(content, "plotView")->property("laneLabels").toStringList() ==
			      QStringList({QStringLiteral("channel1/Ready"), QStringLiteral("channel2/Ready"), QStringLiteral("Mode")}));
		}

		// At most 65,536 readings, and ten minutes, a value.
		traces.setPaths(3, {{5, QStringLiteral("device.Fast")}, {6, QStringLiteral("device.Slow")}});
		const qint64 start = ux::WatchTraces::nowNs();
		for (int i = 0; i < 70000; ++i)
			traces.append(frame(start + qint64(i) * 1000, {{5, 0, bits(S::U8, 1, quint64(i & 0xff))}}));
		CHECK(traces.count(QStringLiteral("device.Fast")) == int(ux::WatchTraces::keptReadings));
		std::size_t sum = 0;
		for (const auto& path : {"device.Voltage", "device.Ready", "device.Config.Gain", "device.Mode", "device.Name", "device.Label",
		                         "device.Fast", "adc/channel1/Ready", "adc/channel2/Ready", "adc/Mode"})
			sum += std::size_t(traces.count(QString::fromLatin1(path)));
		CHECK(traces.total() == sum);
		for (int i = 0; i < 700; ++i)
			traces.append(frame(start + qint64(i) * 1'000'000'000, {{6, 0, bits(S::U8, 1, 1)}}));
		const auto* slow = traces.readings(QStringLiteral("device.Slow"));
		CHECK(slow && slow->back().ns - slow->front().ns <= ux::WatchTraces::keptNs && slow->size() <= 601);

		// Copy values has a row cap: a recorded run has no cap per path, and a
		// text of every row would be gigabytes. The clipboard's text stops at
		// the cap and says so, in the text and in the notice; the file is whole.
		{
			auto* plotRoot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			CHECK(traces.plot(QStringLiteral("device.Voltage")).isEmpty());
			CHECK(QMetaObject::invokeMethod(view, "clearReference") && QMetaObject::invokeMethod(view, "clearEnd"));
			CHECK(view->setProperty("showAll", true));
			std::vector<ux::TraceReading> bulk;
			const auto base = ux::WatchTraces::nowNs() - 30'000'000'000;
			for (int i = 0; i < 50'100; ++i)
				bulk.push_back({base + qint64(i) * 1000, double(i)});
			traces.appendRecorded(QStringLiteral("device.Voltage"), bulk);
			settle(100);
			int readings = 0;
			CHECK(QMetaObject::invokeMethod(view, "readingsInRange", Q_RETURN_ARG(int, readings)) && readings > 50'000);
			const int limit = view->property("copyRowLimit").toInt();
			CHECK(limit == 50'000);
			QString text;
			CHECK(QMetaObject::invokeMethod(view, "valuesText", Q_RETURN_ARG(QString, text), Q_ARG(bool, false)));
			const auto lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
			CHECK(lines.size() == limit + 2 && lines.last().startsWith(QStringLiteral("Only the first ")) &&
			      lines.last().endsWith(QStringLiteral("rows were copied; Save values writes them all.")));
			QString whole;
			CHECK(QMetaObject::invokeMethod(view, "valuesText", Q_RETURN_ARG(QString, whole), Q_ARG(bool, true)));
			CHECK(whole.count(QLatin1Char('\n')) == readings + 1);
			CHECK(QMetaObject::invokeMethod(plotRoot, "copyValues"));
			settle(50);
			CHECK(QGuiApplication::clipboard()->text() == text &&
			      plotRoot->property("notice").toString().startsWith(QStringLiteral("Copied only the first ")));
		}

		// Hidden - a tab behind another - the scene graph still calls paint() at
		// every change of the view's size: it draws nothing then (a hidden Trend
		// cost 360 ms a call), and the whole picture once it is shown again.
		{
			auto* plotItem = window->findChild<QQuickItem*>(QStringLiteral("tracePlot"));
			auto* painted = qobject_cast<QQuickPaintedItem*>(view);
			CHECK(plotItem && painted && view->isVisible());
			const auto draws = [&] {
				QImage image(view->size().toSize(), QImage::Format_ARGB32_Premultiplied);
				image.fill(Qt::transparent);
				const QImage blank = image.copy();
				QPainter painter(&image);
				painted->paint(&painter);
				painter.end();
				return image != blank;
			};
			CHECK(draws());
			plotItem->setVisible(false);
			settle(100);
			const auto widthBefore = view->width();
			window->resize(window->width() + 80, window->height() + 40);
			settle(100);
			CHECK(!view->isVisible() && view->width() == widthBefore + 80);
			CHECK(!draws());
			plotItem->setVisible(true);
			settle(200);
			CHECK(view->isVisible() && draws() && labelsWhole(view));
			CHECK(view->property("timeLabelRects").toList().last().toRectF().right() > view->width() * 0.6);
		}

		// CO-2: the Measure table's columns, sized with the mouse; at the end,
		// the waits of the drags moving the live Plot on.
		{
			window->resize(760, 520);
			auto* plotRoot = window->findChild<QObject*>(QStringLiteral("tracePlot"));
			CHECK(plotRoot && plotRoot->setProperty("measuring", true));
			settle(300);
			CHECK(column_sizing::passes(window, shown(content, "plotMeasureColumnHeader"), QStringLiteral("measure")));
		}

		window->close();
		settle();
		CHECK(warnings == 0);
		qInfo().noquote() << QStringLiteral("Trace plot checks=%1 warnings=%2").arg(checks).arg(warnings);
		return 0;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Trace plot failure: %s\n", error.what());
		return 1;
	}
}
