# Installed TelemetryUX::qml: the example's own window over a real device. MIT.
cmake_minimum_required(VERSION 3.25)
project(telemetry_qml_session_check LANGUAGES CXX)
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2 Network Test)
find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS qt_device_server modbus_server)
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml)
qt_standard_project_setup(REQUIRES 6.12)
set_source_files_properties(../../examples/qml_session/Main.qml PROPERTIES QT_RESOURCE_ALIAS Main.qml)
qt_add_executable(telemetry_qml_session_check main.cpp)
qt_add_qml_module(telemetry_qml_session_check URI QmlSession VERSION 1.0 NO_CACHEGEN
    QML_FILES ../../examples/qml_session/Main.qml IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
target_compile_features(telemetry_qml_session_check PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_session_check PRIVATE QT_NO_KEYWORDS)
target_compile_options(telemetry_qml_session_check PRIVATE -Wall -Wextra -Werror)
# GCC's known false positive on engaged optionals (bug 80635), as in the library.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_qml_session_check PRIVATE -Wno-maybe-uninitialized)
endif()
target_link_libraries(telemetry_qml_session_check PRIVATE TelemetryUX::qml Telemetry::qt_device_server
    Qt6::QuickControls2 Qt6::Network Qt6::Test)

# What Details and the Batch keep when the link ends (DE-5): a program of its
# own, for its devices cut the link in the middle of their work.
# What is said of the changes among it that were not answered. And the question before
# a Command that the device wants a person asked about.
qt_add_executable(telemetry_qml_kept_details KeptDetails.cpp KeptBench.hpp)
qt_add_executable(telemetry_qml_unanswered Unanswered.cpp KeptBench.hpp)
qt_add_executable(telemetry_qml_asked Asked.cpp KeptBench.hpp)
foreach(kept telemetry_qml_kept_details telemetry_qml_unanswered telemetry_qml_asked)
    qt_add_qml_module(${kept} URI KeptDetails VERSION 1.0 NO_CACHEGEN
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${kept}_qml"
        QML_FILES Kept.qml IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
    target_compile_features(${kept} PRIVATE cxx_std_20)
    target_compile_definitions(${kept} PRIVATE QT_NO_KEYWORDS)
    target_compile_options(${kept} PRIVATE -Wall -Wextra -Werror)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${kept} PRIVATE -Wno-maybe-uninitialized)
    endif()
    target_link_libraries(${kept} PRIVATE TelemetryUX::qml Telemetry::qt_device_server
        Qt6::QuickControls2 Qt6::Network Qt6::Test)
endforeach()

# How many digits after the point the panels draw.
qt_add_executable(telemetry_qml_decimals Decimals.cpp)
qt_add_qml_module(telemetry_qml_decimals URI Decimals VERSION 1.0 NO_CACHEGEN
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/telemetry_qml_decimals_qml"
    QML_FILES Decimals.qml IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
target_compile_features(telemetry_qml_decimals PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_decimals PRIVATE QT_NO_KEYWORDS)
target_compile_options(telemetry_qml_decimals PRIVATE -Wall -Wextra -Werror)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_qml_decimals PRIVATE -Wno-maybe-uninitialized)
endif()
target_link_libraries(telemetry_qml_decimals PRIVATE TelemetryUX::qml Telemetry::qt_device_server
    Qt6::QuickControls2 Qt6::Network Qt6::Test)

# What a device is called: the list of names that all programs of one person share, and a session over it.
qt_add_executable(telemetry_device_names DeviceNames.cpp)
target_compile_features(telemetry_device_names PRIVATE cxx_std_20)
target_compile_definitions(telemetry_device_names PRIVATE QT_NO_KEYWORDS)
target_compile_options(telemetry_device_names PRIVATE -Wall -Wextra -Werror)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_device_names PRIVATE -Wno-maybe-uninitialized)
endif()
target_link_libraries(telemetry_device_names PRIVATE TelemetryUX::qml Telemetry::qt_device_server Qt6::Network Qt6::Test)

# The arrays' pictures: TelemetryArrayPanel, and what sends an array to it.
qt_add_executable(telemetry_qml_array_panel ArrayPanel.cpp)
qt_add_qml_module(telemetry_qml_array_panel URI ArrayPanel VERSION 1.0 NO_CACHEGEN
    QML_FILES Arrays.qml IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
target_compile_features(telemetry_qml_array_panel PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_array_panel PRIVATE QT_NO_KEYWORDS)
target_compile_options(telemetry_qml_array_panel PRIVATE -Wall -Wextra -Werror)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_qml_array_panel PRIVATE -Wno-maybe-uninitialized)
endif()
target_link_libraries(telemetry_qml_array_panel PRIVATE TelemetryUX::qml Telemetry::qt_device_server
    Qt6::QuickControls2 Qt6::Network Qt6::Test)

# Where everything stands in Details and in the Batch's item (DE-3).
qt_add_executable(telemetry_qml_details_places DetailsPlaces.cpp)
qt_add_qml_module(telemetry_qml_details_places URI DetailsPlaces VERSION 1.0 NO_CACHEGEN
    QML_FILES Places.qml IMPORT_PATH "${TelemetryUX_QML_IMPORT_PATH}")
target_compile_features(telemetry_qml_details_places PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_details_places PRIVATE QT_NO_KEYWORDS)
target_compile_options(telemetry_qml_details_places PRIVATE -Wall -Wextra -Werror)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_qml_details_places PRIVATE -Wno-maybe-uninitialized)
endif()
target_link_libraries(telemetry_qml_details_places PRIVATE TelemetryUX::qml Telemetry::qt_device_server
    Telemetry::modbus_server Qt6::QuickControls2 Qt6::Network Qt6::Test)
