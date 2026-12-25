# The panels, their style and what a program declares in QML: Qt Quick, over the layers
# beside this directory. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Qml Quick QuickControls2)
if(TELEMETRY_UX_BUILD_CANVAS_PAINTER)
    find_package(Qt6 6.12 QUIET COMPONENTS CanvasPainter)
    if(NOT TARGET Qt6::CanvasPainter)
        message(FATAL_ERROR "The graphics card draws the curves of Telemetry UX's plots with Qt Canvas Painter, and this "
            "Qt has it not. Add it with Qt's Maintenance Tool (Qt 6.12, Additional Libraries), or build Telemetry UX "
            "without it: -DTELEMETRY_UX_BUILD_CANVAS_PAINTER=OFF. The processor draws the curves then.")
    endif()
endif()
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
