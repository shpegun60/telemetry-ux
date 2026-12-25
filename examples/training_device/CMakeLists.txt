# A thermostat on this computer, until there is a board. MIT.
cmake_minimum_required(VERSION 3.25)
project(TrainingDevice LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS device qt_device_server)
# Installed, it still finds the Qt it was built with (Linux).
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)
add_executable(training-device device.cpp Device.hpp)
target_link_libraries(training-device PRIVATE Telemetry::device Telemetry::qt_device_server)
install(TARGETS training-device DESTINATION .)
