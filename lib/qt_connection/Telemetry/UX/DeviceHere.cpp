// MIT.
#include "DeviceHere.hpp"
#include <integration/qt/ConnectionSession.hpp>

namespace telemetry::ux {
DeviceSaid deviceHere(const integration::qt::ConnectionSession& session)
{
	using Identity = integration::qt::ConnectionSession::IdentityState;
	return {.id = session.deviceId(), .name = session.deviceName(), .reading = session.identityState() == Identity::Reading,
	        .keeps = session.keepsName()};
}
} // namespace telemetry::ux
