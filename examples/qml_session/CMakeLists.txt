# A program whose connection is made in QML: one Telemetry target to link. MIT.
cmake_minimum_required(VERSION 3.25)
project(TelemetryQmlSession LANGUAGES CXX)
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2)
find_package(TelemetryUX 0.1.0 CONFIG REQUIRED COMPONENTS qml)
qt_standard_project_setup(REQUIRES 6.12)
qt_add_executable(telemetry-qml-session main.cpp)
qt_add_qml_module(telemetry-qml-session URI QmlSession VERSION 1.0 QML_FILES Main.qml
    IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
target_compile_features(telemetry-qml-session PRIVATE cxx_std_20)
target_link_libraries(telemetry-qml-session PRIVATE TelemetryUX::qml)
