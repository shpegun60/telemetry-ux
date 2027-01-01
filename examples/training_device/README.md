# A device to connect to

A thermostat that runs on your computer until there is a board: what the window of
[your device in 15 minutes](../../doc/YourDeviceIn15Minutes.md) connects to.
It is built with the libraries and lies in their folder, `C:/Telemetry/training-device` for one. It answers on port 5577 of this computer, or
on the port given as its argument; with 0 it takes a free one and says which. `training-device 5577 next` is the same
thermostat with its next firmware, where the limit is in kelvin: for trying
[a program that works with only one firmware](../../doc/YourDeviceIn15Minutes.md#any-firmware-or-only-one).

| File | |
| --- | --- |
| [`Device.hpp`](Device.hpp) | the device: its data, its rules, what is served under which names. Nothing in it knows of a computer; a firmware takes it as it is |
| [`device.cpp`](device.cpp) | the device run on this computer |

## How it is written

The data are plain structs:

```cpp
struct Thermostat {
	float temperature = 18;
	float limit = 21.5F;
```

What is served, and under which names, is one table: groups, and in them values, Commands and Services. That gives the paths
`room/Temperature`, `room/Limit`, `system/Uptime` and `system/Restart`.

```cpp
inline constexpr telemetry::Model model{
    telemetry::group("room",
                     telemetry::field("Temperature", std::cref(thermostat.temperature)).unit("\u00b0C"),
                     telemetry::field("Limit", thermostat.limit, &Thermostat::accept).unit("\u00b0C").range(5, 30)),
    telemetry::group("system",
                     telemetry::field("Uptime", std::cref(thermostat.uptime)).unit("s"),
                     telemetry::command<&Thermostat::restart>("Restart", thermostat))};
```

`std::cref` makes a value read-only. The unit and the range are what the device *says*, for every window that shows it. What it
*takes* is its own decision, whoever writes:

```cpp
	static telemetry::WriteResult accept(const float& asked) noexcept
	{
		return asked >= 5 && asked <= 30 ? telemetry::WriteResult::Applied : telemetry::WriteResult::InvalidValue;
	}
```

A new value is a member and a line in the table. A window finds it when it connects again; nothing is written twice.

## A file that may be written

`/cfg/settings.csv` is the limit, and what the room falls to at night, as a text. `SettingsFile` writes it out when it is read, and takes it
when it is written: what comes is collected, and counts once the last piece of it is there.

```cpp
		if ((at != 0 && at != next_) || piece.size() > coming_.size() - at)
			return {resource::Status::InvalidCursor, at};
		std::memcpy(coming_.data() + at, piece.data(), piece.size());
		next_ = last ? 0 : at + piece.size();
		if (last && (at + piece.size() != coming_.size() || !take()))
			return {resource::Status::InvalidData, at};
		return {resource::Status::Ok, at + piece.size(), static_cast<std::uint32_t>(piece.size()), last};
```

So a write that is cut in the middle leaves the old settings whole, and never half of each: a first piece begins anew, and every other has to begin
where the one before it ended. And a number that stands in the file as the device says it is no change: the limit may be 21.537, the file says 21.54, and who
reads the file and writes it back leaves 21.537. A file too large for a second buffer is written where it stands; then a window says after a cut that it may be part old, part new. One that is to outlive the power has `save()` as well, which a window calls after
each write: [how a firmware offers a file](https://github.com/shpegun60/telemetry-sdk/blob/main/doc/user/Resources.md).

[`descriptor.bin`](descriptor.bin) is what this device says of itself. The creator makes [a program from a device's own
values](../../doc/ProjectStarter.md#made-for-your-own-device) with it when no other device is named;
[`tests/qt_device/made.py`](../../tests/qt_device/made.py) holds it to `Device.hpp`.

## Then the board

`Device.hpp` goes into the firmware: it includes the SDK's `<telemetry/Device.hpp>` and nothing of a computer's. In the place of
`device.cpp` the firmware's TCP task hands what it receives to the same `tcp::DeviceServer` and sends what it answers
([the SDK's TCP server](https://github.com/shpegun60/telemetry-sdk/blob/main/lib/integration/tcp/README.md)); for a serial port,
the SDK's NUCLEO example shows it whole.

## One of your own on this computer

Copy this folder to a place of your own. A value more is two lines in `Device.hpp`: a member of `Thermostat`,

```cpp
	float humidity = 41;
```

and its line in the table, here in the group `room`:

```cpp
	                 telemetry::field("Humidity", thermostat.humidity).unit("%"),
```

Then, in the copy, and on Windows in a Command Prompt [with the compiler, `cmake`, `ninja` and Qt on its `PATH`](../../doc/YourDeviceIn15Minutes.md#a-command-prompt-that-knows-qt):

```sh
cmake -B build -G Ninja "-DCMAKE_PREFIX_PATH=C:/Telemetry/sdk;C:/Qt/6.12.0/mingw_64"
cmake --build build
```

`C:/Telemetry` is where the libraries are, and the other folder is your Qt kit. Start it with a port, `build\training-device 5577` (`build/training-device 5577` on Linux), and
it says "The thermostat answers on 127.0.0.1:5577". In the window connect to host `127.0.0.1` and that port, and `room/Humidity` is in the Device tree.

Several devices on this computer have a port each. Give each an ID of its own too, and a name, in `device.cpp` (`identity.set("T-0001", "Thermostat", …)`): two with the same ID are one
and the same device to a window.
