cmake_minimum_required(VERSION 3.25)
project(Thermostat LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2)
find_package(TelemetryUX 1.12 CONFIG COMPONENTS qml qml_serial)
if(NOT TelemetryUX_FOUND)
    message(FATAL_ERROR "Telemetry UX 1.12 or newer was not found.${TelemetryUX_NOT_FOUND_MESSAGE}\n"
        "CMakeUserPresets.json names its folder on this computer: cmake --preset here")
endif()
if(Telemetry_VERSION VERSION_LESS 1.5)
    message(FATAL_ERROR "Telemetry UX 1.12 needs Telemetry SDK 1.5 or newer; ${Telemetry_DIR} has ${Telemetry_VERSION}.")
endif()
qt_standard_project_setup(REQUIRES 6.12)

qt_add_executable(thermostat main.cpp)
qt_add_qml_module(thermostat
    URI Thermostat
    QML_FILES Main.qml
    RESOURCES Rules.js
    SOURCES Heating.cpp Heating.hpp
    IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
target_link_libraries(thermostat PRIVATE TelemetryUX::qml TelemetryUX::qml_serial)
telemetry_program(thermostat CONNECTION Device.qml)
