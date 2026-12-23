// A window's button lies over a panel and is pressed by a hand that is not
// quite still: the button gets its click, and the rows or titles under the
// window neither start a drag nor select. Pointer handlers see a press through
// a popup, a modal one too, so what drags by the mouse must not take the press
// from the button. Qt test events only. MIT.
#pragma once

#include <QtCore/QTimer>
#include <QtGui/QDrag>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <cstdio>
#include <memory>

namespace press_under {
// Whether the button of a popup over `under` was clicked, by a press at the
// middle of `under` that moved 16 px each way before it was let go. Both kinds of
// popup: a dialog's (modal) and a menu's or a list's.
inline bool clicked(QQuickWindow* window, QQuickItem* under, bool modal)
{
	auto* engine = qmlEngine(under);
	for (auto* up = under; up && !engine; up = up->parentItem())
		engine = qmlEngine(up);
	if (!window || !engine)
		return false;
	QQmlComponent component(engine);
	component.setData("import QtQuick\nimport QtQuick.Controls\n"
	                  "Popup {\n"
	                  "    property int clicks: 0\n"
	                  "    width: 160; height: 80; padding: 0\n"
	                  "    closePolicy: Popup.NoAutoClose\n"
	                  "    enter: null; exit: null\n"
	                  "    contentItem: Button { text: \"OK\"; onClicked: ++clicks }\n"
	                  "}\n", QUrl());
	std::unique_ptr<QObject> popup(component.create());
	if (!popup) {
		std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
		return false;
	}
	const QPoint at = under->mapToScene(QPointF(under->width() / 2, under->height() / 2)).toPoint();
	popup->setProperty("parent", QVariant::fromValue(window->contentItem()));
	popup->setProperty("modal", modal);
	popup->setProperty("x", at.x() - 60);
	popup->setProperty("y", at.y() - 40);
	QMetaObject::invokeMethod(popup.get(), "open");
	if (!QTest::qWaitFor([&] { return popup->property("opened").toBool(); }, 2000))
		return false;
	QTest::qWait(60);
	// A row that does start its drag would wait for the drop for ever.
	QTimer giveUp;
	QObject::connect(&giveUp, &QTimer::timeout, window, [] { QDrag::cancel(); });
	giveUp.start(300);
	QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, at);
	for (int step = 1; step <= 4; ++step)
		QTest::mouseMove(window, at + QPoint(4 * step, 4 * step), 10);
	QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, at + QPoint(16, 16), 10);
	QTest::qWait(60);
	const bool got = popup->property("clicks").toInt() == 1;
	QMetaObject::invokeMethod(popup.get(), "close");
	(void)QTest::qWaitFor([&] { return !popup->property("visible").toBool(); }, 2000);
	if (!got)
		std::fprintf(stderr, "the %s popup's button over %s lost its click\n", modal ? "modal" : "plain",
		             qPrintable(under->objectName()));
	return got;
}
inline bool clicked(QQuickWindow* window, QQuickItem* under)
{
	const bool dialog = clicked(window, under, true);
	return clicked(window, under, false) && dialog;
}
} // namespace press_under
