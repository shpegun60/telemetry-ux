# Your device and its window. MIT.
cmake_minimum_required(VERSION 3.25)
project(Thermostat LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2)
find_package(Telemetry 0.1.0 CONFIG REQUIRED COMPONENTS device qt_device_server)
find_package(TelemetryUX 0.1.0 CONFIG REQUIRED COMPONENTS qml)
qt_standard_project_setup(REQUIRES 6.12)

# The device, as your firmware will be.
qt_add_executable(thermostat-device device.cpp Device.hpp)
target_link_libraries(thermostat-device PRIVATE Telemetry::device Telemetry::qt_device_server)

# Its window.
qt_add_executable(thermostat-window window.cpp)
qt_add_qml_module(thermostat-window URI Thermostat VERSION 1.0 QML_FILES Main.qml
    IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
target_link_libraries(thermostat-window PRIVATE TelemetryUX::qml)
