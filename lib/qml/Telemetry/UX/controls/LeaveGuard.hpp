/*
 * @file LeaveGuard.hpp
 * @brief Before a window of the program closes, or the program ends: whether it may.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * leaving() comes before the window's own onClosing. A handler that has a
 * question first says hold(): nothing of the program hears of it then, and
 * what it does in onClosing is done once, when the window really closes. go()
 * asks for the same again. Qt.exit() is not held: it asks nobody. May still
 * change.
 */
#ifndef TELEMETRY_UX_LEAVE_GUARD_HPP
#define TELEMETRY_UX_LEAVE_GUARD_HPP
#pragma once
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtQml/qqmlregistration.h>
#include <QtQuick/QQuickWindow>

namespace telemetry::ux {
class LeaveGuard : public QObject {
	Q_OBJECT
	QML_ELEMENT
	// There may be something to hold it for. False looks at nothing.
	Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
public:
	using QObject::QObject;

	bool active() const noexcept { return active_; }
	void setActive(bool active);
	// In a handler of leaving(): not now.
	Q_INVOKABLE void hold();
	// What was held last, once more: leaving() comes again.
	Q_INVOKABLE void go();

Q_SIGNALS:
	void activeChanged();
	// The window closes; `ends`, that the program ends by it, for it is its last one, or by Qt.quit(). Then `window` is the one that has the keys, or
	// any that is open; null without one.
	void leaving(QQuickWindow* window, bool ends);

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	bool active_ = false, held_ = false, quits_ = false;
	QPointer<QQuickWindow> window_;
};
} // namespace telemetry::ux
#endif
