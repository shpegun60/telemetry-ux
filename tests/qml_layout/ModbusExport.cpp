// ModbusExportDialog over a Modbus map that is no provider's (UX-4a): a test
// backend deriving from the ModbusMap facet alone - no provider, no session, no
// protocol - drives the dialog through its typed `modbusMap` property: the
// count, the summary, the file name, the export with its scope, file and
// format, a map that changes under the open dialog, and the property's type
// held (a QObject that is no facet is refused). No window input is injected.
// MIT.
#include "../support/PanelFakes.hpp"
#include "Telemetry/UX/QmlTypes.hpp"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QTest>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace ux = telemetry::ux;

namespace {
int checks = 0, warnings = 0;
void check(bool condition, const char* expression, int line)
{
	++checks;
	if (!condition)
		throw std::runtime_error(std::string(expression) + " (line " + std::to_string(line) + ")");
}
#define CHECK(x) check(bool(x), #x, __LINE__)
void settle()
{
	QCoreApplication::processEvents();
	QTest::qWait(40);
	QCoreApplication::processEvents();
}
QString textOf(QObject* root, const char* name)
{
	auto* item = root->findChild<QObject*>(QString::fromLatin1(name));
	return item ? item->property("text").toString() : QStringLiteral("<missing>");
}
} // namespace

int main(int argc, char** argv)
{
	QGuiApplication app(argc, argv);
	QQuickStyle::setStyle(QStringLiteral("Basic"));
	ux::registerQmlTypes();
	qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& text) {
		if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
			++warnings;
		std::fprintf(stderr, "%s\n", qPrintable(text));
	});
	try {
		ux::fakes::FakeModbusMap map({QStringLiteral("device/Config.Gain"), QStringLiteral("device/Config.Offset"),
		                              QStringLiteral("measure/Voltage")});
		QQmlApplicationEngine engine;
		engine.rootContext()->setContextProperty(QStringLiteral("fixtureMap"), &map);
		engine.load(QUrl(QStringLiteral("qrc:/ModbusExport.qml")));
		CHECK(!engine.rootObjects().isEmpty());
		auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
		CHECK(window);
		auto* dialog = window->property("dialog").value<QObject*>();
		CHECK(dialog);
		settle();

		// The typed property holds the test backend, and the dialog counts from it.
		CHECK(dialog->property("modbusMap").value<QObject*>() == &map);
		CHECK(dialog->property("usable").toBool());
		CHECK(dialog->property("values").toInt() == 3);
		CHECK(QMetaObject::invokeMethod(dialog, "exportTo", Q_ARG(QVariant, QStringLiteral("device"))));
		settle();
		CHECK(dialog->property("opened").toBool() && dialog->property("scope").toString() == QStringLiteral("device"));
		CHECK(dialog->property("values").toInt() == 2);
		CHECK(textOf(dialog, "modbusExportSummary") == QStringLiteral("2 values \u00b7 fake map"));

		// The export asks the backend for the dialog's scope, the file and the format.
		dialog->setProperty("format", QStringLiteral("csv"));
		const QUrl file = QUrl::fromLocalFile(QDir::temp().filePath(QStringLiteral("fake-modbus.csv")));
		QVariant saved;
		CHECK(QMetaObject::invokeMethod(dialog, "save", Q_RETURN_ARG(QVariant, saved), Q_ARG(QVariant, file)));
		CHECK(saved.toMap().value(QStringLiteral("saved")).toBool());
		CHECK(map.asked() == (QStringList{QStringLiteral("device"), file.toString(), QStringLiteral("csv")}));
		CHECK(dialog->property("outcome").toString() ==
		      QStringLiteral("Saved 2 values to %1.").arg(file.toLocalFile()));

		// A map that changes under the open dialog is followed: unreadable serves nothing.
		map.set(QStringLiteral("unreadable"), QStringLiteral("a fake problem"));
		settle();
		CHECK(dialog->property("values").toInt() == 0);
		CHECK(textOf(dialog, "modbusExportSummary") == QStringLiteral("The device's Modbus map serves nothing here."));
		map.set(QStringLiteral("known"));
		settle();
		CHECK(dialog->property("values").toInt() == 2);

		// The property's type is held: an object that is no facet is refused, null clears.
		QObject stranger;
		CHECK(!dialog->setProperty("modbusMap", QVariant::fromValue<QObject*>(&stranger)));
		CHECK(dialog->property("modbusMap").value<QObject*>() == &map);
		CHECK(dialog->setProperty("modbusMap", QVariant::fromValue<ux::ModbusMap*>(nullptr)));
		CHECK(!dialog->property("usable").toBool() && dialog->property("values").toInt() == 0);
		CHECK(QMetaObject::invokeMethod(dialog, "save", Q_RETURN_ARG(QVariant, saved), Q_ARG(QVariant, file)));
		CHECK(!saved.toMap().value(QStringLiteral("saved")).toBool());
		CHECK(dialog->property("outcome").toString() == QStringLiteral("There is no device to export from."));
		QMetaObject::invokeMethod(dialog, "close");
		settle();
	} catch (const std::exception& error) {
		std::fprintf(stderr, "FAILED: %s\n", error.what());
		return 1;
	}
	std::printf("Modbus export checks=%d warnings=%d\n", checks, warnings);
	return warnings == 0 ? 0 : 1;
}
