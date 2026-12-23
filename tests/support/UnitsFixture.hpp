// A device whose values declare units and ranges (DE-2): the emulator's
// control/Scale and device/Config, open ends, exact numbers and an array. MIT.
#pragma once
#include "DynamicFixture.hpp"

namespace units_fixture {
struct Config {
	float Gain = 1;
	bool Enabled = true;
	std::uint32_t SamplePeriodMs = 1000;
};
// Ranges open at one end, or at both: the type's own extremes.
struct Edges {
	std::int16_t below = 0;
	std::int16_t above = 0;
	std::uint16_t plain = 0;
	std::uint16_t from = 5;
	std::uint16_t whole = 0;
};
// Numbers a text must bring back to the same bits.
struct Exact {
	double sum = 0.1 + 0.2;
	float tenth = 0.1f;
	std::uint64_t big = (std::uint64_t{1} << 53) + 1;
	double nothing = std::numeric_limits<double>::quiet_NaN();
	std::uint64_t most = UINT64_MAX;
	std::int64_t least = INT64_MIN;
};
struct Calibration {
	float Offset = 0.2f;
	std::array<float, 8> Gains{1, 1, 1.5f, 1, 1, 0.98f, 1, 1};
	std::array<float, 2> Limits{0, 1.2f};
};
// A range as wide as the type says nothing.
struct Whole {
	std::int32_t any = 7;
};
struct Request {
	float value = 0;
	float factor = 1;
};
struct Reply {
	float result = 0;
};
struct Measure {
	std::uint8_t Channel = 0;
	std::uint16_t Samples = 1;
};
} // namespace units_fixture

template<>
struct telemetry::reflection::TypeReflection<units_fixture::Config> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::unit("Gain", "V/V"), telemetry::range("Gain", 0, 10), telemetry::unit("SamplePeriodMs", "ms"),
	    telemetry::range("SamplePeriodMs", 1, 60000));
};
template<>
struct telemetry::reflection::TypeReflection<units_fixture::Edges> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::range("below", std::numeric_limits<std::int16_t>::min(), std::int16_t{300}),
	    telemetry::range("above", std::int16_t{0}, std::numeric_limits<std::int16_t>::max()),
	    telemetry::range("plain", 0, 300),
	    telemetry::range("from", std::uint16_t{5}, std::numeric_limits<std::uint16_t>::max()),
	    telemetry::range("whole", std::uint16_t{0}, std::numeric_limits<std::uint16_t>::max()));
};
template<>
struct telemetry::reflection::TypeReflection<units_fixture::Calibration> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::unit("Offset", "V"), telemetry::range("Offset", -5, 5), telemetry::unit("Gains", "V/V"),
	    telemetry::range("Gains", 0, 10), telemetry::step("Gains", 0.5), telemetry::unit("Limits", "V"),
	    telemetry::range("Limits", 0, 300));
};
template<>
struct telemetry::reflection::TypeReflection<units_fixture::Whole> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::range(
	    "any", std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max()));
};
template<>
struct telemetry::reflection::TypeReflection<units_fixture::Request> {
	static constexpr auto limits =
	    telemetry::memberLimits(telemetry::unit("value", "V"), telemetry::unit("factor", "V/V"));
};
template<>
struct telemetry::reflection::TypeReflection<units_fixture::Reply> {
	static constexpr auto limits =
	    telemetry::memberLimits(telemetry::unit("result", "V"), telemetry::range("result", 0, 300));
};
template<>
struct telemetry::reflection::TypeReflection<units_fixture::Measure> {
	static constexpr auto limits = telemetry::memberLimits(telemetry::range("Channel", 0, 3),
	                                                       telemetry::range("Samples", 1, 4096));
};

namespace units_fixture {
struct Device {
	Config config{};
	Edges edges{};
	Exact exact{};
	Calibration calibration{};
	Whole whole{};

	Config readConfig() noexcept { return config; }
	telemetry::WriteResult writeConfig(const Config& value) noexcept
	{
		config = value;
		return telemetry::WriteResult::Applied;
	}
	Edges readEdges() noexcept { return edges; }
	Exact readExact() noexcept { return exact; }
	telemetry::WriteResult writeExact(const Exact& value) noexcept
	{
		exact = value;
		return telemetry::WriteResult::Applied;
	}
	Calibration readCalibration() noexcept { return calibration; }
	telemetry::WriteResult writeCalibration(const Calibration& value) noexcept
	{
		calibration = value;
		return telemetry::WriteResult::Applied;
	}
	Whole readWhole() noexcept { return whole; }
	telemetry::ServiceResult<Reply> scale(const Request& request) noexcept
	{
		return telemetry::ServiceResult<Reply>::success({request.value * request.factor});
	}
	telemetry::CommandResult measure(const Measure&) noexcept { return telemetry::CommandResult::Executed; }
};

inline Device device;
inline constexpr telemetry::Model model{
    telemetry::group("device", telemetry::field<&Device::readConfig, &Device::writeConfig>("Config", device),
                     telemetry::field<&Device::readEdges>("Edges", device),
                     telemetry::field<&Device::readExact, &Device::writeExact>("Exact", device),
                     telemetry::field<&Device::readCalibration, &Device::writeCalibration>("Calibration", device),
                     telemetry::field<&Device::readWhole>("Whole", device)),
    telemetry::group("control", telemetry::service<&Device::scale>("Scale", device)),
    telemetry::group("actions", telemetry::command<&Device::measure>("Measure", device))};
inline constexpr telemetry::descriptor::Descriptor descriptor{model};
inline constexpr auto descriptorBytes = telemetry::descriptor::packDescriptor<descriptor>();
} // namespace units_fixture
