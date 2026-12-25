// A device: its data, and what Telemetry shows of it. Nothing here knows of a
// computer or a network; a firmware takes this file as it is. MIT.
#pragma once
#include <telemetry/Device.hpp>
#include <functional>

struct Thermostat {
	float temperature = 18;
	float limit = 21.5F;
	float uptime = 0;

	// The device's own work, called every 0.1 s: the room warms up to the limit.
	void step() noexcept
	{
		uptime += 0.1F;
		const float towards = temperature < limit ? limit : 18.0F;
		temperature += (towards - temperature) * 0.02F;
	}

	// Asked before a new limit is taken, whoever sends it. A value that is no
	// number passes no comparison, so it is refused too.
	static telemetry::WriteResult accept(const float& asked) noexcept
	{
		return asked >= 5 && asked <= 30 ? telemetry::WriteResult::Applied : telemetry::WriteResult::InvalidValue;
	}

	telemetry::CommandResult restart() noexcept
	{
		uptime = 0;
		return telemetry::CommandResult::Executed;
	}
};

inline Thermostat thermostat;

// What is served, under which names. std::cref: read-only. The unit and the range
// are what the device says of a number; what it takes is accept()'s to decide.
inline constexpr telemetry::Model model{
    telemetry::group("room",
                     telemetry::field("Temperature", std::cref(thermostat.temperature)).unit("\u00b0C"),
                     telemetry::field("Limit", thermostat.limit, &Thermostat::accept).unit("\u00b0C").range(5, 30)),
    telemetry::group("system",
                     telemetry::field("Uptime", std::cref(thermostat.uptime)).unit("s"),
                     telemetry::command<&Thermostat::restart>("Restart", thermostat))};
