// What the checks of Details and the Batch over a real session share
// (KeptDetails.cpp, DetailsPlaces.cpp): a check that ends its scenario and says
// its line, the panel's items by name, the wait for a window to be calm, and the
// runner - every scenario runs by itself and says its name, so one run tells all
// that fail; a name as the argument runs that one alone, and --list says the
// names, for a runner that gives each a process of its own. MIT.
#ifndef TELEMETRY_TESTS_PANEL_CHECKS_HPP
#define TELEMETRY_TESTS_PANEL_CHECKS_HPP
#pragma once
#include <Telemetry/UX/DynamicModels.hpp>
#include <QtCore/QAbstractItemModel>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QTimer>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <cstdio>
#include <functional>
#include <utility>
#include <vector>

namespace checks {
inline unsigned count = 0, warnings = 0;

struct Failed {};

inline void check(bool ok, int line, const char* what)
{
	++count;
	if (!ok) {
		std::printf("  line %d: %s\n", line, what);
		throw Failed{};
	}
}
#define CHECK(...) ::checks::check(bool(__VA_ARGS__), __LINE__, #__VA_ARGS__)

inline void messages(QtMsgType type, const QMessageLogContext&, const QString& text)
{
	// Qt's own words about its animation timer off screen, on a busy machine
	// (tests/device_files/panel.cpp has the same case).
	const bool driver = text == QStringLiteral("QUnifiedTimer::stopAnimationDriver: driver is not running");
	if (!driver && type != QtDebugMsg && type != QtInfoMsg)
		++warnings;
	std::fprintf(stderr, "Qt: %s\n", qPrintable(text));
}

inline bool await(const std::function<bool()>& done, int milliseconds = 10000)
{
	QElapsedTimer deadline;
	deadline.start();
	while (!done() && deadline.elapsed() < milliseconds)
		QTest::qWait(5);
	return done();
}

// What a change sets off in a window is over: the turns of the event loop and the
// frames that lay it out. Counted, not timed: a busy machine takes longer for
// them, and a quiet one waits for nothing.
inline void calm(QQuickWindow* window)
{
	for (int frame = 0; frame < 4; ++frame) {
		QEventLoop turns;
		QObject::connect(window, &QQuickWindow::frameSwapped, &turns, &QEventLoop::quit);
		QTimer::singleShot(500, &turns, &QEventLoop::quit); // a window that draws nothing now
		window->update();
		turns.exec();
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	}
}

inline QModelIndex endpoint(const QAbstractItemModel* model, const QString& path, const QModelIndex& parent = {})
{
	for (int row = 0; row < model->rowCount(parent); ++row) {
		const auto index = model->index(row, 0, parent);
		if (index.data(telemetry::ux::EndpointModel::IsEndpointRole).toBool() && index.data(telemetry::ux::EndpointModel::PathRole).toString() == path)
			return index;
		if (const auto below = endpoint(model, path, index); below.isValid())
			return below;
	}
	return {};
}

inline QQuickItem* visual(QQuickItem* parent, const char* name)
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
inline void collect(QQuickItem* item, QStringList& out)
{
	if (!item || !item->isVisible())
		return;
	if (const auto text = item->property("text"); text.typeId() == QMetaType::QString && !text.toString().isEmpty())
		out << text.toString();
	for (auto* child : item->childItems())
		collect(child, out);
}

inline int run(const char* suite, const QString& only, const std::vector<std::pair<const char*, void (*)()>>& scenarios)
{
	if (only == QStringLiteral("--list")) {
		for (const auto& [name, scenario] : scenarios)
			std::printf("%s\n", name);
		return 0;
	}
	// A run that is ended from outside has told how far it came.
	std::setvbuf(stdout, nullptr, _IONBF, 0);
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
	}
	QTest::qWait(50);
	std::printf("%s checks=%u warnings=%u scenarios=%d failed=%d\n", suite, count, warnings, ran, failed);
	return ran > 0 && failed == 0 && warnings == 0 ? 0 : 1;
}
} // namespace checks

#endif
