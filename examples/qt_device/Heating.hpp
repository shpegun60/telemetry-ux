// A class of your own in C++, used in Main.qml. It asks the device by names.
#pragma once
#include <Telemetry/TelemetrySession.hpp>
#include <QtCore/QPointer>
#include <QtQml/qqmlregistration.h>

class Heating : public QObject {
	Q_OBJECT
	QML_ELEMENT
	Q_PROPERTY(telemetry::ux::TelemetrySession* session MEMBER session NOTIFY sessionChanged REQUIRED)
	Q_PROPERTY(QString said MEMBER said NOTIFY saidChanged)
public:
	// Half a degree more: read, change, write.
	Q_INVOKABLE void warmer();
signals:
	void sessionChanged();
	void saidChanged();
private:
	void say(const QString& text) { said = text; emit saidChanged(); }
	QPointer<telemetry::ux::TelemetrySession> session;
	QString said;
};
