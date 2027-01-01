# Recordings of a device's values: one SQLite file, exact values, a bounded writer
# and a bounded reader (DQ-1e). No SDK, no QML, and a target of its own, so a program
# without recordings links no SQL. Qt Core and Qt SQL. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Sql)
telemetry_ux_layer(recording EXPORT TelemetryUXRecordingTargets HEADERS_TO Telemetry/Recording
    SOURCES Telemetry/Recording/LocalPath.cpp Telemetry/Recording/RecordingStore.cpp Telemetry/Recording/RecordingHistory.cpp
            Telemetry/Recording/RecordingTable.cpp Telemetry/Recording/RecordingTable.hpp Telemetry/Recording/RecordingSql.hpp
            Telemetry/Recording/RecordingThreads.cpp Telemetry/Recording/RecordingThreads.hpp
    HEADERS Telemetry/Recording/LocalPath.hpp Telemetry/Recording/RecordingStore.hpp Telemetry/Recording/RecordingPace.hpp Telemetry/Recording/RecordingHistory.hpp
    LINKS Qt6::Core Qt6::Sql)
