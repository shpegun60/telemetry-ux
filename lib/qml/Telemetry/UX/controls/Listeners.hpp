/*
 * @file Listeners.hpp
 * @brief Whether anybody hears a signal, for an action that only a host can carry out.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * A panel that asks its host for something - to show an array as a picture -
 * offers that only where a host listens: an item that does nothing is worse
 * than none. Asked when a menu opens; it tells no changes. May still change.
 */
#ifndef TELEMETRY_UX_LISTENERS_HPP
#define TELEMETRY_UX_LISTENERS_HPP
#pragma once
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtQml/qqmlregistration.h>

namespace telemetry::ux {
class Listeners : public QObject {
	Q_OBJECT
	QML_ELEMENT
	QML_SINGLETON
public:
	using QObject::QObject;
	// A handler in QML (onArrayPictureRequested), Connections, or a connect() in C++.
	Q_INVOKABLE bool any(const QObject* object, const QString& signal) const;
};
} // namespace telemetry::ux
#endif
