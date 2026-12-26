// A drag from the Device tree as a platform delivers it to a window, sent as
// events: nothing reaches the desktop. MIT.
#ifndef TELEMETRY_TESTS_DRAGS_HPP
#define TELEMETRY_TESTS_DRAGS_HPP
#pragma once
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QMimeData>
#include <QtGui/QDrag>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <functional>

namespace drags {
inline bool waitFor(const std::function<bool()>& ready)
{
	QElapsedTimer clock;
	clock.start();
	while (!ready() && clock.elapsed() < 5000)
		QTest::qWait(5);
	return ready();
}
inline QQuickItem* find(QQuickItem* root, const QString& name)
{
	if (!root)
		return nullptr;
	if (root->objectName() == name)
		return root;
	for (auto* child : root->childItems())
		if (auto* found = find(child, name))
			return found;
	return nullptr;
}
inline QVariantMap item(const char* kind, const char* path)
{
	return {{QStringLiteral("kind"), QString::fromLatin1(kind)}, {QStringLiteral("path"), QString::fromLatin1(path)}};
}
// The tree's picks, as it carries them.
inline QMimeData* payload(const QVariantList& items)
{
	auto* data = new QMimeData;
	QJsonArray list;
	QStringList written;
	for (const auto& entry : items) {
		list.append(QJsonObject::fromVariantMap(entry.toMap()));
		written << entry.toMap().value(QStringLiteral("path")).toString();
	}
	const QJsonObject object{{QStringLiteral("from"), QStringLiteral("device")}, {QStringLiteral("items"), list},
	                         {QStringLiteral("paths"), QJsonArray::fromStringList(written)}};
	data->setData(QStringLiteral("application/x-telemetry-paths"), QJsonDocument(object).toJson(QJsonDocument::Compact));
	data->setText(written.join(QLatin1Char('\n')));
	return data;
}
inline QPoint centre(QQuickItem* item)
{
	return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}
inline void enter(QQuickWindow* window, QPoint at, QMimeData* data)
{
	QDragEnterEvent entered(QPointF(at), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
	QCoreApplication::sendEvent(window, &entered);
	QDragMoveEvent moved(QPointF(at), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
	QCoreApplication::sendEvent(window, &moved);
	QTest::qWait(60);
}
inline bool drop(QQuickWindow* window, QPoint at, QMimeData* data)
{
	QDropEvent dropped(QPointF(at), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
	QCoreApplication::sendEvent(window, &dropped);
	QTest::qWait(60);
	// The window forgets this drag; the next one enters afresh.
	QDragLeaveEvent left;
	QCoreApplication::sendEvent(window, &left);
	QTest::qWait(30);
	return dropped.isAccepted();
}
inline void leave(QQuickWindow* window)
{
	QDragLeaveEvent left;
	QCoreApplication::sendEvent(window, &left);
	QTest::qWait(30);
}
} // namespace drags
#endif
