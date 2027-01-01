# The template's own files as a program with its check inside, twice: as they are, and without the
# line that lets the program change the device, as the page says a program that only shows is made. MIT.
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
file(READ ${_starter}/Device.qml _device)
string(REGEX REPLACE "[ \t]*allowChanges: true\r?\n" "" _shows "${_device}")
if(_shows STREQUAL _device)
    message(FATAL_ERROR "Device.qml has no line `allowChanges: true` to take out")
endif()
set(_shows_device "${CMAKE_CURRENT_BINARY_DIR}/shows/Device.qml")
file(WRITE "${_shows_device}" "${_shows}")
set_source_files_properties("${_shows_device}" PROPERTIES QT_RESOURCE_ALIAS Device.qml)

function(starter target connection)
    qt_add_executable(${target} main.cpp)
    qt_add_qml_module(${target} URI Thermostat NO_CACHEGEN
        QML_FILES ${_starter}/Main.qml
        RESOURCES ${_starter}/Rules.js
        SOURCES ${_starter}/Heating.cpp ${_starter}/Heating.hpp
        IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}"
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${target}-module/Thermostat")
    target_include_directories(${target} PRIVATE ${_starter} ../../examples/training_device)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${target} PRIVATE -Wno-maybe-uninitialized)
    endif()
    target_link_libraries(${target} PRIVATE TelemetryUX::qml TelemetryUX::qml_serial
        Telemetry::device Telemetry::qt_device_server Qt6::QuickControls2 Qt6::Test)
    telemetry_program(${target} CONNECTION ${connection})
endfunction()
starter(telemetry_qt_device_check ${_starter}/Device.qml)
starter(telemetry_qt_device_shows "${_shows_device}")
target_compile_definitions(telemetry_qt_device_check PRIVATE TELEMETRY_PAGE="${CMAKE_CURRENT_SOURCE_DIR}/../../doc/YourDeviceIn15Minutes.md")
target_compile_definitions(telemetry_qt_device_shows PRIVATE STARTER_ONLY_SHOWS)
