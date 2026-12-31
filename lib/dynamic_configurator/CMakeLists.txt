# The panels' models over an admitted Workbench: an optional export of its own, for a
# pure Qt consumer of the view must not start discovering the native SDK. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Qml Quick)
qt_standard_project_setup(REQUIRES 6.12)
if(NOT TARGET Telemetry::workbench OR NOT TARGET Telemetry::wire)
    find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS workbench wire)
endif()
add_library(telemetry_ux_dynamic_configurator STATIC
    Telemetry/UX/DynamicModels.cpp Telemetry/UX/DynamicModels.hpp
    Telemetry/UX/TraceDescription.cpp Telemetry/UX/TraceDescription.hpp
    Telemetry/UX/DynamicConfiguratorProvider.cpp Telemetry/UX/DynamicConfiguratorProvider.hpp
    Telemetry/UX/DynamicConfiguratorBinding.hpp Telemetry/UX/DynamicBatch.cpp
    Telemetry/UX/DynamicBatch.hpp Telemetry/UX/OwnSchema.hpp Telemetry/UX/EndpointPaths.cpp
    Telemetry/UX/EndpointPaths.hpp Telemetry/UX/NumberArrays.cpp Telemetry/UX/NumberArrays.hpp Telemetry/UX/EndpointPreviews.cpp
    Telemetry/UX/EndpointPreviews.hpp Telemetry/UX/RequestArguments.cpp
    Telemetry/UX/RequestArguments.hpp Telemetry/UX/ModbusMapRows.cpp
    Telemetry/UX/ModbusMapRows.hpp Telemetry/UX/ModbusExport.cpp
    Telemetry/UX/ModbusExport.hpp Telemetry/UX/ModbusMapFile.cpp
    Telemetry/UX/ModbusMapFile.hpp Telemetry/UX/ProviderFacets.hpp)
add_library(TelemetryUX::dynamic_configurator ALIAS telemetry_ux_dynamic_configurator)
set_target_properties(telemetry_ux_dynamic_configurator PROPERTIES
    EXPORT_NAME dynamic_configurator AUTOMOC ON)
target_compile_features(telemetry_ux_dynamic_configurator PUBLIC cxx_std_20)
# On Windows an object file holds 32,768 sections, and DynamicConfiguratorProvider.cpp has more
# in a Debug build, where every small function is one of its own: "too many sections".
if(MINGW)
    target_compile_options(telemetry_ux_dynamic_configurator PRIVATE -Wa,-mbig-obj)
elseif(MSVC)
    target_compile_options(telemetry_ux_dynamic_configurator PRIVATE /bigobj)
endif()
target_include_directories(telemetry_ux_dynamic_configurator PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
# wire (was modbus_wire): the TMB1 parser the Modbus map's rows are read with (MB-1c).
target_link_libraries(telemetry_ux_dynamic_configurator PUBLIC
    TelemetryUX::values TelemetryUX::configurator Telemetry::workbench Telemetry::wire)
install(TARGETS telemetry_ux_dynamic_configurator EXPORT TelemetryUXDynamicTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(EXPORT TelemetryUXDynamicTargets NAMESPACE TelemetryUX::
    DESTINATION "${_telemetry_ux_package_dir}")
install(FILES
    Telemetry/UX/DynamicModels.hpp Telemetry/UX/DynamicConfiguratorProvider.hpp Telemetry/UX/DynamicConfiguratorBinding.hpp
    Telemetry/UX/DynamicBatch.hpp Telemetry/UX/EndpointPreviews.hpp Telemetry/UX/RequestArguments.hpp
    Telemetry/UX/ModbusMapFile.hpp
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Telemetry/UX")
