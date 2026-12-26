# Installed TelemetryUX: the log and the problems of a program of one's own, as models over Qt Core,
# over a session with a device, and as panels in windows. MIT.
cmake_minimum_required(VERSION 3.25)
project(telemetry_qml_log_check LANGUAGES CXX)
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2 Test)
find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS qt_device_server)
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml)
qt_standard_project_setup(REQUIRES 6.12)

# The models alone: what a program without a window links.
qt_add_executable(telemetry_log_models_check models.cpp)
target_link_libraries(telemetry_log_models_check PRIVATE TelemetryUX::core Qt6::Core Qt6::Gui Qt6::Test)

qt_add_executable(telemetry_qml_log_check main.cpp panels.cpp Checks.hpp)
target_link_libraries(telemetry_qml_log_check PRIVATE TelemetryUX::qml Telemetry::qt_device_server Qt6::QuickControls2 Qt6::Test)
foreach(check telemetry_log_models_check telemetry_qml_log_check)
    target_compile_features(${check} PRIVATE cxx_std_20)
    target_compile_definitions(${check} PRIVATE QT_NO_KEYWORDS)
    target_compile_options(${check} PRIVATE -Wall -Wextra -Werror)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${check} PRIVATE -Wno-maybe-uninitialized)
    endif()
endforeach()
