/*
 * @file LeaveGuard.cpp
 * @brief Before a window of the program closes, or the program ends: whether it may.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "LeaveGuard.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtGui/QGuiApplication>
#include <algorithm>
#include <utility>

namespace telemetry::ux {
namespace {
// As Qt counts them: a window that belongs to another one keeps no program.
bool keeps(const QWindow& window)
{
	return window.isVisible() && window.isTopLevel() && !window.transientParent() && window.type() != Qt::ToolTip;
}

bool isLast(const QWindow& closing)
{
	if (!QGuiApplication::quitOnLastWindowClosed() || !keeps(closing))
		return false;
	const auto all = QGuiApplication::topLevelWindows();
	return std::none_of(all.cbegin(), all.cend(), [&](const QWindow* each) { return each != &closing && keeps(*each); });
}

// Where a person is asked: in the window with the keys, or the one that a menu there belongs to; else in any that is open.
QQuickWindow* inFront()
{
	for (auto* at = QGuiApplication::focusWindow(); at; at = at->transientParent())
		if (auto* window = qobject_cast<QQuickWindow*>(at); window && at->type() != Qt::Popup)
			return window;
	QQuickWindow* open = nullptr;
	const auto all = QGuiApplication::topLevelWindows();
	for (auto* each : all)
		if (auto* window = qobject_cast<QQuickWindow*>(each); window && window->isVisible() && window->type() != Qt::Popup && (!open || (!keeps(*open) && keeps(*window))))
			open = window;
	return open;
}
} // namespace

void LeaveGuard::setActive(bool active)
{
	if (active == active_)
		return;
	active_ = active;
	if (active)
		QCoreApplication::instance()->installEventFilter(this);
	else
		QCoreApplication::instance()->removeEventFilter(this);
	Q_EMIT activeChanged();
}

void LeaveGuard::hold()
{
	held_ = true;
}

void LeaveGuard::go()
{
	// The window may go in it, and this with it.
	if (std::exchange(quits_, false))
		QCoreApplication::quit();
	else if (const auto window = std::exchange(window_, {}))
		window->close();
}

bool LeaveGuard::eventFilter(QObject* watched, QEvent* event)
{
	const bool quits = event->type() == QEvent::Quit && watched == QCoreApplication::instance();
	if (!quits && event->type() != QEvent::Close)
		return false;
	auto* window = quits ? inFront() : qobject_cast<QQuickWindow*>(watched);
	if (!quits && (!window || !window->isVisible() || window->type() == Qt::Popup || window->type() == Qt::ToolTip))
		return false;
	const QPointer<LeaveGuard> alive(this);
	const QPointer<QQuickWindow> closing(window);
	held_ = false;
	Q_EMIT leaving(window, quits || isLast(*window));
	if (!alive || !std::exchange(held_, false))
		return false;
	quits_ = quits;
	window_ = closing;
	event->ignore();
	return true;
}
} // namespace telemetry::ux
