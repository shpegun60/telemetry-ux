# One provider-neutral renderer, linked directly without a runtime plugin. MIT.
# Qt 6.12 places it under /qt/qml, a default import path.
# The module's files, a directory per topic; the contracts and what every panel shares stay here.
set(_topics controls trees device_tree details watchlist plot files undo)
# (the order is the installed qmldir's)
set(_qml
    controls/ThemedPane.qml details/Configurator.qml details/FieldEditor.qml
    details/CommandPanel.qml details/ServicePanel.qml details/EndpointPanel.qml
    details/EndpointTitleRow.qml details/EndpointStatus.qml details/EndpointNotice.qml
    details/EndpointInfoLines.qml details/EndpointFacts.qml details/FormColumns.qml
    details/ActionButton.qml details/DefaultsBar.qml
    device_tree/EndpointTreePanel.qml device_tree/EndpointTreeRow.qml watchlist/WatchlistPanel.qml
    controls/PathAddRow.qml controls/PathAddRowCandidate.qml plot/PlotAddChip.qml
    watchlist/WatchAddRow.qml BatchAddRow.qml BatchPanel.qml plot/TracePlot.qml
    controls/PlainToolTip.qml controls/Theme.qml controls/Type.qml controls/ProgressLine.qml
    controls/LinkButton.qml controls/CodeLine.qml files/DeviceFileRow.qml files/DeviceFileAccessLetter.qml
    files/DeviceFilesPanel.qml files/FileViewer.qml files/HexPane.qml files/InspectorTable.qml
    files/DeviceFileMenu.qml files/DeviceTransfersPanel.qml controls/RowCheckBox.qml
    controls/Chevron.qml trees/TreeChevron.qml controls/FoldTitle.qml files/DeviceFileProperties.qml
    details/ValueProperties.qml ModbusExportDialog.qml files/ModbusMapView.qml
    files/DescriptorView.qml files/DescriptorRow.qml files/DescriptorStrip.qml files/ValuesView.qml files/ValuesRow.qml
    files/FindBar.qml files/TextPane.qml files/TablePane.qml files/CapabilityView.qml
    files/JsonView.qml files/DecodedTreeView.qml trees/HouseTree.qml files/UnsavedChangesDialog.qml
    controls/IconToolButton.qml files/FileEditTools.qml details/ValueCell.qml details/GridCells.qml
    details/FoldMemory.qml trees/ColumnHeader.qml undo/UndoNotice.qml undo/UndoButtons.qml
    controls/KindIcon.qml controls/ErrorGlyph.qml controls/PathLabel.qml controls/SimilarHeading.qml
    device_tree/KindsMenuItem.qml controls/TypeLabel.qml device_tree/DragBadge.qml
    device_tree/DropGhost.qml LogLine.qml trees/TreeGuides.qml trees/TreeBranch.js trees/TreeKeys.js
    controls/RowMenu.qml controls/RowMenuItem.qml controls/RowMenuSeparator.qml
    trees/BranchGuide.qml trees/TreeRowFill.qml controls/ChoiceField.qml controls/QuestionDialog.qml controls/SendAgainDialog.qml
    controls/CallQuestion.qml)
# The installed headers, flat: Telemetry/UX/<name>.
set(_headers
    PresentationOverlay.hpp QmlTypes.hpp PanelFacet.hpp PanelProvider.hpp ModbusMap.hpp
    BatchList.hpp
    controls/Clipboard.hpp controls/ToolIcon.hpp controls/PathCompletion.hpp controls/Motion.hpp
    controls/Wording.hpp
    trees/TreeFilter.hpp trees/PathFind.hpp trees/LazyTreeModel.hpp trees/TreeFind.hpp trees/ColumnArrangement.hpp
    device_tree/DeviceTree.hpp device_tree/TreePreviews.hpp device_tree/TreeDrops.hpp
    details/ValueDeclarations.hpp details/EndpointDetails.hpp details/FieldActions.hpp
    details/CallActions.hpp
    watchlist/WatchCoverage.hpp watchlist/WatchRows.hpp watchlist/WatchValues.hpp
    watchlist/WatchFormats.hpp watchlist/WatchLimits.hpp watchlist/WatchSets.hpp
    plot/WatchTraces.hpp plot/ValuesSaver.hpp plot/TraceView.hpp plot/TraceFrame.hpp plot/PlotFeed.hpp
    files/FileContent.hpp files/FileTextModels.hpp files/HexView.hpp files/JsonContent.hpp
    files/DeviceBytes.hpp
    undo/UndoStep.hpp undo/UndoHistory.hpp undo/UndoScope.hpp undo/UndoRouter.hpp)
