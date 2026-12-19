# The panels, their style and what a program declares in QML: Qt Quick, over the layers
# beside this directory. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Qml Quick QuickControls2 CanvasPainter)
qt_standard_project_setup(REQUIRES 6.12)

add_subdirectory(Telemetry/UX)
add_subdirectory(TelemetryDark)
if(TELEMETRY_UX_BUILD_QT_CONNECTION)
    add_subdirectory(Telemetry)
endif()
if(TELEMETRY_UX_BUILD_SERIAL)
    add_subdirectory(Telemetry/Serial)
endif()
if(TELEMETRY_UX_BUILD_QML_RECORDING)
    add_subdirectory(Telemetry/Recording)
endif()
install(EXPORT TelemetryUXTargets NAMESPACE TelemetryUX::
    DESTINATION "${_telemetry_ux_package_dir}")
