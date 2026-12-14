# The starter's own device, as its program, and its own window. MIT.
cmake_minimum_required(VERSION 3.25)
project(telemetry_qt_device_check LANGUAGES CXX)
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2 Test)
find_package(Telemetry 0.1.0 CONFIG REQUIRED COMPONENTS device)
find_package(TelemetryUX 0.1.0 CONFIG REQUIRED COMPONENTS qml)
qt_standard_project_setup(REQUIRES 6.12)
set_source_files_properties(../../examples/qt_device/Main.qml PROPERTIES QT_RESOURCE_ALIAS Main.qml)
qt_add_executable(telemetry_qt_device_check main.cpp)
qt_add_qml_module(telemetry_qt_device_check URI Thermostat VERSION 1.0 NO_CACHEGEN
    QML_FILES ../../examples/qt_device/Main.qml IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
target_include_directories(telemetry_qt_device_check PRIVATE ../../examples/qt_device)
target_compile_features(telemetry_qt_device_check PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qt_device_check PRIVATE QT_NO_KEYWORDS)
target_compile_options(telemetry_qt_device_check PRIVATE -Wall -Wextra -Werror)
target_link_libraries(telemetry_qt_device_check PRIVATE TelemetryUX::qml Telemetry::device
    Qt6::QuickControls2 Qt6::Test)
