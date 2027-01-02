# A device's values: what a path is on it, a reading and a write by their bits, the
# device's range and statuses in words, and the list that polls many of them. Over any
# admitted Workbench: no network and no session of its own. Qt Core. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core)
if(NOT TARGET Telemetry::workbench)
    find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS workbench)
endif()
telemetry_ux_layer(values EXPORT TelemetryUXValuesTargets HEADERS_TO Telemetry/UX
    SOURCES Telemetry/UX/DynamicWatchlist.cpp Telemetry/UX/PathValue.cpp Telemetry/UX/ReadPortions.cpp
            Telemetry/UX/RunQuestion.cpp Telemetry/UX/RunQuestion.hpp Telemetry/UX/SchemaText.cpp Telemetry/UX/StatusWords.cpp Telemetry/UX/WatchFormat.cpp
            Telemetry/UX/WatchLeaves.cpp Telemetry/UX/WatchlistModel.cpp
    HEADERS Telemetry/UX/DynamicWatchlist.hpp Telemetry/UX/PathValue.hpp Telemetry/UX/ReadPortions.hpp
            Telemetry/UX/ScalarEditor.hpp Telemetry/UX/ScalarEditorMetadata.hpp Telemetry/UX/SchemaText.hpp
            Telemetry/UX/StatusWords.hpp Telemetry/UX/ValueLimitsWords.hpp Telemetry/UX/WatchFormat.hpp
            Telemetry/UX/WatchLeaves.hpp Telemetry/UX/WatchlistModel.hpp Telemetry/UX/WorkbenchTypes.hpp
    LINKS TelemetryUX::core Telemetry::workbench)
