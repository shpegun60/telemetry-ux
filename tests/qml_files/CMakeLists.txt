# Installed TelemetryUX: the device's files of a TelemetrySession, over a device on localhost TCP. MIT.
cmake_minimum_required(VERSION 3.25)
project(telemetry_qml_files_check LANGUAGES CXX)
find_package(Qt6 6.12 REQUIRED COMPONENTS Network Quick QuickControls2 Test)
find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS qt_device_server modbus_server)
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml)
qt_standard_project_setup(REQUIRES 6.12)

qt_add_executable(telemetry_qml_files_check main.cpp copies.cpp edges.cpp orders.cpp panels.cpp Address.cpp Poison.cpp Checks.hpp Program.hpp)
target_link_libraries(telemetry_qml_files_check PRIVATE TelemetryUX::qml Telemetry::qt_device_server Telemetry::modbus_server Qt6::Network Qt6::QuickControls2 Qt6::Test)
target_compile_features(telemetry_qml_files_check PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_files_check PRIVATE QT_NO_KEYWORDS
    TELEMETRY_PAGE="${CMAKE_CURRENT_SOURCE_DIR}/../../doc/QmlElements.md")
target_compile_options(telemetry_qml_files_check PRIVATE -Wall -Wextra -Werror)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_qml_files_check PRIVATE -Wno-maybe-uninitialized)
endif()
