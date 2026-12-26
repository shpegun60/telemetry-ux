// What the live Plot costs: some curves with a minute in view, and readings that keep coming. MIT.
//
//   plot_speed <curves> <ms between readings> <width> <height> <seconds> offscreen|window [picture.png]
//
// One line of JSON. offscreen: no window; the real graphics card draws into a texture, and every part of a frame is
// timed by itself. window: a window on the screen, drawn as in any program. README.md says what each can tell.
#include <Telemetry/UX/PlotFeed.hpp>
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QScreen>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickGraphicsConfiguration>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickRenderControl>
#include <QtQuick/QQuickRenderTarget>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <functional>
#include <memory>
#include <mutex>
#include <numbers>
#include <utility>
#include <vector>
#include <QtQuick/private/qquickitem_p.h>
#include <rhi/qrhi.h>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace ux = telemetry::ux;
namespace {
struct Run {
	int curves = 1, intervalMs = 100, width = 1200, height = 600, seconds = 10;
	QString picture;
};

// Waves of their own speed with a little noise, as a device sends them.
class Samples final : public ux::PlotFeed {
public:
	explicit Samples(const Run& run) : run_(run), traces_(new ux::WatchTraces(this))
	{
		QStringList paths;
		for (int i = 0; i < run.curves; ++i)
			paths << QStringLiteral("waves/W%1").arg(i, 2, 10, QLatin1Char('0'));
		paths_ = paths;
		traces_->plotMany(paths);
		next_ = ux::WatchTraces::nowNs() - 60'000'000'000;
		arrive();
	}
	ux::WatchTraces* traces() const override { return traces_; }
	// Every reading due by now, at the time it was due.
	void arrive()
	{
		const qint64 step = qint64(run_.intervalMs) * 1'000'000;
		std::vector<std::vector<ux::TraceReading>> all(std::size_t(run_.curves));
		for (const qint64 now = ux::WatchTraces::nowNs(); next_ <= now; next_ += step) {
			const double t = double(next_ % 3'600'000'000'000) / 1e9;
			for (int i = 0; i < run_.curves; ++i) {
				noise_ = noise_ * 1'664'525 + 1'013'904'223;
				const double wave = std::sin(2 * std::numbers::pi * (0.05 + 0.04 * i) * t + i);
				all[std::size_t(i)].push_back({next_, 10.0 + (3.0 + 0.4 * i) * wave + double(noise_ >> 24) / 2550.0});
			}
		}
		for (int i = 0; i < run_.curves; ++i)
			if (!all[std::size_t(i)].empty())
				traces_->append(paths_[i], all[std::size_t(i)]);
	}

private:
	Run run_;
	ux::WatchTraces* traces_;
	QStringList paths_;
	qint64 next_ = 0;
	quint32 noise_ = 7;
};

void wait(int ms)
{
	QEventLoop loop;
	QTimer::singleShot(ms, Qt::PreciseTimer, &loop, &QEventLoop::quit);
	loop.exec();
}
// The process's own processor time, user and kernel, in milliseconds.
double processorMs()
{
#ifdef Q_OS_WIN
	FILETIME created, exited, kernel, user;
	if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
		const auto ticks = [](const FILETIME& t) { return (quint64(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
		return double(ticks(kernel) + ticks(user)) / 10000.0;
	}
#endif
	return double(std::clock()) * 1000.0 / CLOCKS_PER_SEC;
}
QJsonObject spread(std::vector<double> values)
{
	if (values.empty())
		return {};
	std::sort(values.begin(), values.end());
	const auto at = [&](double part) { return std::round(values[std::size_t(part * double(values.size() - 1))] * 100) / 100; };
	return {{QStringLiteral("median"), at(0.5)}, {QStringLiteral("p95"), at(0.95)}, {QStringLiteral("max"), at(1)}};
}
bool ofGraphicsCard(QQuickItem* item)
{
	if (item->inherits("QCanvasPainterItem"))
		return item->isVisible();
	const auto children = item->childItems();
	return std::any_of(children.begin(), children.end(), ofGraphicsCard);
}

QQuickItem* named(QQuickItem* item, const char* name)
{
	if (item->objectName() == QLatin1String(name))
		return item;
	for (auto* child : item->childItems())
		if (auto* found = named(child, name))
			return found;
	return nullptr;
}
// Whether the frame to come draws the plot anew. About every second one does not: the numbers above the plot follow
// each of its frames in one of their own. Asked after the items are polished, before the scene graph takes them.
bool drawsPlot(QQuickItem* view)
{
	return QQuickItemPrivate::get(view)->dirtyAttributes & QQuickItemPrivate::Content;
}

// A frame drawn in the time between two frames of a 60 Hz screen is in time.
constexpr double budgetMs = 1000.0 / 60;

QJsonObject offscreen(QQuickRenderControl& control, QQuickWindow& window, QQuickItem* view, const Run& run)
{
	if (!control.initialize())
		return {{QStringLiteral("error"), QStringLiteral("no graphics card to draw with")}};
	QRhi* rhi = control.rhi();
	const QSize size(run.width, run.height);
	const std::unique_ptr<QRhiTexture> texture(
	    rhi->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
	const std::unique_ptr<QRhiRenderBuffer> depth(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size));
	if (!texture->create() || !depth->create())
		return {{QStringLiteral("error"), QStringLiteral("no texture to draw into")}};
	const std::unique_ptr<QRhiTextureRenderTarget> target(
	    rhi->newTextureRenderTarget({QRhiColorAttachment(texture.get()), depth.get()}));
	const std::unique_ptr<QRhiRenderPassDescriptor> pass(target->newCompatibleRenderPassDescriptor());
	target->setRenderPassDescriptor(pass.get());
	target->create();
	window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(target.get()));

	bool wanted = true, collecting = false, plotBefore = false;
	int frames = 0;
	double drawing = 0;
	const auto want = [&] { wanted = true; };
	QObject::connect(&control, &QQuickRenderControl::renderRequested, &window, want);
	QObject::connect(&control, &QQuickRenderControl::sceneChanged, &window, want);
	std::vector<double> compose, hold, render, card, whole, cardOnly;
	const auto draw = [&](QRhiReadbackResult* picture) {
		wanted = false;
		QElapsedTimer clock;
		clock.start();
		auto lap = [&, last = qint64(0)]() mutable {
			const qint64 now = clock.nsecsElapsed();
			return double(now - std::exchange(last, now)) / 1e6;
		};
		control.polishItems();
		const double polished = lap();
		const bool plot = drawsPlot(view);
		control.beginFrame();
		control.sync();
		const double synced = lap();
		control.render();
		const double rendered = lap();
		if (picture) {
			auto* batch = rhi->nextResourceUpdateBatch();
			batch->readBackTexture(QRhiReadbackDescription(texture.get()), picture);
			control.commandBuffer()->resourceUpdate(batch);
		}
		const double onCard = control.commandBuffer()->lastCompletedGpuTime() * 1000;
		control.endFrame();
		const double ended = lap();
		const bool cardsPlot = std::exchange(plotBefore, plot);
		if (!collecting || picture)
			return;
		++frames;
		drawing += polished + synced + rendered;
		// The card says what the frame before took it.
		if (cardsPlot && onCard > 0)
			cardOnly.push_back(onCard);
		if (!plot)
			return;
		compose.push_back(polished);
		hold.push_back(synced);
		render.push_back(rendered);
		card.push_back(ended);
		whole.push_back(polished + synced + rendered + ended);
	};
	QTimer screen;
	screen.setTimerType(Qt::PreciseTimer);
	screen.setInterval(16);
	QObject::connect(&screen, &QTimer::timeout, &window, [&] {
		if (wanted)
			draw(nullptr);
	});
	screen.start();
	wait(1500);
	collecting = true;
	QElapsedTimer wall;
	wall.start();
	const double before = processorMs();
	wait(run.seconds * 1000);
	const double spent = processorMs() - before, elapsed = double(wall.elapsed());
	collecting = false;
	screen.stop();
	if (!run.picture.isEmpty()) {
		QRhiReadbackResult result;
		draw(&result);
		QImage image(reinterpret_cast<const uchar*>(result.data.constData()), size.width(), size.height(), QImage::Format_RGBA8888);
		(rhi->isYUpInFramebuffer() ? image.flipped() : image).save(run.picture);
	}
	const auto late = std::count_if(whole.begin(), whole.end(), [](double ms) { return ms > budgetMs; });
	const QJsonObject out{{QStringLiteral("card"), QString::fromUtf8(rhi->driverInfo().deviceName)},
	                      {QStringLiteral("api"), QString::fromLatin1(rhi->backendName())},
	                      {QStringLiteral("allFrames"), frames},
	                      {QStringLiteral("frames"), qint64(whole.size())},
	                      {QStringLiteral("framesPerSecond"), double(whole.size()) * 1000 / elapsed},
	                      {QStringLiteral("lateFrames"), qint64(late)},
	                      {QStringLiteral("frameMs"), spread(whole)},
	                      {QStringLiteral("composeMs"), spread(compose)},
	                      {QStringLiteral("syncMs"), spread(hold)},
	                      {QStringLiteral("renderMs"), spread(render)},
	                      {QStringLiteral("endMs"), spread(card)},
	                      {QStringLiteral("cardMs"), spread(cardOnly)},
	                      // Of one processor core; the wait for the card is counted by the second one as work.
	                      {QStringLiteral("drawingPercent"), drawing * 100 / elapsed},
	                      {QStringLiteral("processPercent"), spent * 100 / elapsed}};
	window.setRenderTarget({});
	control.invalidate();
	return out;
}

QJsonObject shown(QQuickWindow& window, QQuickItem* view, const Run& run)
{
	std::mutex lock;
	bool collecting = false, plot = false;
	int frames = 0;
	std::vector<double> hold, render, gaps;
	QElapsedTimer clock;
	clock.start();
	qint64 syncFrom = 0, renderFrom = 0, swapped = 0;
	const auto now = [&] { return clock.nsecsElapsed(); };
	const auto add = [&](std::vector<double>& to, qint64 from) {
		const std::lock_guard<std::mutex> guard(lock);
		if (collecting && plot && from)
			to.push_back(double(now() - from) / 1e6);
	};
	// All of these come on the thread that draws.
	QObject::connect(&window, &QQuickWindow::beforeSynchronizing, &window, [&] {
		plot = drawsPlot(view);
		frames += collecting;
		syncFrom = now();
	}, Qt::DirectConnection);
	QObject::connect(&window, &QQuickWindow::afterSynchronizing, &window, [&] { add(hold, syncFrom); }, Qt::DirectConnection);
	QObject::connect(&window, &QQuickWindow::beforeRendering, &window, [&] { renderFrom = now(); }, Qt::DirectConnection);
	QObject::connect(&window, &QQuickWindow::afterRendering, &window, [&] { add(render, renderFrom); }, Qt::DirectConnection);
	QObject::connect(&window, &QQuickWindow::frameSwapped, &window, [&] {
		add(gaps, swapped);
		if (plot)
			swapped = now();
	}, Qt::DirectConnection);
	QString card;
	QObject::connect(&window, &QQuickWindow::sceneGraphInitialized, &window, [&] {
		if (auto* rhi = window.rhi())
			card = QString::fromUtf8(rhi->driverInfo().deviceName);
	}, Qt::DirectConnection);
	window.setFlags(Qt::Window | Qt::WindowDoesNotAcceptFocus);
	window.setPosition(window.screen()->availableGeometry().topLeft() + QPoint(20, 40));
	window.show();
	// How late the program's own thread runs a timer: a button pressed meanwhile waits as long.
	std::vector<double> late;
	qint64 due = 0;
	QTimer probe;
	probe.setTimerType(Qt::PreciseTimer);
	probe.setInterval(5);
	QObject::connect(&probe, &QTimer::timeout, &window, [&] {
		late.push_back(double(std::max<qint64>(0, now() - due)) / 1e6);
		due = now() + 5'000'000;
	});
	wait(2000);
	if (!window.isExposed())
		return {{QStringLiteral("error"), QStringLiteral("the window is not on the screen")}};
	due = now() + 5'000'000;
	probe.start();
	{
		const std::lock_guard<std::mutex> guard(lock);
		collecting = true;
	}
	QElapsedTimer wall;
	wall.start();
	const double before = processorMs();
	wait(run.seconds * 1000);
	const double spent = processorMs() - before, elapsed = double(wall.elapsed());
	probe.stop();
	{
		const std::lock_guard<std::mutex> guard(lock);
		collecting = false;
	}
	if (!run.picture.isEmpty())
		window.grabWindow().save(run.picture);
	window.hide();
	// The Plot asks for a frame every 14 to 50 ms, by whether it moves smoothly: the usual gap is what it asked for, and
	// a gap of two such is a frame missed.
	auto sorted = gaps;
	std::sort(sorted.begin(), sorted.end());
	const double usual = sorted.empty() ? 0 : sorted[sorted.size() / 2];
	qint64 missed = 0;
	for (const double gap : gaps)
		missed += usual > 0 ? qMax<qint64>(0, qRound64(gap / usual) - 1) : 0;
	return {{QStringLiteral("card"), card},
	        {QStringLiteral("screenHz"), window.screen()->refreshRate()},
	        {QStringLiteral("allFrames"), frames},
	        {QStringLiteral("frames"), qint64(gaps.size())},
	        {QStringLiteral("framesPerSecond"), double(gaps.size()) * 1000 / elapsed},
	        {QStringLiteral("missedFrames"), missed},
	        {QStringLiteral("gapMs"), spread(gaps)},
	        {QStringLiteral("syncMs"), spread(hold)},
	        {QStringLiteral("renderMs"), spread(render)},
	        {QStringLiteral("timerLateMs"), spread(late)},
	        {QStringLiteral("processPercent"), spent * 100 / elapsed}};
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	const auto words = app.arguments();
	if (words.size() < 7 || (words[6] != QLatin1String("offscreen") && words[6] != QLatin1String("window"))) {
		std::fprintf(stderr, "plot_speed <curves> <ms between readings> <width> <height> <seconds> offscreen|window [picture.png]\n");
		return 2;
	}
	const Run run{words[1].toInt(), words[2].toInt(), words[3].toInt(), words[4].toInt(), words[5].toInt(), words.value(7)};
	const bool window = words[6] == QLatin1String("window");
	ux::registerQmlTypes();
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	Samples samples(run);
	QTimer arrivals;
	arrivals.setTimerType(Qt::PreciseTimer);
	arrivals.setInterval(run.intervalMs);
	QObject::connect(&arrivals, &QTimer::timeout, &samples, [&] { samples.arrive(); });

	QQuickRenderControl control;
	const std::unique_ptr<QQuickWindow> scene(window ? new QQuickWindow : new QQuickWindow(&control));
	QQuickGraphicsConfiguration timed;
	timed.setTimestamps(true);
	scene->setGraphicsConfiguration(timed);
	scene->resize(run.width, run.height);
	QQmlEngine engine;
	QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/Speed.qml")));
	const std::unique_ptr<QObject> made(component.createWithInitialProperties(
	    {{QStringLiteral("feed"), QVariant::fromValue(static_cast<ux::PlotFeed*>(&samples))}}));
	auto* plot = qobject_cast<QQuickItem*>(made.get());
	if (!plot) {
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
		return 1;
	}
	plot->setParentItem(scene->contentItem());
	plot->setSize(QSizeF(run.width, run.height));
	arrivals.start();
	auto* view = named(plot, "plotView");
	QJsonObject out = window ? shown(*scene, view, run) : offscreen(control, *scene, view, run);
	out.insert(QStringLiteral("curves"), run.curves);
	out.insert(QStringLiteral("intervalMs"), run.intervalMs);
	out.insert(QStringLiteral("width"), run.width);
	out.insert(QStringLiteral("height"), run.height);
	out.insert(QStringLiteral("curvesByCard"), ofGraphicsCard(plot));
	std::printf("%s\n", QJsonDocument(out).toJson(QJsonDocument::Compact).constData());
	return out.contains(QStringLiteral("error")) ? 1 : 0;
}
