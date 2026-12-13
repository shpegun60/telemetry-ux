// Your device: its data, and what Telemetry shows of it. Nothing here knows of
// a computer or a network; a firmware takes this file as it is. MIT.
#pragma once
#include <telemetry/Device.hpp>
#include <cstdint>
#include <functional>

enum class Mode : std::uint8_t { Off, Heating, Cooling };

struct Settings {
	float target = 21.5F;
	Mode mode = Mode::Heating;
};

// What the device says of its numbers: every panel and widget shows it, and
// refuses a value past the range before it is sent. It guards nothing here: a
// device checks what it is given itself, below.
template<>
struct telemetry::reflection::TypeReflection<Settings> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::unit("target", "\u00b0C"), telemetry::range("target", 5, 30));
};

struct Thermostat {
	float temperature = 18;
	float uptime = 0;
	Settings settings;

	// The device's own work, called every 0.1 s.
	void step() noexcept
	{
		uptime += 0.1F;
		const bool works = settings.mode == Mode::Heating ? temperature < settings.target
		                   : settings.mode == Mode::Cooling && temperature > settings.target;
		const float towards = works ? settings.target : 18.0F;
		temperature += (towards - temperature) * 0.02F;
	}

	// Asked before Settings are taken, whoever sends them. A value that is no
	// number passes no comparison, so it is refused too.
	static telemetry::WriteResult accept(const Settings& asked) noexcept
	{
		const bool sensible = asked.target >= 5 && asked.target <= 30 && asked.mode <= Mode::Cooling;
		return sensible ? telemetry::WriteResult::Applied : telemetry::WriteResult::InvalidValue;
	}

	telemetry::CommandResult restart() noexcept
	{
		uptime = 0;
		return telemetry::CommandResult::Executed;
	}
};

inline Thermostat thermostat;

// What is served, under which names. std::cref: read-only.
inline constexpr telemetry::Model model{
    telemetry::group("room",
                     telemetry::field("Temperature", std::cref(thermostat.temperature)).unit("\u00b0C"),
                     telemetry::field("Settings", thermostat.settings, &Thermostat::accept)),
    telemetry::group("system",
                     telemetry::field("Uptime", std::cref(thermostat.uptime)).unit("s"),
                     telemetry::command<&Thermostat::restart>("Restart", thermostat))};
