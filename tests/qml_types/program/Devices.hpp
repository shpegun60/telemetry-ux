// A thermostat in several firmwares, a pump, and a port that counts what a program asks of the
// one behind it: whatever is of a value, apart from the files a connection begins with. MIT.
#ifndef TELEMETRY_TESTS_QML_TYPES_DEVICES_HPP
#define TELEMETRY_TESTS_QML_TYPES_DEVICES_HPP
#pragma once
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QByteArray>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <span>
#include <string_view>

namespace house {
struct Settings {
	float target;
	std::uint8_t mode;
};
struct Tuning {
	float p, i, d;
};
// As many members, one of them another.
struct Retuned {
	float p, i, f;
};
struct Ramp {
	float up, hold, down;
};
// One more before the second: {up, hold, down} in braces goes into up, start and hold.
struct Longer {
	float up, start, hold, down;
};
// The same members the other way round.
struct Turned {
	std::uint8_t mode;
	float target;
};

inline float temperature = 21.5F, limit = 22, humidity = 40, uptime = 5;
inline std::int32_t wholeLevel = 1;
inline std::uint8_t level = 1;
inline Settings settings{20, 1};
inline Turned turned{1, 20};
inline Tuning tuning{2, 0.5F, 0};
inline Retuned retuned{2, 0.5F, 0};
inline Ramp ramp{1, 2, 3};
inline Longer longer{1, 0, 2, 3};
inline std::array<float, 16> wave{};
// How often a value was read, changed or a Command executed, whichever way it was asked.
inline unsigned reads = 0, writes = 0, calls = 0;

inline float readTemperature() noexcept
{
	++reads;
	return temperature;
}
inline float readLimit() noexcept
{
	++reads;
	return limit;
}
inline telemetry::WriteResult writeLimit(float next) noexcept
{
	++writes;
	limit = next;
	return telemetry::WriteResult::Applied;
}
inline telemetry::CommandResult restart() noexcept
{
	++calls;
	return telemetry::CommandResult::Executed;
}
} // namespace house

template<>
struct telemetry::reflection::TypeReflection<house::Settings> {
	static constexpr auto name = telemetry::reflection::typeName("Settings");
};
template<>
struct telemetry::reflection::TypeReflection<house::Tuning> {
	static constexpr auto name = telemetry::reflection::typeName("Tuning");
};
template<>
struct telemetry::reflection::TypeReflection<house::Retuned> {
	static constexpr auto name = telemetry::reflection::typeName("Tuning");
};
template<>
struct telemetry::reflection::TypeReflection<house::Ramp> {
	static constexpr auto name = telemetry::reflection::typeName("Ramp");
};
template<>
struct telemetry::reflection::TypeReflection<house::Longer> {
	static constexpr auto name = telemetry::reflection::typeName("Ramp");
};
template<>
struct telemetry::reflection::TypeReflection<house::Turned> {
	static constexpr auto name = telemetry::reflection::typeName("Settings");
};

#define HOUSE_LIMIT telemetry::field<&house::readLimit, &house::writeLimit>("Limit")
#define HOUSE_TEMPERATURE(name) telemetry::field<&house::readTemperature>(name).unit("\u00b0C")
#define HOUSE_HUMIDITY telemetry::field("Humidity", house::humidity).unit("%").range(0, 100)
#define HOUSE_SYSTEM telemetry::group("system", telemetry::field("Uptime", std::cref(house::uptime)).unit("s"), telemetry::command<&house::restart>("Restart"))
#define HOUSE_SYSTEM_ASKING \
	telemetry::group("system", telemetry::field("Uptime", std::cref(house::uptime)).unit("s"), telemetry::command<&house::restart>("Restart").ask("The heating is off for a minute."))
#define HOUSE_ZONE(name, degrees) \
	telemetry::group(name, telemetry::field("Air", std::cref(house::temperature)).unit(degrees), telemetry::field("Floor", std::cref(house::temperature)).unit(degrees), \
	                 telemetry::field("Wall", std::cref(house::temperature)).unit(degrees), telemetry::field("Window", std::cref(house::temperature)).unit(degrees))
#define HOUSE_ZONES(degrees) \
	telemetry::group("zones", HOUSE_ZONE("kitchen", degrees), HOUSE_ZONE("hall", degrees), HOUSE_ZONE("bedroom", degrees), HOUSE_ZONE("workshop", degrees))
#define HOUSE_ROOM_REST \
	telemetry::field("Level", house::level), telemetry::field("Settings", house::settings), telemetry::field("Wave", std::cref(house::wave)), telemetry::field("Tuning", house::tuning), \
	    telemetry::field("Ramp", house::ramp)
