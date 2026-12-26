# What the live Plot costs, over an installed package of the view. MIT.
cmake_minimum_required(VERSION 3.25)
project(telemetry_ux_plot_speed LANGUAGES CXX)
# GuiPrivate: the graphics card's own texture is drawn into where there is no window. QuickPrivate: whether
# the plot is drawn anew in a frame.
find_package(Qt6 6.12 REQUIRED COMPONENTS Gui GuiPrivate Qml Quick QuickPrivate QuickControls2)
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS configurator style)
qt_standard_project_setup(REQUIRES 6.12)
qt_add_executable(plot_speed PlotSpeed.cpp)
qt_add_resources(plot_speed "entry" PREFIX "/" FILES Speed.qml)
target_compile_features(plot_speed PRIVATE cxx_std_20)
target_compile_definitions(plot_speed PRIVATE QT_NO_KEYWORDS)
target_link_libraries(plot_speed PRIVATE TelemetryUX::configurator TelemetryUX::style Qt6::GuiPrivate Qt6::QuickPrivate)