set(_sources
    PresentationOverlay.cpp QmlTypes.cpp
    controls/Clipboard.cpp controls/ToolIcon.cpp controls/PathCompletion.cpp controls/Motion.cpp
    controls/Wording.cpp controls/Listeners.cpp controls/Listeners.hpp controls/LeaveGuard.cpp controls/LeaveGuard.hpp
    trees/TreeFilter.cpp trees/PathFind.cpp trees/ColumnArrangement.cpp
    device_tree/DragImages.cpp device_tree/DragImages.hpp device_tree/DeviceTree.cpp
    watchlist/WatchCoverage.cpp watchlist/WatchRows.cpp watchlist/WatchValues.cpp
    plot/WatchTraces.cpp plot/TraceView.cpp plot/TraceFrame.cpp plot/FollowEdge.hpp
    files/FileContent.cpp files/FileTextModels.cpp files/HexView.cpp files/JsonContent.cpp
    files/DeviceBytes.cpp
    undo/UndoStep.cpp undo/UndoHistory.cpp undo/UndoScope.cpp undo/UndoRouter.cpp)
if(TELEMETRY_UX_BUILD_CANVAS_PAINTER)
    list(APPEND _sources plot/TraceCurves.cpp plot/TraceCurves.hpp)
endif()

# A directory is where a file lies, not part of its name. A QML file keeps its resource name at
# the module's root, and in the build tree Telemetry/UX/X.hpp is a header of one line that
# includes the real one, written only when its content changes.
set(_forward "${CMAKE_CURRENT_BINARY_DIR}/include")
foreach(file IN LISTS _qml)
    get_filename_component(name "${file}" NAME)
    set_source_files_properties("${file}" PROPERTIES QT_RESOURCE_ALIAS "${name}")
endforeach()
foreach(file IN LISTS _headers)
    get_filename_component(name "${file}" NAME)
    file(CONFIGURE OUTPUT "${_forward}/Telemetry/UX/${name}" @ONLY
        CONTENT "#include \"${CMAKE_CURRENT_SOURCE_DIR}/${file}\"\n")
endforeach()
# One that this directory wrote for a header which has moved since names a file that is no more, and
# would be found before the one that is.
file(GLOB _written RELATIVE "${_forward}/Telemetry/UX" "${_forward}/Telemetry/UX/*")
foreach(name IN LISTS _written)
    if(NOT "${_headers}" MATCHES "(^|[/;])${name}(;|$)")
        file(REMOVE "${_forward}/Telemetry/UX/${name}")
    endif()
