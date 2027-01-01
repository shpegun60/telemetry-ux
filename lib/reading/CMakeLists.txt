# The one typed reader of a session: whoever wants a value says which and how often, and
# gets its newest reading; writes, with their read-back. For elements in QML and for a
# program without any. Qt Core and the SDK's Qt session. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core)
if(NOT TARGET Telemetry::qt_connection)
    find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS qt_connection)
endif()
telemetry_ux_layer(reading EXPORT TelemetryUXReadingTargets HEADERS_TO Telemetry/UX
    SOURCES Telemetry/UX/ConnectionReading.cpp Telemetry/UX/ValueReader.cpp Telemetry/UX/WatchSource.cpp Telemetry/UX/QuietClose.cpp
            Telemetry/UX/SessionProblems.cpp Telemetry/UX/LookAgain.cpp
    HEADERS Telemetry/UX/ConnectionReading.hpp Telemetry/UX/ValueReader.hpp Telemetry/UX/ValueState.hpp Telemetry/UX/WatchSource.hpp Telemetry/UX/QuietClose.hpp
            Telemetry/UX/SessionProblems.hpp Telemetry/UX/LookAgain.hpp
    LINKS TelemetryUX::values Telemetry::qt_connection)
# GCC 13 at -O3 reports the shared_ptr a request's completion captures, held in a
# std::optional inside the SDK's DelegateSlot, as maybe uninitialized: GCC's known false
# positive for engaged optionals (bug 80635); Clang and the sanitizers see nothing.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_ux_reading PRIVATE -Wno-maybe-uninitialized)
endif()
