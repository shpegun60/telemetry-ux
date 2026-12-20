// A program of its own samples over the installed package alone (no SDK): the
// find_package of the documentation (configurator, style), registerQmlTypes(),
// the TelemetryDark style, a plain ApplicationWindow and a PlotFeed that
// appends numbers - no WatchFrame, no protocol ID. The curves are drawn on the
// Theme's ground, not the window's white. MIT.
#include <Telemetry/UX/PlotFeed.hpp>
#include <Telemetry/UX/QmlTypes.hpp>
#include <Telemetry/UX/WatchTraces.hpp>
#include <QColor>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <cmath>
#include <cstdlib>
#include <cstdio>

namespace ux = telemetry::ux;

class AnalyzerPlot final : public ux::PlotFeed {
	Q_OBJECT
public:
	AnalyzerPlot() : traces_(new ux::WatchTraces(this))
	{
		traces_->plotMany({QStringLiteral("analyzer/U1"), QStringLiteral("analyzer/I1")});
	}
	ux::WatchTraces* traces() const override { return traces_; }
	void add(qint64 ns, double u, double i)
	{
		traces_->append(QStringLiteral("analyzer/U1"), ux::TraceReading{ns, u});
		traces_->append(QStringLiteral("analyzer/I1"), ux::TraceReading{ns, i});
	}

private:
	ux::WatchTraces* traces_;
};

namespace {
QQuickItem* find(QQuickItem* root, const char* name)
{
	if (root->objectName() == QLatin1String(name) && root->isVisible())
		return root;
	for (auto* child : root->childItems())
		if (auto* found = find(child, name))
			return found;
	return nullptr;
}
void wait(int milliseconds)
{
	QEventLoop loop;
	QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
	loop.exec();
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	static int warnings = 0;
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		// What the environment says of the runner's own graphics setting is no warning of the Plot.
		if (type == QtDebugMsg || type == QtInfoMsg || text.contains(QLatin1String("QSG_RHI_BACKEND")))
			return;
		++warnings;
		std::fprintf(stderr, "WARNING: %s\n", qPrintable(text));
	});
	if (argc != 2)
		return 1;
	// The steps the documentation names beyond the link.
	ux::registerQmlTypes();
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
	AnalyzerPlot analyzer;
	const qint64 now = ux::WatchTraces::nowNs();
	for (int i = 0; i < 60; ++i)
		analyzer.add(now - qint64(60 - i) * 100'000'000, 230.0 + 5.0 * std::sin(i * 0.3), 5.0 + std::cos(i * 0.3));
	QQmlApplicationEngine engine;
	engine.setInitialProperties({{QStringLiteral("feed"), QVariant::fromValue(&analyzer)}});
	engine.load(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
	int checks = 0;
	bool passed = !engine.rootObjects().isEmpty();
	++checks;
	if (passed) {
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
		wait(400);
		auto* content = window->contentItem();
		const auto check = [&](bool condition) { ++checks; passed = passed && condition; };
		auto* view = find(content, "plotView");
		check(view && view->property("drawnCurves").toInt() == 2);
		auto* ground = find(content, "plotGround");
		check(ground != nullptr);
		const QImage image = window->grabWindow();
		// The window is a plain one (white); the plot's ground is dark.
		const QColor corner = image.pixelColor(2, image.height() - 3);
		check(corner.lightness() < 90);
		int curve = 0;
		if (view) {
			const auto origin = view->mapToScene(QPointF());
			for (int y = int(origin.y()); y < int(origin.y() + view->height()); ++y)
				for (int x = int(origin.x()); x < int(origin.x() + view->width()); ++x) {
					const QColor pixel = image.pixelColor(x, y);
					curve += std::abs(pixel.red() - 0x58) + std::abs(pixel.green() - 0xa6) + std::abs(pixel.blue() - 0xff) < 40;
				}
		}
		check(curve > 30);
		check(!analyzer.canAdd());
	}
	std::printf("Own plot package checks=%d passed=%d warnings=%d\n", checks, passed && warnings == 0 ? 1 : 0, warnings);
	return passed && warnings == 0 ? 0 : 1;
}

#include "OwnPlot.moc"
