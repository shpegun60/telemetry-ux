# Recordings of a device's values: one SQLite file, exact values, a bounded writer
# and a bounded reader (DQ-1e). QtCore and QtSql only - no SDK, no QML - and a target
# of its own, so a program without recordings links no SQL. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Sql)
include(GNUInstallDirs)
add_library(telemetry_ux_recording STATIC
    Telemetry/Recording/LocalPath.cpp Telemetry/Recording/LocalPath.hpp
    Telemetry/Recording/RecordingStore.cpp Telemetry/Recording/RecordingStore.hpp
    Telemetry/Recording/RecordingHistory.cpp Telemetry/Recording/RecordingHistory.hpp)
add_library(TelemetryUX::recording ALIAS telemetry_ux_recording)
set_target_properties(telemetry_ux_recording PROPERTIES EXPORT_NAME recording AUTOMOC ON)
target_compile_features(telemetry_ux_recording PUBLIC cxx_std_20)
target_include_directories(telemetry_ux_recording PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(telemetry_ux_recording PUBLIC Qt6::Core Qt6::Sql)
install(TARGETS telemetry_ux_recording EXPORT TelemetryUXRecordingTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(EXPORT TelemetryUXRecordingTargets NAMESPACE TelemetryUX::
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/TelemetryUX")
install(FILES Telemetry/Recording/LocalPath.hpp Telemetry/Recording/RecordingStore.hpp
    Telemetry/Recording/RecordingHistory.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Telemetry/Recording")
