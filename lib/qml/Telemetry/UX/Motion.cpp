/*
 * @file Motion.cpp
 * @brief Whether the interface moves: Windows' "Animation effects", or the host's choice.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "Motion.hpp"
#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QCoreApplication>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace telemetry::ux {
namespace {
// Windows' "Animation effects" (Settings > Accessibility > Visual effects):
// off asks applications not to animate. Qt 6.12 has no such hint of its own.
bool systemAnimationsOff()
{
#ifdef Q_OS_WIN
	BOOL animate = TRUE;
	if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0))
		return animate == FALSE;
#endif
	return false;
}
} // namespace

// The system says a setting changed: read it again.
struct Motion::Filter final : QAbstractNativeEventFilter {
	explicit Filter(Motion* owner) : owner(owner) {}
	bool nativeEventFilter(const QByteArray& type, void* message, qintptr*) override
	{
#ifdef Q_OS_WIN
		if (message && type.startsWith("windows_") && static_cast<const MSG*>(message)->message == WM_SETTINGCHANGE)
			owner->refresh();
#else
		Q_UNUSED(type);
		Q_UNUSED(message);
#endif
		return false;
	}
	Motion* owner;
};

Motion::Motion(QObject* parent) : QObject(parent), system_(systemAnimationsOff())
{
#ifdef Q_OS_WIN
	if (auto* app = QCoreApplication::instance()) {
		filter_ = std::make_unique<Filter>(this);
		app->installNativeEventFilter(filter_.get());
	}
#endif
}

Motion::~Motion()
{
	if (filter_)
		if (auto* app = QCoreApplication::instance())
			app->removeNativeEventFilter(filter_.get());
}

bool Motion::reduced() const noexcept
{
	return override_ < 0 ? system_ : override_ == 1;
}

void Motion::setReduced(bool reduced)
{
	const int next = reduced ? 1 : 0;
	if (override_ == next)
		return;
	override_ = next;
	Q_EMIT reducedChanged();
}

void Motion::resetReduced()
{
	if (override_ < 0)
		return;
	override_ = -1;
	Q_EMIT reducedChanged();
}

bool Motion::systemReduced() const noexcept
{
	return system_;
}

bool Motion::overridden() const noexcept
{
	return override_ >= 0;
}

void Motion::refresh()
{
	const bool now = systemAnimationsOff();
	if (now == system_)
		return;
	system_ = now;
	Q_EMIT reducedChanged();
}

int Motion::refusalSerial() const noexcept
{
	return refusalSerial_;
}

QPointF Motion::refusalPoint() const noexcept
{
	return refusalPoint_;
}

QObject* Motion::refusalWindow() const noexcept
{
	return refusalWindow_;
}

QObject* Motion::dragWindow() const noexcept
{
	return dragWindow_;
}

void Motion::setDragWindow(QObject* window)
{
	if (dragWindow_ == window)
		return;
	dragWindow_ = window;
	Q_EMIT dragChanged();
}

void Motion::noteRefusal(QPointF point, QObject* window)
{
	refusalPoint_ = point;
	refusalWindow_ = window;
	++refusalSerial_;
	Q_EMIT refusalChanged();
}
} // namespace telemetry::ux
