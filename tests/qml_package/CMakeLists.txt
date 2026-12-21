# Independent consumer of the installed, pure Qt view. MIT.
cmake_minimum_required(VERSION 3.25)
project(TelemetryUXPackageConsumer LANGUAGES CXX)
find_package(Qt6 6.12 REQUIRED COMPONENTS Gui Qml Quick QuickControls2)
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS configurator style)
qt_standard_project_setup(REQUIRES 6.12)
qt_add_executable(telemetry_ux_package_check Consumer.cpp)
target_link_libraries(telemetry_ux_package_check PRIVATE TelemetryUX::configurator)
target_compile_features(telemetry_ux_package_check PRIVATE cxx_std_17)

qt_add_executable(telemetry_ux_literal_check Literal.cpp TreeFake.hpp DetailsFake.hpp WatchFake.hpp)
set_target_properties(telemetry_ux_literal_check PROPERTIES AUTOMOC ON)
target_link_libraries(telemetry_ux_literal_check PRIVATE TelemetryUX::configurator)
target_compile_features(telemetry_ux_literal_check PRIVATE cxx_std_17)

# The documented steps of a program with its own samples and no SDK: configurator and
# style found by name, both linked.
qt_add_executable(telemetry_ux_own_plot OwnPlot.cpp)
target_link_libraries(telemetry_ux_own_plot PRIVATE TelemetryUX::configurator TelemetryUX::style)
target_compile_features(telemetry_ux_own_plot PRIVATE cxx_std_20)
