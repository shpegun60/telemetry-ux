# A recorder and a plot of what it wrote, from a page of QML, over a device in the
# test. MIT.
cmake_minimum_required(VERSION 3.25)
project(telemetry_qml_recording_check LANGUAGES CXX)
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2 Test)
find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS qt_device_server)
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml_recording)
qt_standard_project_setup(REQUIRES 6.12)
qt_add_executable(telemetry_qml_recording_check main.cpp Panel.cpp Looks.cpp Bench.hpp)
target_compile_features(telemetry_qml_recording_check PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_recording_check PRIVATE QT_NO_KEYWORDS)
target_compile_options(telemetry_qml_recording_check PRIVATE -Wall -Wextra -Werror)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_qml_recording_check PRIVATE -Wno-maybe-uninitialized)
endif()
target_link_libraries(telemetry_qml_recording_check PRIVATE TelemetryUX::qml_recording
    Telemetry::qt_device_server Qt6::QuickControls2 Qt6::Test)
