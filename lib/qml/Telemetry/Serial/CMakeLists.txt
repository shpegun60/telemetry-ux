# "import Telemetry.Serial": a device behind a serial port, for a TelemetrySession, over
# the SDK's SerialTransport. A program that does not import it links no Qt SerialPort
# and needs no COBS. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS SerialPort)
if(NOT TARGET Telemetry::qt_serial_transport)
    find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS qt_serial_transport)
endif()
qt_add_qml_module(telemetry_ux_serial STATIC NO_PLUGIN NO_CACHEGEN
    URI Telemetry.Serial VERSION 1.0
    IMPORTS Telemetry
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    SOURCES SerialLink.cpp SerialLink.hpp
    OUTPUT_TARGETS _telemetry_ux_serial_objects)
add_library(TelemetryUX::qml_serial ALIAS telemetry_ux_serial)
set_target_properties(telemetry_ux_serial PROPERTIES EXPORT_NAME qml_serial)
target_compile_features(telemetry_ux_serial PUBLIC cxx_std_20)
target_compile_definitions(telemetry_ux_serial PRIVATE QT_NO_KEYWORDS)
target_include_directories(telemetry_ux_serial PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../..>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(telemetry_ux_serial PUBLIC TelemetryUX::qml Telemetry::qt_serial_transport Qt6::SerialPort)
# Linked into the program as an object, so its types are registered without a call.
add_library(telemetry_ux_serial_registration OBJECT Registration.cpp)
set_target_properties(telemetry_ux_serial_registration PROPERTIES AUTOMOC OFF)
target_link_libraries(telemetry_ux_serial_registration PRIVATE Qt6::Qml)
target_link_libraries(telemetry_ux_serial INTERFACE
    "$<TARGET_OBJECTS:$<TARGET_NAME:telemetry_ux_serial_registration>>")
install(TARGETS telemetry_ux_serial telemetry_ux_serial_registration ${_telemetry_ux_serial_objects}
    EXPORT TelemetryUXQmlSerialTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    OBJECTS DESTINATION "${CMAKE_INSTALL_LIBDIR}/telemetry-ux/objects")
install(EXPORT TelemetryUXQmlSerialTargets NAMESPACE TelemetryUX::
    DESTINATION "${_telemetry_ux_package_dir}")
install(FILES SerialLink.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Telemetry/Serial")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/qmldir" "${CMAKE_CURRENT_BINARY_DIR}/telemetry_ux_serial.qmltypes"
    DESTINATION "${TELEMETRY_UX_QML_INSTALL_DIR}/Telemetry/Serial")
