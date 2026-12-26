# The device of Kinds.hpp, for the description that the programs are made from. MIT.
cmake_minimum_required(VERSION 3.25)
project(telemetry_made_device LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS device qt_device_server)
add_executable(telemetry_made_device device.cpp)
target_link_libraries(telemetry_made_device PRIVATE Telemetry::device Telemetry::qt_device_server)
