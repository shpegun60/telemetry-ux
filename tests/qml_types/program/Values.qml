// Uses every value of the thermostat that a firmware of Devices.hpp changes: the build has to name
// these lines, and only for what the window says it names. Nobody shows it. MIT.
import QtQuick
import Telemetry

Item {
    id: values
    required property TelemetrySession session
    TelemetryField { session: values.session; path: "room/Temperature" }
    TelemetryField { session: values.session; path: "room/Limit" }
    TelemetryField { session: values.session; path: "room/Humidity" }
    TelemetryField { session: values.session; path: "room/Level" }
    TelemetryField { session: values.session; path: "room/Settings.target" }
    property string whole: "room/Settings"
    TelemetryField { session: values.session; path: "system/Uptime" }
    TelemetryCommand { session: values.session; path: "system/Restart" }
}
