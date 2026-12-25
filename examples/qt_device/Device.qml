// The connection to the device, one for the whole program: `Device` in every QML file.
pragma Singleton
import Telemetry

TelemetrySession {
    allowChanges: true
    reconnectInterval: 2000
}
