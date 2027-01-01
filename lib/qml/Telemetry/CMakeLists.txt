# A connection made in QML: "import Telemetry" gives TelemetrySession, a window
# in the panels' colours and every panel of Telemetry.UX, and TelemetryUX::qml is
# the one target a program links. MIT.
# The bar's and the panels' own helpers, no types of the module's.
set_source_files_properties(ConnectionMemory.js LogPanels.js FilesPanels.js PROPERTIES QT_QML_SKIP_QMLDIR_ENTRY TRUE)
# The panels' own parts: only this module's files name them.
set(_own_parts ArrayChooser.qml LogLastLine.qml LogList.qml LogRow.qml MoreButton.qml PanelHeader.qml PanelNotice.qml
    ProblemRow.qml FileNote.qml FileTab.qml FilesArea.qml FilesCut.qml FilesDownload.qml FilesEarlier.qml FilesLastLine.qml FilesLeaving.qml FilesNow.qml
    FilesQuestion.qml FilesTools.qml FilesUnset.qml FilesWrite.qml)
set_source_files_properties(${_own_parts} PROPERTIES QT_QML_INTERNAL_TYPE TRUE)
# What this module has of its own beside the types above: the log and the problems in a window.
set(_log_panels TelemetryLogPanel.qml TelemetryProblemsPanel.qml TelemetryProblemsButton.qml LogLastLine.qml LogList.qml LogRow.qml
    MoreButton.qml PanelHeader.qml PanelNotice.qml ProblemRow.qml LogPanels.js)
# And the device's files: their list, and those that are opened from it.
set(_file_panels TelemetryFilesPanel.qml TelemetryFilesTabs.qml TelemetryFilesQuestion.qml FileNote.qml FileTab.qml FilesArea.qml FilesCut.qml FilesDownload.qml FilesEarlier.qml FilesLastLine.qml FilesLeaving.qml
    FilesNow.qml FilesQuestion.qml FilesTools.qml FilesUnset.qml FilesWrite.qml FilesPanels.js)
qt_add_qml_module(telemetry_ux_qml STATIC NO_PLUGIN NO_CACHEGEN
    URI Telemetry VERSION 1.0
    IMPORTS Telemetry.UX
    DEPENDENCIES QtQuick
    QML_FILES TelemetryWindow.qml TelemetryPlot.qml TelemetryArrayPlot.qml TelemetryArrayPanel.qml ArrayChooser.qml TelemetryConnectionBar.qml
        TelemetryRefusal.qml TelemetryChangesTable.qml ConnectionMemory.js
        ${_log_panels}
        ${_file_panels}
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    SOURCES TelemetrySession.cpp TelemetrySession.hpp SessionElement.cpp SessionElement.hpp Telling.hpp TelemetryStates.hpp TelemetryLink.hpp
            TelemetryField.cpp TelemetryField.hpp
            TelemetryCall.cpp TelemetryCall.hpp TelemetryTraces.cpp TelemetryTraces.hpp
            TelemetryLog.cpp TelemetryLog.hpp SessionLog.cpp SessionLog.hpp LostChanges.cpp LostChanges.hpp TelemetryProblem.cpp TelemetryProblem.hpp
            TelemetryFiles.cpp TelemetryFiles.hpp FileDifference.cpp FileDifference.hpp
            LogTypes.hpp
            Program.cpp Program.hpp DescriptionRows.cpp DescriptionRows.hpp
            TelemetryArray.cpp TelemetryArray.hpp ArrayReader.cpp ArrayReader.hpp TelemetryArrayView.cpp TelemetryArrayView.hpp
            TelemetryArrayStep.cpp TelemetryArrayStep.hpp StepUnits.cpp StepUnits.hpp
    OUTPUT_TARGETS _telemetry_ux_session_objects)
add_library(TelemetryUX::qml ALIAS telemetry_ux_qml)
set_target_properties(telemetry_ux_qml PROPERTIES EXPORT_NAME qml)
target_compile_features(telemetry_ux_qml PUBLIC cxx_std_20)
target_compile_definitions(telemetry_ux_qml PRIVATE QT_NO_KEYWORDS)
# In every program, used or not: made small, as the files of telemetry_ux_qt_connection.
set_source_files_properties(TelemetryFiles.cpp FileDifference.cpp PROPERTIES
    COMPILE_OPTIONS "$<$<AND:$<CXX_COMPILER_ID:GNU,Clang,AppleClang>,$<CONFIG:Release,RelWithDebInfo>>:-Os>")
# GCC 15 takes the SDK's inlined completion for an uninitialised shared_ptr, as
# in telemetry_ux_qt_connection.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(telemetry_ux_qml PRIVATE -Wno-maybe-uninitialized)
endif()
target_include_directories(telemetry_ux_qml PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
# The style too: the panels look as designed only with it.
target_link_libraries(telemetry_ux_qml PUBLIC TelemetryUX::qt_connection TelemetryUX::style)
# Linked into the program as an object, so its types are registered without a
# call (Registration.cpp).
add_library(telemetry_ux_qml_registration OBJECT Registration.cpp)
set_target_properties(telemetry_ux_qml_registration PROPERTIES AUTOMOC OFF)
target_link_libraries(telemetry_ux_qml_registration PRIVATE TelemetryUX::configurator)
target_link_libraries(telemetry_ux_qml INTERFACE
    "$<TARGET_OBJECTS:$<TARGET_NAME:telemetry_ux_qml_registration>>")
install(TARGETS telemetry_ux_qml telemetry_ux_qml_registration ${_telemetry_ux_session_objects}
    EXPORT TelemetryUXSessionTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    OBJECTS DESTINATION "${CMAKE_INSTALL_LIBDIR}/telemetry-ux/objects")
install(EXPORT TelemetryUXSessionTargets NAMESPACE TelemetryUX::
    DESTINATION "${_telemetry_ux_package_dir}")
install(FILES Program.hpp DescriptionRows.hpp TelemetryFiles.hpp TelemetryLog.hpp TelemetryProblem.hpp TelemetrySession.hpp SessionElement.hpp TelemetryLink.hpp TelemetryField.hpp TelemetryCall.hpp TelemetryTraces.hpp TelemetryArray.hpp TelemetryArrayView.hpp TelemetryArrayStep.hpp
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Telemetry")
install(FILES TelemetryWindow.qml TelemetryPlot.qml TelemetryArrayPlot.qml TelemetryArrayPanel.qml ArrayChooser.qml TelemetryConnectionBar.qml
    TelemetryRefusal.qml TelemetryChangesTable.qml ConnectionMemory.js
    ${_log_panels}
    ${_file_panels}
    "${CMAKE_CURRENT_BINARY_DIR}/qmldir" "${CMAKE_CURRENT_BINARY_DIR}/telemetry_ux_qml.qmltypes"
    DESTINATION "${TELEMETRY_UX_QML_INSTALL_DIR}/Telemetry")
