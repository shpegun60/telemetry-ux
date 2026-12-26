/*
 * @file Listeners.cpp
 * @brief Whether anybody hears a signal.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "Listeners.hpp"
#include <QtCore/QMetaMethod>
#include <QtQml/qqmlinfo.h>

namespace telemetry::ux {
namespace {
// Qt answers this only to the object's own class. Counted, not asked with
// isSignalConnected(): that keeps one bit for every 64th signal of an object
// QML listens to, and never clears it.
struct Ask : QObject {
	static int count(const QObject& object, const QMetaMethod& signal)
	{
		return (object.*(&Ask::receivers))(('2' + signal.methodSignature()).constData()); // as SIGNAL() writes it
	}
};
} // namespace

bool Listeners::any(const QObject* object, const QString& signal) const
{
	if (!object)
		return false;
	const auto name = signal.toUtf8();
	const auto* type = object->metaObject();
	for (int at = type->methodCount() - 1; at >= 0; --at)
		if (const auto method = type->method(at); method.methodType() == QMetaMethod::Signal && method.name() == name)
			return Ask::count(*object, method) > 0;
	return false;
}

void Listeners::warn(const QObject* object, const QString& words) const
{
	qmlWarning(object).noquote() << words;
}
} // namespace telemetry::ux
