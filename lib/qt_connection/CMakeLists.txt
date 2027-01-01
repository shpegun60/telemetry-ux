# The panels over the SDK's Qt session: an optional export of its own. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Qml Quick)
qt_standard_project_setup(REQUIRES 6.12)
if(NOT TARGET Telemetry::qt_connection)
    find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS qt_connection)
endif()
add_library(telemetry_ux_qt_connection STATIC
    Telemetry/UX/QtConnectionBinding.cpp Telemetry/UX/QtConnectionBinding.hpp
    Telemetry/UX/DeviceHere.cpp Telemetry/UX/DeviceHere.hpp
    Telemetry/UX/DeviceFilesModel.cpp Telemetry/UX/DeviceFilesModel.hpp
    Telemetry/UX/DeviceFileTransfers.cpp Telemetry/UX/DeviceFileTransfers.hpp
    Telemetry/UX/DescriptorContent.cpp Telemetry/UX/DescriptorContent.hpp
    Telemetry/UX/TelemetryCodecs.cpp Telemetry/UX/TelemetryCodecs.hpp
    Telemetry/UX/ValuesContent.cpp Telemetry/UX/ValuesContent.hpp
    Telemetry/UX/TreeCopy.hpp Telemetry/UX/DeviceFileLive.cpp
    Telemetry/UX/DeviceFileLive.hpp Telemetry/UX/CapabilityContent.cpp
    Telemetry/UX/CapabilityContent.hpp Telemetry/UX/ModbusMapContent.cpp
    Telemetry/UX/ModbusMapContent.hpp Telemetry/UX/FileStatusWords.cpp
    Telemetry/UX/FileStatusWords.hpp)
add_library(TelemetryUX::qt_connection ALIAS telemetry_ux_qt_connection)
set_target_properties(telemetry_ux_qt_connection PROPERTIES EXPORT_NAME qt_connection AUTOMOC ON)
target_compile_features(telemetry_ux_qt_connection PUBLIC cxx_std_20)
target_include_directories(telemetry_ux_qt_connection PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(telemetry_ux_qt_connection PUBLIC
    TelemetryUX::reading TelemetryUX::dynamic_configurator Telemetry::qt_connection)
# In every program that has a session, and in no hurry: made small. Not DescriptorContent and ValuesContent: the copy of a whole
# descriptor or of many values would take a third longer.
set_source_files_properties(
    Telemetry/UX/DeviceFilesModel.cpp Telemetry/UX/DeviceFileTransfers.cpp  Telemetry/UX/TelemetryCodecs.cpp
    Telemetry/UX/DeviceFileLive.cpp Telemetry/UX/CapabilityContent.cpp Telemetry/UX/ModbusMapContent.cpp
    PROPERTIES COMPILE_OPTIONS "$<$<AND:$<CXX_COMPILER_ID:GNU,Clang,AppleClang>,$<CONFIG:Release,RelWithDebInfo>>:-Os>")
# GCC 13 at -O3 reports the shared_ptr a request's completion captures, held
# in a std::optional inside the SDK's DelegateSlot, as maybe uninitialized:
# GCC's known false positive for engaged optionals (bug 80635); Clang and
# the sanitizers see nothing. Only this target, only GCC.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_ux_qt_connection PRIVATE -Wno-maybe-uninitialized)
endif()
install(TARGETS telemetry_ux_qt_connection EXPORT TelemetryUXConnectionTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(EXPORT TelemetryUXConnectionTargets NAMESPACE TelemetryUX::
    DESTINATION "${_telemetry_ux_package_dir}")
install(FILES
    Telemetry/UX/QtConnectionBinding.hpp Telemetry/UX/DeviceHere.hpp Telemetry/UX/DeviceFilesModel.hpp Telemetry/UX/DeviceFileTransfers.hpp
    Telemetry/UX/DescriptorContent.hpp Telemetry/UX/TelemetryCodecs.hpp Telemetry/UX/ValuesContent.hpp
    Telemetry/UX/DeviceFileLive.hpp Telemetry/UX/CapabilityContent.hpp Telemetry/UX/ModbusMapContent.hpp
    Telemetry/UX/FileStatusWords.hpp
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Telemetry/UX")
