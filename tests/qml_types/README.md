# A program for only one firmware of its device

What [any firmware, or only one](../../doc/YourDeviceIn15Minutes.md#any-firmware-or-only-one) promises, over the installed packages.
No board, no window on the desktop, nothing of this computer's settings.

```sh
python3 -B tests/qml_types/run.py --build-dir /tmp/qml-types \
  --sdk-prefix /path/to/sdk --ux-prefix /path/to/ux --qt-prefix /path/to/qt
```

The SDK prefix needs `qt_connection` and `qt_device_server`, the UX prefix `TELEMETRY_UX_BUILD_QT_CONNECTION` and
`TELEMETRY_UX_BUILD_RECORDING`.

[`program`](program/main.cpp) is a project as a person has it, with the check inside. [`run.py`](run.py) copies it and takes it through its
life: built for any firmware; the description put in and nothing else, and no other file is another afterwards; refused; the new
description saved by the program itself, which changes that one file; built again. Then a Release, and a program for two devices.
[`Devices.hpp`](program/Devices.hpp) is a thermostat in five firmwares and a pump, behind a port that counts what a program asks for.

| Scenario | It holds |
| --- | --- |
| `none` | for any firmware nothing is refused; types the program has not are a mistake of its own, said once and not tried again |
| `lost` | a program that was built with types and has none, since its linker left them out: it connects to nothing and says why |
| `refused` | fields, a plot, an array, a recording, a polling Watchlist, pushes, writes, calls and `reconnectInterval` all at work, and the firmware changed under them: one connection, no request of a value at the device; what every element says; the right firmware back |
| `rows` | each kind of change with its name, its weight and the SDK's own line, first what breaks the code; a refusal is past once the next connection is asked for, and its words with it; `types: ""` |
| `others`, `undescribed` | another product, a device without a name, one without a description |
| `in-bar`, `alone` | what stands in the window before Save, once each and nowhere that there is no device; the keyboard; with the bar and without |
| `over` | a session over the program's own connection |
| `widths` | from 280 to 1,600 px, for one change, nine, sixteen and another product: no word cut, nothing over anything else, each column under its heading |
| `plain` | readable in a plain window on a light desktop |
| `life` | whoever hears of a refusal ends the session, closes it or connects again |
| `save-fails` | a read-only file, a project that was moved: why, with the old file as it was; then it is saved |
| `save`, `updated` | one file replaced, what to do next; connected again before the build; built again the new firmware works and the old one is refused |
| `release` | no Save, no path of the project in the program, and what a person can do |
| `two`, `unsaid` | each session its own description; none said, a wrong one |
| `another` | `types` said anew between `open()` and the refusal, and between the refusal and Save: what is compared, shown and written stays the description the connection began with, over the program's own connection too |
| `table` | long orders of a struct's members: two lines, and the whole where one points; a member that is new or gone says before which it stands, and warns where those after it have moved |

After `save` the build has to do what the window said of each change: name the places, with file and line, for those of which "the build shows
where", and print nothing for the others. [`Values.qml`](program/Values.qml) uses every value that changes, [`Typed.cpp`](program/Typed.cpp) writes two structs
whole, one that has one member for another and one that has one more.

`TELEMETRY_SHOTS=<folder>` keeps the pictures.
