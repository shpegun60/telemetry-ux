// Typed C++ of the program, there once the types are: two structs written whole, in braces. With another member in the
// place of one, or with one more, it still compiles, and the build has to name this place. Nobody calls it. MIT.
#include <typescheck/Device.hpp>
// Of the one with one more the compiler itself warns with -Wextra, which most programs are built without.
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

void tune(telemetry::integration::qt::ConnectionSession& session)
{
	const typescheck::Device device(session);
	device.room.Tuning.write(&session, {2.0F, 0.5F, 0.0F}, [](const auto&) {});
	device.room.Ramp.write(&session, {1.0F, 2.0F, 3.0F}, [](const auto&) {});
}