#define HOUSE_ROOM_MIXED \
	HOUSE_TEMPERATURE("AirTemperature"), HOUSE_LIMIT.unit("K").range(278, 303), HOUSE_HUMIDITY.step(0.5).defaultValue(50.0F).decimals(1), telemetry::field("Level", house::wholeLevel), \
	    telemetry::field("Settings", std::cref(house::turned)), telemetry::field("Wave", std::cref(house::wave))

namespace house {
// The firmware the types are made from.
inline constexpr telemetry::Model right{
    telemetry::group("room", HOUSE_TEMPERATURE("Temperature"), HOUSE_LIMIT.unit("\u00b0C").range(5, 30), HOUSE_HUMIDITY.step(1).defaultValue(40.0F), HOUSE_ROOM_REST),
    HOUSE_ZONES("\u00b0C"), HOUSE_SYSTEM};
// The same names and types; the limit is in kelvin.
inline constexpr telemetry::Model kelvin{
    telemetry::group("room", HOUSE_TEMPERATURE("Temperature"), HOUSE_LIMIT.unit("K").range(278, 303), HOUSE_HUMIDITY.step(1).defaultValue(40.0F), HOUSE_ROOM_REST),
    HOUSE_ZONES("\u00b0C"), HOUSE_SYSTEM};
// A change of every kind: the unit and the range of one, the step, the default and the decimals of another, one with
// another name, one with another type, one that is only read now, a struct turned round, a Command that asks.
inline constexpr telemetry::Model mixed{
    telemetry::group("room", HOUSE_ROOM_MIXED, telemetry::field("Tuning", house::tuning), telemetry::field("Ramp", house::ramp)), HOUSE_ZONES("\u00b0C"), HOUSE_SYSTEM_ASKING};
// The same, and a struct that has one member for another, and one with one more in its middle.
inline constexpr telemetry::Model members{
    telemetry::group("room", HOUSE_ROOM_MIXED, telemetry::field("Tuning", house::retuned), telemetry::field("Ramp", house::longer)), HOUSE_ZONES("\u00b0C"), HOUSE_SYSTEM_ASKING};
// Sixteen values in another unit.
inline constexpr telemetry::Model many{
    telemetry::group("room", HOUSE_TEMPERATURE("Temperature"), HOUSE_LIMIT.unit("\u00b0C").range(5, 30), HOUSE_HUMIDITY.step(1).defaultValue(40.0F), HOUSE_ROOM_REST),
    HOUSE_ZONES("K"), HOUSE_SYSTEM};
// Another product.
inline constexpr telemetry::Model pump{
    telemetry::group("pump", telemetry::field("Pressure", std::cref(temperature)).unit("bar"), telemetry::field("Speed", std::cref(uptime)).unit("rpm"),
                     telemetry::command<&restart>("Start"))};
} // namespace house

template<const auto& model>
QByteArray describe()
{
	const std::span<const std::byte> bytes{telemetry::integration::tcp::DeviceServer<model>::packedDescriptor};
	return {reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())};
}

// Who the device says it is.
struct Self {
	std::string_view name = "Thermostat, kitchen", model = "TH1", firmware = "1.4.0";
};

// The device of a model behind a port of this computer's, counting.
template<const auto& model>
class House {
public:
	resource::telemetry::v3::IdentityFile identity;
	telemetry::integration::tcp::DeviceServer<model, {.files = 1, .pushFields = 8}> server{resource::file(telemetry::protocol::identity::path, identity)};
	unsigned connections = 0;
	// Requests of values, by whatever way they are asked: frames, the file of values, a subscription.
	unsigned values = 0;
	telemetry::integration::qt::DeviceListener listener{*this};

	explicit House(Self self = {}, quint16 port = 0)
	{
		if (!self.name.empty() || !self.model.empty() || !self.firmware.empty())
			(void)identity.set("TH-0042", self.name, self.model, self.firmware);
		if (!listener.listen(port))
			std::abort();
	}
	int port() const { return int(listener.port()); }

	void accept()
	{
		++connections;
		server.accept();
	}
	telemetry::integration::tcp::FeedResult receive(std::span<const std::byte> bytes)
	{
		if (bytes.size() > 4 && std::memcmp(bytes.data(), "TEQ1", 4) == 0) {
			++values;
		} else if (bytes.size() >= 5) {
			std::uint32_t index = 0;
			std::memcpy(&index, bytes.data() + 1, 4);
			const auto operation = std::to_integer<unsigned>(bytes[0]);
			const std::string_view path = operation > 1 ? server.files().path(index) : std::string_view{};
			constexpr unsigned write = 4;
			values += path == "/telemetry/values.bin" || (operation == write && path == "/telemetry/subscribe.bin");
		}
		return server.receive(bytes);
	}
	std::span<const std::byte> outgoing(std::uint32_t nowMs, bool writable) { return server.outgoing(nowMs, writable); }
	void sent() { server.sent(); }
	void close() { server.close(); }
	bool closed() const { return server.closed(); }
};
#endif
