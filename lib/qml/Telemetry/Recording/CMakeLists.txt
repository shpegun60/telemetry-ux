# "import Telemetry.Recording": a recorder, a recording's runs and a plot of them
# (DQ-1f), over TelemetryUX::qml and TelemetryUX::recording. A program that does not
# import it links neither this nor SQL. MIT.
# The target's name is short: it stands twice in its deepest object's path, which
# Windows limits.
set(_telemetry_ux_recorder_internal HistoryRows.qml HistoryRunPicker.qml HistoryAddValue.qml HistoryNow.qml
    HistoryState.qml HistoryLine.qml HistorySave.qml HistorySaving.qml HistoryEmpty.qml HistoryPopup.qml
    HistoryWords.js)
set(_telemetry_ux_recorder_qml TelemetryHistoryPlot.qml TelemetryHistoryPanel.qml ${_telemetry_ux_recorder_internal})
# Not to be named by a program: the panel's own parts.
set_source_files_properties(${_telemetry_ux_recorder_internal} PROPERTIES QT_QML_INTERNAL_TYPE TRUE)
set_source_files_properties(HistoryWords.js PROPERTIES QT_QML_SKIP_QMLDIR_ENTRY TRUE)
qt_add_qml_module(telemetry_ux_recorder STATIC NO_PLUGIN NO_CACHEGEN
    URI Telemetry.Recording VERSION 1.0
    IMPORTS Telemetry
    DEPENDENCIES QtQuick
    QML_FILES ${_telemetry_ux_recorder_qml}
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    SOURCES RecordedValues.cpp RecordedValues.hpp RecordedTraces.cpp RecordedTraces.hpp
            TelemetryRecorder.cpp TelemetryRecorder.hpp TelemetryHistory.cpp TelemetryHistory.hpp
            TableSaver.cpp TableSaver.hpp RecordingStop.cpp RecordingStop.hpp
    OUTPUT_TARGETS _telemetry_ux_recording_objects)
add_library(TelemetryUX::qml_recording ALIAS telemetry_ux_recorder)
set_target_properties(telemetry_ux_recorder PROPERTIES EXPORT_NAME qml_recording)
target_compile_features(telemetry_ux_recorder PUBLIC cxx_std_20)
target_compile_definitions(telemetry_ux_recorder PRIVATE QT_NO_KEYWORDS)
target_include_directories(telemetry_ux_recorder PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../..>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(telemetry_ux_recorder PUBLIC TelemetryUX::qml TelemetryUX::recording)
# Linked into the program as an object, so its types are registered without a
# call, as Telemetry's are.
add_library(telemetry_ux_recorder_registration OBJECT Registration.cpp)
set_target_properties(telemetry_ux_recorder_registration PROPERTIES AUTOMOC OFF)
target_link_libraries(telemetry_ux_recorder_registration PRIVATE Qt6::Qml)
target_link_libraries(telemetry_ux_recorder INTERFACE
    "$<TARGET_OBJECTS:$<TARGET_NAME:telemetry_ux_recorder_registration>>")
install(TARGETS telemetry_ux_recorder telemetry_ux_recorder_registration ${_telemetry_ux_recording_objects}
    EXPORT TelemetryUXQmlRecordingTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    OBJECTS DESTINATION "${CMAKE_INSTALL_LIBDIR}/telemetry-ux/objects")
install(EXPORT TelemetryUXQmlRecordingTargets NAMESPACE TelemetryUX::
    DESTINATION "${_telemetry_ux_package_dir}")
install(FILES RecordedValues.hpp RecordedTraces.hpp RecordingStop.hpp TableSaver.hpp TelemetryRecorder.hpp TelemetryHistory.hpp
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Telemetry/Recording")
install(FILES ${_telemetry_ux_recorder_qml} "${CMAKE_CURRENT_BINARY_DIR}/qmldir"
    "${CMAKE_CURRENT_BINARY_DIR}/telemetry_ux_recorder.qmltypes"
    DESTINATION "${TELEMETRY_UX_QML_INSTALL_DIR}/Telemetry/Recording")
