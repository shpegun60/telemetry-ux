# The template's own files as a program with its check inside, and the training device. MIT.
cmake_minimum_required(VERSION 3.25)
project(telemetry_qt_device_check LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2 Test)
find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS device qt_device_server)
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml qml_serial)
qt_standard_project_setup(REQUIRES 6.12)
set(_starter ../../examples/qt_device)
foreach(_file Main.qml Device.qml Rules.js)
    set_source_files_properties(${_starter}/${_file} PROPERTIES QT_RESOURCE_ALIAS ${_file})
endforeach()
qt_add_executable(telemetry_qt_device_check main.cpp)
qt_add_qml_module(telemetry_qt_device_check URI Thermostat NO_CACHEGEN
    QML_FILES ${_starter}/Main.qml
    RESOURCES ${_starter}/Rules.js
    SOURCES ${_starter}/Heating.cpp ${_starter}/Heating.hpp
    IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
target_include_directories(telemetry_qt_device_check PRIVATE ${_starter} ../../examples/training_device)
target_compile_options(telemetry_qt_device_check PRIVATE -Wall -Wextra -Werror)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_qt_device_check PRIVATE -Wno-maybe-uninitialized)
endif()
target_link_libraries(telemetry_qt_device_check PRIVATE TelemetryUX::qml TelemetryUX::qml_serial
    Telemetry::device Telemetry::qt_device_server Qt6::QuickControls2 Qt6::Test)
telemetry_program(telemetry_qt_device_check CONNECTION ${_starter}/Device.qml)
