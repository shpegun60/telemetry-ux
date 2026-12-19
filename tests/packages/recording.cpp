// A recording's engine, with no device, no SDK and no window. MIT.
#include <Telemetry/Recording/LocalPath.hpp>
#include <Telemetry/Recording/RecordingStore.hpp>
#include <QtCore/QCoreApplication>
#include <cstdio>

int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	telemetry::recording::RecordingStore store;
	const bool good = telemetry::recording::databaseName(QStringLiteral("pump.sqlite")) &&
	                  !telemetry::recording::databaseName(QStringLiteral("../pump.sqlite")) &&
	                  store.progress().state == telemetry::recording::RecordingStore::State::Idle;
	std::puts(good ? "recording works" : "recording does not work");
	return good ? 0 : 1;
}
