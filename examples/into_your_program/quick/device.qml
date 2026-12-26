    TelemetrySession {
        id: device
        host: "127.0.0.1"; port: 5577
        autoConnect: true
        reconnectInterval: 2000 // gone, it is looked for again
    }
    TelemetryField { id: temperature; session: device; path: "room/Temperature" }
