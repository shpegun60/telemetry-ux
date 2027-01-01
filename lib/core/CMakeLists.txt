# What every other layer speaks of: a path and its parts, a value's key, a read that
# ended, the words of a wrong value; and what happened and what is wrong now, as a log
# and its problems. Qt Core only, no SDK. MIT.
find_package(Qt6 6.12 REQUIRED COMPONENTS Core)
telemetry_ux_layer(core EXPORT TelemetryUXCoreTargets HEADERS_TO Telemetry/UX
    SOURCES Telemetry/UX/CalledAmong.hpp Telemetry/UX/EventLog.cpp Telemetry/UX/DeviceNames.cpp Telemetry/UX/DiskWork.cpp Telemetry/UX/DiskWork.hpp Telemetry/UX/LineReaders.cpp Telemetry/UX/LineReaders.hpp Telemetry/UX/PathGrammar.cpp Telemetry/UX/ProtocolTerms.cpp Telemetry/UX/SamePlace.hpp
    HEADERS Telemetry/UX/DeviceNames.hpp Telemetry/UX/EventLog.hpp Telemetry/UX/PathGrammar.hpp Telemetry/UX/ProtocolTerms.hpp Telemetry/UX/SameDevice.hpp Telemetry/UX/Status.hpp Telemetry/UX/ValueWords.hpp
            Telemetry/UX/WatchKey.hpp Telemetry/UX/WatchFrame.hpp Telemetry/UX/WatchSample.hpp
    LINKS Qt6::Core)
# What its enums are, for the QML module that names them (TelemetryStates.hpp).
qt_extract_metatypes(telemetry_ux_core)
