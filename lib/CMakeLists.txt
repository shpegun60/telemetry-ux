# The library by its layers, each linking only what is under it, and the package a
# program finds them in. MIT.
#
#   core                  paths, what a reading is                 Qt Core
#   values                a device's values: described, polled,    Qt Core, SDK workbench
#                         said in words
#   reading               who wants which value how often, one     Qt Core, SDK session
#                         cache, writes
#   recording             files                                    Qt Core, Qt SQL
#   configurator, style,  the panels and their looks               Qt Quick
#   dynamic_configurator,
#   qt_connection
#   qml, qml_recording,   what a program declares in QML           Qt Quick
#   qml_serial            (a serial port: Qt SerialPort, COBS)
#
# The compiler does not hold this, for Qt's modules share one include directory:
# tests/packages does. It reads what each layer includes, and builds, installs and finds
# every configuration that can be chosen, down to what a program is linked with.
cmake_minimum_required(VERSION 3.21)
if(TARGET TelemetryUX::core)
    return()
endif()
# In a program that has these sources inside, the parts of Qt it did not ask for itself are
# found here, and have to be known where that program is linked too.
if(NOT PROJECT_IS_TOP_LEVEL)
    set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL ON)
endif()
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION" TELEMETRY_UX_VERSION LIMIT_COUNT 1)
set(_telemetry_ux_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/TelemetryUX")
set(TELEMETRY_UX_QML_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/qml")

# What each one stands on is built with it.
if(TELEMETRY_UX_BUILD_SERIAL)
    set(TELEMETRY_UX_BUILD_QT_CONNECTION ON)
endif()
if(TELEMETRY_UX_BUILD_QT_CONNECTION)
    set(TELEMETRY_UX_BUILD_DYNAMIC_CONFIGURATOR ON)
    set(TELEMETRY_UX_BUILD_READING ON)
endif()
if(TELEMETRY_UX_BUILD_DYNAMIC_CONFIGURATOR)
    set(TELEMETRY_UX_BUILD_CONFIGURATOR ON)
endif()
if(TELEMETRY_UX_BUILD_DYNAMIC_CONFIGURATOR OR TELEMETRY_UX_BUILD_READING)
    set(TELEMETRY_UX_BUILD_VALUES ON)
else()
    set(TELEMETRY_UX_BUILD_VALUES OFF)
endif()
foreach(_telemetry_ux_option CONFIGURATOR DYNAMIC_CONFIGURATOR QT_CONNECTION READING RECORDING SERIAL)
    if(NOT TELEMETRY_UX_BUILD_${_telemetry_ux_option})
        set(TELEMETRY_UX_BUILD_${_telemetry_ux_option} OFF)
    endif()
endforeach()
# On unless it is turned off, also for a program that takes this directory alone. The
# package asks for the module of Qt only when it was built with it.
if(NOT DEFINED TELEMETRY_UX_BUILD_CANVAS_PAINTER)
    set(TELEMETRY_UX_BUILD_CANVAS_PAINTER ON)
endif()
set(TELEMETRY_UX_CANVAS_PAINTER_MODULE)
if(TELEMETRY_UX_BUILD_CANVAS_PAINTER)
    set(TELEMETRY_UX_CANVAS_PAINTER_MODULE CanvasPainter)
endif()
# Nothing chosen builds nothing and asks for nothing: no Qt either.
if(NOT (TELEMETRY_UX_BUILD_CONFIGURATOR OR TELEMETRY_UX_BUILD_VALUES OR TELEMETRY_UX_BUILD_RECORDING))
    return()
endif()
if(TELEMETRY_UX_BUILD_QT_CONNECTION AND TELEMETRY_UX_BUILD_RECORDING)
    set(TELEMETRY_UX_BUILD_QML_RECORDING ON)
else()
    set(TELEMETRY_UX_BUILD_QML_RECORDING OFF)
endif()

# A layer without a window: its sources and headers under Telemetry/, C++20, and an
# export of its own, so a program takes it without the others.
function(telemetry_ux_layer name)
    cmake_parse_arguments(PARSE_ARGV 1 _layer "" "EXPORT;HEADERS_TO" "SOURCES;HEADERS;LINKS")
    add_library(telemetry_ux_${name} STATIC ${_layer_SOURCES} ${_layer_HEADERS})
    add_library(TelemetryUX::${name} ALIAS telemetry_ux_${name})
    set_target_properties(telemetry_ux_${name} PROPERTIES EXPORT_NAME ${name} AUTOMOC ON)
    target_compile_features(telemetry_ux_${name} PUBLIC cxx_std_20)
    target_compile_definitions(telemetry_ux_${name} PRIVATE QT_NO_KEYWORDS)
    target_include_directories(telemetry_ux_${name} PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
    target_link_libraries(telemetry_ux_${name} PUBLIC ${_layer_LINKS})
    install(TARGETS telemetry_ux_${name} EXPORT ${_layer_EXPORT}
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    install(EXPORT ${_layer_EXPORT} NAMESPACE TelemetryUX:: DESTINATION "${_telemetry_ux_package_dir}")
    install(FILES ${_layer_HEADERS} DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_layer_HEADERS_TO}")
endfunction()

add_subdirectory(core)
if(TELEMETRY_UX_BUILD_VALUES)
    add_subdirectory(values)
endif()
if(TELEMETRY_UX_BUILD_READING)
    add_subdirectory(reading)
endif()
if(TELEMETRY_UX_BUILD_RECORDING)
    add_subdirectory(recording)
endif()
if(TELEMETRY_UX_BUILD_CONFIGURATOR)
    add_subdirectory(qml)
endif()
if(TELEMETRY_UX_BUILD_DYNAMIC_CONFIGURATOR)
    add_subdirectory(dynamic_configurator)
endif()
if(TELEMETRY_UX_BUILD_QT_CONNECTION)
    add_subdirectory(qt_connection)
endif()

# telemetry_program(), for a program that has the sources beside it as for one that finds the package.
if(TELEMETRY_UX_BUILD_QT_CONNECTION)
    include("${CMAKE_CURRENT_SOURCE_DIR}/TelemetryProgram.cmake")
    install(FILES TelemetryProgram.cmake DESTINATION "${_telemetry_ux_package_dir}")
endif()
configure_package_config_file("${CMAKE_CURRENT_SOURCE_DIR}/TelemetryUXConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/TelemetryUXConfig.cmake"
    INSTALL_DESTINATION "${_telemetry_ux_package_dir}"
    PATH_VARS TELEMETRY_UX_QML_INSTALL_DIR)
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/TelemetryUXConfigVersion.cmake"
    VERSION "${TELEMETRY_UX_VERSION}" COMPATIBILITY SameMajorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/TelemetryUXConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/TelemetryUXConfigVersion.cmake"
    DESTINATION "${_telemetry_ux_package_dir}")
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE" "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/telemetry-ux")
