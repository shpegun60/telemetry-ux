/*
 * @file Program.cpp
 * @brief The panels' style, and a program's first window or a window that says why it is not there.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 */
#include "Program.hpp"
#include <QtCore/QCoreApplication>
#include <QtCore/QList>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QWindow>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlError>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>

namespace telemetry::ux {
namespace {
QString said(const char* text)
{
	return QCoreApplication::translate("Program", text);
}

// "Main.qml, line 33: Type TelemetryPlott unavailable", the file as the project has it.
QString placed(const QQmlError& error, QString module)
{
	auto file = error.url().isLocalFile() ? error.url().toLocalFile() : error.url().path();
	const auto root = QStringLiteral("/qt/qml/%1/").arg(module.replace(QLatin1Char('.'), QLatin1Char('/')));
	if (const auto at = file.indexOf(root); at >= 0)
		file.remove(0, at + root.size());
	const auto why = error.description().trimmed();
	if (file.isEmpty())
		return why;
	return error.line() > 0 ? said("%1, line %2: %3").arg(file).arg(error.line()).arg(why) : file + QStringLiteral(": ") + why;
}

// Qt Quick alone: what is wrong may be the style, or a module that was not deployed.
constexpr char reasonWindow[] = R"(
import QtQuick
Window {
    id: window
    required property string heading
    required property string reason
    width: 760; height: 420; visible: true
    title: Application.name
    color: "#11151c"
    Flickable {
        id: view
        anchors { fill: parent; margins: 16 }
        contentWidth: width
        contentHeight: column.height
        Column {
            id: column
            width: view.width
            spacing: 12
            Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: window.heading; color: "#e0a84a"; font.pointSize: 13 }
            TextEdit {
                objectName: "reason"
                width: parent.width
                readOnly: true
                selectByMouse: true
                focus: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                text: window.reason
                color: "#e8edf5"
                selectionColor: "#215a68"
                font.pointSize: 11
            }
        }
    }
}
)";

bool tell(QQmlApplicationEngine& engine, const QString& heading, const QString& reason)
{
	QQmlComponent component(&engine);
	component.setData(reasonWindow, QUrl(QStringLiteral("qrc:/telemetry/ux/Reason.qml")));
	auto* made = component.createWithInitialProperties({{QStringLiteral("heading"), heading}, {QStringLiteral("reason"), reason}});
	auto* window = qobject_cast<QQuickWindow*>(made);
	if (!window) {
		delete made;
		return false;
	}
	made->setParent(&engine);
	// Closed, the program ends as one that failed: a script that began it sees that.
	QGuiApplication::setQuitOnLastWindowClosed(false);
	QObject::connect(window, &QQuickWindow::closing, qApp, [] { QCoreApplication::exit(1); });
	return true;
}
} // namespace

void useTelemetryStyle()
{
	QQuickStyle::setStyle(QStringLiteral("TelemetryDark"));
	QQuickStyle::setFallbackStyle(QStringLiteral("Basic"));
}

bool showWindow(QQmlApplicationEngine& engine, const QString& module, const QString& type)
{
	QStringList reasons;
	const auto before = engine.rootObjects().size();
	{
		// The engine writes them into the log itself.
		QObject heard;
		QObject::connect(&engine, &QQmlEngine::warnings, &heard, [&](const QList<QQmlError>& errors) {
			for (const auto& error : errors)
				reasons.append(placed(error, module));
		});
		engine.loadFromModule(module, type);
	}
	const auto objects = engine.rootObjects();
	auto* made = objects.size() > before ? objects.constLast() : nullptr;
	if (auto* window = qobject_cast<QWindow*>(made)) {
		if (!window->isVisible())
			window->show();
		return true;
	}
	const auto file = type + QStringLiteral(".qml");
	if (made && !qobject_cast<QQuickItem*>(made))
		return true;
	if (made) {
		reasons = {said("Its outermost element is no window. Put it into a TelemetryWindow { }.")};
		qCritical("%s: %s", qPrintable(file), qPrintable(reasons.constFirst()));
	}
	return tell(engine, said("The window could not be made from %1").arg(file), reasons.join(QStringLiteral("\n\n")));
}

} // namespace telemetry::ux
