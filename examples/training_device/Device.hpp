// A device: its data, and what Telemetry shows of it. Nothing here knows of a
// computer or a network; a firmware takes this file as it is. MIT.
#pragma once
#include <resource/Resource.hpp>
#include <telemetry/Device.hpp>
#include <array>
#include <cstring>
#include <functional>
#include <span>

struct Thermostat {
	float temperature = 18;
	float limit = 21.5F;
	float uptime = 0;
	float night = 18; // what the room falls to; no Field has it, the settings file does

	// The device's own work, called every 0.1 s: the room warms up to the limit.
	void step() noexcept
	{
		uptime += 0.1F;
		const float towards = temperature < limit ? limit : night;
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

// The settings as a text, for whoever would rather change a file. What comes is collected, and counts once the last piece of it is
// there and all of it makes sense: a write that is cut in the middle leaves the old settings whole. The first piece begins anew, and
// every other has to begin where the one before it ended, so nothing is put together of two writings. Only two programs that write at
// the same moment, in turns and in pieces of one size, cannot be told apart, for a piece does not say whose it is.
class SettingsFile {
public:
	resource::FileSize size() const noexcept { return coming_.size(); }

	resource::ReadResult read(resource::Cursor at, resource::Output into) const noexcept
	{
		if (at == 0)
			said_ = text(thermostat.limit, thermostat.night);
		return resource::BytesFile(std::as_bytes(std::span(said_))).read(at, into);
	}

	resource::WriteResult write(resource::Cursor at, resource::Input piece, bool last) noexcept
	{
		if ((at != 0 && at != next_) || piece.size() > coming_.size() - at)
			return {resource::Status::InvalidCursor, at};
		std::memcpy(coming_.data() + at, piece.data(), piece.size());
		next_ = last ? 0 : at + piece.size();
		if (last && (at + piece.size() != coming_.size() || !take()))
			return {resource::Status::InvalidData, at};
		return {resource::Status::Ok, at + piece.size(), static_cast<std::uint32_t>(piece.size()), last};
	}

private:
	using Text = std::array<char, 35>;
	static constexpr std::size_t limitAt = 17, nightAt = 29, digits = 5;

	// "05.00" for 5: always as long, for a write cannot change the length of a file.
	static Text text(float limit, float night) noexcept
	{
		Text out;
		std::memcpy(out.data(), "name,value\nlimit,00.00\nnight,00.00\n", out.size());
		const auto put = [&out](std::size_t at, float value) {
			const int hundredths = static_cast<int>(value * 100 + 0.5F);
			out[at] = static_cast<char>('0' + hundredths / 1000);
			out[at + 1] = static_cast<char>('0' + hundredths / 100 % 10);
			out[at + 3] = static_cast<char>('0' + hundredths / 10 % 10);
			out[at + 4] = static_cast<char>('0' + hundredths % 10);
		};
		put(limitAt, limit);
		put(nightAt, night);
		return out;
	}

	float number(std::size_t at) const noexcept
	{
		return static_cast<float>((coming_[at] - '0') * 1000 + (coming_[at + 1] - '0') * 100 + (coming_[at + 3] - '0') * 10 + (coming_[at + 4] - '0')) / 100;
	}

	// Two numbers that it takes, in the very words in which it says them. One that stands there as it is said now is no change: the
	// value may have more digits than the file, and what is only read and written back leaves it as it is.
	bool take() noexcept
	{
		const float limit = number(limitAt), night = number(nightAt);
		if (Thermostat::accept(limit) != telemetry::WriteResult::Applied || Thermostat::accept(night) != telemetry::WriteResult::Applied ||
		    text(limit, night) != coming_)
			return false;
		const Text now = text(thermostat.limit, thermostat.night);
		const auto other = [&](std::size_t at) { return std::memcmp(now.data() + at, coming_.data() + at, digits) != 0; };
		if (other(limitAt))
			thermostat.limit = limit;
		if (other(nightAt))
			thermostat.night = night;
		return true;
	}

	mutable Text said_{};
	Text coming_{};
	resource::Cursor next_ = 0; // where the next piece has to begin
};

inline SettingsFile settings;

// What is served, under which names. std::cref: read-only. The unit and the range
// are what the device says of a number; what it takes is accept()'s to decide.
inline constexpr telemetry::Model model{
    telemetry::group("room",
                     telemetry::field("Temperature", std::cref(thermostat.temperature)).unit("\u00b0C"),
                     telemetry::field("Limit", thermostat.limit, &Thermostat::accept).unit("\u00b0C").range(5, 30)),
    telemetry::group("system",
                     telemetry::field("Uptime", std::cref(thermostat.uptime)).unit("s"),
                     telemetry::command<&Thermostat::restart>("Restart", thermostat))};