endforeach()
# Theme (colour roles) and Type (the type scale) are singletons a host may set.
set_source_files_properties(
    controls/Theme.qml controls/Type.qml device_tree/DropGhost.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# The panels' implementation details are internal: the installed qmldir says so, and only this
# module's own files may name them. What a program could use on its own, and every type a host
# or a test names, stays public (README.md in this directory lists both).
set_source_files_properties(
    details/ActionButton.qml details/DefaultsBar.qml BatchAddRow.qml trees/BranchGuide.qml trees/ColumnHeader.qml
    files/DecodedTreeView.qml details/EndpointFacts.qml details/EndpointInfoLines.qml
    details/EndpointNotice.qml details/EndpointStatus.qml details/EndpointTitleRow.qml
    details/FormColumns.qml
    files/DescriptorRow.qml files/DescriptorStrip.qml files/DeviceFileAccessLetter.qml files/DeviceFileMenu.qml
    files/DeviceFileProperties.qml files/DeviceFileRow.qml device_tree/EndpointTreeRow.qml
    files/FindBar.qml details/GridCells.qml trees/HouseTree.qml files/InspectorTable.qml
    controls/KindIcon.qml device_tree/KindsMenuItem.qml controls/PathAddRow.qml
    controls/PathAddRowCandidate.qml controls/PlainToolTip.qml plot/PlotAddChip.qml
    controls/RowCheckBox.qml controls/RowMenu.qml controls/RowMenuItem.qml
    controls/RowMenuSeparator.qml controls/SendAgainDialog.qml controls/CallQuestion.qml trees/TreeGuides.qml trees/TreeRowFill.qml
    details/ValueProperties.qml watchlist/WatchAddRow.qml
    PROPERTIES QT_QML_INTERNAL_TYPE TRUE)
qt_add_qml_module(telemetry_ux_configurator STATIC NO_PLUGIN NO_CACHEGEN
    URI Telemetry.UX VERSION 1.0
    DEPENDENCIES QtQuick QtQuick.Shapes
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    QML_FILES ${_qml}
    OUTPUT_TARGETS _telemetry_ux_qml_objects)
# Qt Creator shows the files as they lie on the disk, a topic's C++ beside its QML; this is no
# list to keep, it is the lists the module is built from.
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${_qml} ${_headers} ${_sources})
add_library(TelemetryUX::configurator ALIAS telemetry_ux_configurator)
set_target_properties(telemetry_ux_configurator PROPERTIES EXPORT_NAME configurator)
target_sources(telemetry_ux_configurator PRIVATE ${_sources} ${_headers})
target_compile_features(telemetry_ux_configurator PUBLIC cxx_std_17)
target_include_directories(telemetry_ux_configurator PUBLIC
    "$<BUILD_INTERFACE:${_forward}>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
# The module's own files, and Qt's generated registration, include each other by bare name.
target_include_directories(telemetry_ux_configurator PRIVATE . ${_topics})
target_link_libraries(telemetry_ux_configurator PUBLIC TelemetryUX::core Qt6::Quick Qt6::QuickControls2)
# Private: Qt Canvas Painter links Qt6::Widgets publicly, and QT_WIDGETS_LIB in a
# consumer makes QtTest take its QGuiApplication for a QApplication. A static library still
# hands it to every program that links it, one without a plot too.
if(TELEMETRY_UX_BUILD_CANVAS_PAINTER)
    target_link_libraries(telemetry_ux_configurator PRIVATE Qt6::CanvasPainter)
    target_compile_definitions(telemetry_ux_configurator PRIVATE TELEMETRY_UX_CANVAS_PAINTER)
endif()
# Motion reads Windows' "Animation effects" (SystemParametersInfo).
if(WIN32)
    target_link_libraries(telemetry_ux_configurator PRIVATE user32)
endif()

# Qt supplies resource object targets through the backing target's link interface.
# Install their objects as well as the archive so a relocated consumer needs no
# source tree, plugin, engine import-path setup or QML import-scanner workaround.
install(TARGETS telemetry_ux_configurator ${_telemetry_ux_qml_objects}
    EXPORT TelemetryUXTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    OBJECTS DESTINATION "${CMAKE_INSTALL_LIBDIR}/telemetry-ux/objects")
install(FILES ${_qml}
    "${CMAKE_CURRENT_BINARY_DIR}/qmldir"
    "${CMAKE_CURRENT_BINARY_DIR}/telemetry_ux_configurator.qmltypes"
    DESTINATION "${TELEMETRY_UX_QML_INSTALL_DIR}/Telemetry/UX")
install(FILES ${_headers} DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Telemetry/UX")
