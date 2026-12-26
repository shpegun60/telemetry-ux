// A device with a value of every kind that a window can be made for, and what a program did to it counted. MIT.
#ifndef TELEMETRY_TESTS_QT_DEVICE_MADE_KINDS_HPP
#define TELEMETRY_TESTS_QT_DEVICE_MADE_KINDS_HPP
#pragma once
#include <telemetry/Device.hpp>
#include <array>
#include <cstdint>
#include <functional>

namespace kinds {
// Writes that came, and whether the device says no to them.
inline int writes = 0;
inline bool refuses = false;

enum class Mode : std::uint8_t { Off, Speed, Torque };
enum class Phase : std::int16_t { Idle = 1, Ramp = 2, Hold = 5 };
struct Limits {
	float low = 1, high = 9;
};
struct Tuning {
	float kp = 0.5F;
	bool on = true;
	std::int32_t limit = 40;
	Limits limits;
	std::array<float, 3> taps{};
};

template<class T, int which>
struct Value {
	static inline T now{};
	static T get() noexcept
	{
		return now;
	}
	static telemetry::WriteResult set(T asked) noexcept
	{
		++writes;
		if (refuses)
			return telemetry::WriteResult::InvalidValue;
		now = asked;
		return telemetry::WriteResult::Applied;
	}
};
inline telemetry::CommandResult restart() noexcept
{
	return telemetry::CommandResult::Executed;
}
struct Number {
	float value;
};
inline Number twice(const Number& asked) noexcept
{
	return {2 * asked.value};
}
inline std::array<float, 128> samples{};
inline std::array<std::array<std::int16_t, 4>, 2> table{};

using Speed = Value<float, 0>;
using Target = Value<float, 1>;
using Gain = Value<float, 2>;
using Offset = Value<float, 3>;
using Poles = Value<std::uint8_t, 4>;
using Total = Value<std::uint64_t, 5>;
using Chosen = Value<Mode, 6>;
using Enabled = Value<bool, 7>;
using Temperature = Value<float, 8>;
using Ramp = Value<Phase, 9>;
using Ready = Value<bool, 10>;
using Pid = Value<Tuning, 11>;
using Voltage = Value<double, 12>;
using Turns = Value<std::int32_t, 13>;
using Trim = Value<float, 14>;
using Setpoint = Value<float, 15>;
using HeatingLimit = Value<float, 16>;
using PumpLimit = Value<float, 17>;

// What the device is before a program comes.
inline void begin() noexcept
{
	Speed::now = 899.5987F;
	Target::now = 900;
	Gain::now = 0.9F;
	Offset::now = 0.1F;
	Poles::now = 9;
	Total::now = 12345678901234567890ULL;
	Chosen::now = Mode::Speed;
	Enabled::now = true;
	Temperature::now = 38.24371F;
	Ramp::now = Phase::Ramp;
	Ready::now = true;
	Pid::now = {};
	Pid::now.kp = 1.5F;
	Voltage::now = 0.012345678;
	Turns::now = -7;
	Trim::now = 1;
	Setpoint::now = 20;
	HeatingLimit::now = 25;
	PumpLimit::now = 3;
	writes = 0;
	refuses = false;
}
} // namespace kinds

template<>
struct telemetry::reflection::TypeReflection<kinds::Tuning> {
	static constexpr auto name = telemetry::reflection::typeName("Tuning");
	static constexpr auto limits = telemetry::memberLimits(telemetry::range("kp", 0.0, 2.0), telemetry::step("kp", 0.25), telemetry::unit("kp", "V/V"));
};

namespace kinds {
#define KINDS_VALUE(name) telemetry::field(name, std::cref(Speed::now)).unit("A")
#define KINDS_BANK(name) \
	telemetry::group(name, KINDS_VALUE("CurrentA"), KINDS_VALUE("CurrentB"), KINDS_VALUE("CurrentC"), KINDS_VALUE("CurrentN"), telemetry::field("Turns", std::cref(Turns::now)), \
	                 telemetry::field("Mode", std::cref(Chosen::now)), telemetry::field("Voltage", std::cref(Voltage::now)).unit("V").range(0, 0.1), \
	                 telemetry::field("Ready", std::cref(Ready::now)))
#define KINDS_MOTOR(degrees) \
	telemetry::group("motor", telemetry::field<&Speed::get>("Speed").unit("rpm"), telemetry::field<&Target::get, &Target::set>("Target").unit("rpm").range(0, 3000).step(10), \
	                 telemetry::field<&Gain::get, &Gain::set>("Gain").range(0, 1).step(0.1F), telemetry::field<&Offset::get, &Offset::set>("Offset").unit("V"), \
	                 telemetry::field<&Poles::get, &Poles::set>("Poles").range(1, 12), telemetry::field<&Total::get, &Total::set>("Total"), \
	                 telemetry::field<&Chosen::get, &Chosen::set>("Mode"), telemetry::field<&Enabled::get, &Enabled::set>("Enabled"), \
	                 telemetry::field<&Temperature::get>("Temperature").unit(degrees).range(-40, 125), telemetry::field<&Ramp::get, &Ramp::set>("Ramp"), \
	                 telemetry::field<&Speed::get>("Position").unit("\u00b0"), telemetry::field<&Trim::get, &Trim::set>("Trim").range(-5, 5))
#define KINDS_REST \
	telemetry::group("state", telemetry::field<&Ready::get>("Ready"), telemetry::field<&Chosen::get>("Mode"), telemetry::field<&Ramp::get>("Phase"), \
	                 telemetry::field<&Total::get>("Total"), telemetry::field<&Voltage::get>("Voltage").unit("V")), \
	    telemetry::group("pid", telemetry::field<&Pid::get, &Pid::set>("Config"), telemetry::field<&Pid::get>("Shown")), \
	    telemetry::group("signals", telemetry::field("Samples", std::cref(samples)).unit("V"), telemetry::field("Table", std::cref(table)), telemetry::field<&Voltage::get>("Level").unit("V")), \
	    telemetry::group("\u043c\u0435\u0440\u0435\u0436\u0430", telemetry::field<&Voltage::get>("\u041d\u0430\u043f\u0440\u0443\u0433\u0430").unit("\u0412")), \
	    telemetry::group("Heating", telemetry::field<&Setpoint::get, &Setpoint::set>("Setpoint").unit("\u00b0C").range(5, 30).step(0.5F), \
	                     telemetry::field<&HeatingLimit::get, &HeatingLimit::set>("limit").unit("\u00b0C").range(5, 30).step(0.5F)), \
	    telemetry::group("pump", telemetry::field<&PumpLimit::get, &PumpLimit::set>("limit").unit("bar").range(0, 10).step(0.5F)), \
	    telemetry::group("bank", KINDS_BANK("first"), KINDS_BANK("second"), KINDS_BANK("third"), KINDS_BANK("fourth"), KINDS_BANK("fifth"), KINDS_BANK("sixth")), \
	    telemetry::group("system", telemetry::command<&restart>("Restart"), telemetry::command<&restart>("ResetFaults"), telemetry::service<&twice>("Twice"))
inline constexpr telemetry::Model device{KINDS_MOTOR("\u00b0C"), KINDS_REST};
// Its next firmware: one unit is another.
inline constexpr telemetry::Model next{KINDS_MOTOR("K"), KINDS_REST};
} // namespace kinds
#endif
