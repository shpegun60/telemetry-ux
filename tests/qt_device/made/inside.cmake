# Puts the check into a program as it was made, without a change to its files:
#   cmake --preset here -DCMAKE_PROJECT_INCLUDE=<this file>
# It is read at the program's own project() and does its work at the end of its CMakeLists.txt. MIT.
set(_made_checks "${CMAKE_CURRENT_LIST_DIR}")
function(_put_the_check_inside)
    string(TOLOWER "${PROJECT_NAME}" _program)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    find_package(Telemetry CONFIG REQUIRED COMPONENTS device qt_device_server)
    add_library(telemetry_made_check OBJECT "${_made_checks}/inside.cpp")
    target_link_libraries(telemetry_made_check PRIVATE TelemetryUX::qml Telemetry::device Telemetry::qt_device_server Qt6::Quick Qt6::QuickControls2 Qt6::Test)
    target_link_libraries(${_program} PRIVATE telemetry_made_check TelemetryUX::qml Telemetry::device Telemetry::qt_device_server Qt6::Test)
endfunction()
cmake_language(DEFER CALL _put_the_check_inside)
