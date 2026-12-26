// Typed C++ of the program, there once the types are: a struct written whole, in braces. With another member in the
// place of one it still compiles, and the build has to name this place. Nobody calls it. MIT.
#include <typescheck/Device.hpp>

void tune(telemetry::integration::qt::ConnectionSession& session)
{
	const typescheck::Device device(session);
	device.room.Tuning.write(&session, {2.0F, 0.5F, 0.0F}, [](const auto&) {});
}
