# One provider-neutral renderer, linked directly without a runtime plugin. MIT.
# Qt 6.12 places it under /qt/qml, a default import path.
# Theme (colour roles) and Type (the type scale) are singletons a host may set.
set_source_files_properties(Theme.qml Type.qml DropGhost.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# The panels' implementation details are internal: the installed qmldir says so, and only this
# module's own files may name them. What a program could use on its own, and every type a host
# or a test names, stays public (README.md in this directory lists both).
set_source_files_properties(
    BatchAddRow.qml BranchGuide.qml ColumnHeader.qml DecodedTreeView.qml DescriptorRow.qml
    DeviceFileAccessLetter.qml DeviceFileMenu.qml DeviceFileProperties.qml DeviceFileRow.qml
    EndpointTreeRow.qml FindBar.qml GridCells.qml HouseTree.qml InspectorTable.qml KindIcon.qml
    KindsMenuItem.qml PathAddRow.qml PathAddRowCandidate.qml PlainToolTip.qml PlotAddChip.qml
    RowCheckBox.qml RowMenu.qml RowMenuItem.qml RowMenuSeparator.qml TreeGuides.qml TreeRowFill.qml
    ValueProperties.qml WatchAddRow.qml
    PROPERTIES QT_QML_INTERNAL_TYPE TRUE)
qt_add_qml_module(telemetry_ux_configurator STATIC NO_PLUGIN NO_CACHEGEN
    URI Telemetry.UX VERSION 1.0
    DEPENDENCIES QtQuick QtQuick.Shapes
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    QML_FILES ThemedPane.qml Configurator.qml FieldEditor.qml CommandPanel.qml ServicePanel.qml
              EndpointPanel.qml EndpointTreePanel.qml EndpointTreeRow.qml WatchlistPanel.qml PathAddRow.qml PathAddRowCandidate.qml PlotAddChip.qml WatchAddRow.qml BatchAddRow.qml BatchPanel.qml TracePlot.qml PlainToolTip.qml
              Theme.qml Type.qml ProgressLine.qml LinkButton.qml DeviceFileRow.qml DeviceFileAccessLetter.qml DeviceFilesPanel.qml FileViewer.qml
              HexPane.qml InspectorTable.qml DeviceFileMenu.qml DeviceTransfersPanel.qml RowCheckBox.qml Chevron.qml TreeChevron.qml FoldTitle.qml DeviceFileProperties.qml ValueProperties.qml ModbusExportDialog.qml ModbusMapView.qml DescriptorView.qml DescriptorRow.qml
              ValuesView.qml ValuesRow.qml FindBar.qml TextPane.qml TablePane.qml CapabilityView.qml
              JsonView.qml DecodedTreeView.qml HouseTree.qml UnsavedChangesDialog.qml IconToolButton.qml FileEditTools.qml ValueCell.qml GridCells.qml FoldMemory.qml ColumnHeader.qml
              UndoNotice.qml UndoButtons.qml KindIcon.qml ErrorGlyph.qml PathLabel.qml KindsMenuItem.qml
              TypeLabel.qml DragBadge.qml DropGhost.qml LogLine.qml TreeGuides.qml TreeBranch.js TreeKeys.js RowMenu.qml RowMenuItem.qml RowMenuSeparator.qml BranchGuide.qml TreeRowFill.qml
              OUTPUT_TARGETS _telemetry_ux_qml_objects)
add_library(TelemetryUX::configurator ALIAS telemetry_ux_configurator)
set_target_properties(telemetry_ux_configurator PROPERTIES EXPORT_NAME configurator)
target_sources(telemetry_ux_configurator PRIVATE PresentationOverlay.cpp PresentationOverlay.hpp
    FileContent.cpp FileContent.hpp FileTextModels.cpp FileTextModels.hpp HexView.cpp HexView.hpp QmlTypes.cpp QmlTypes.hpp
    Clipboard.cpp Clipboard.hpp DragImages.cpp DragImages.hpp JsonContent.cpp JsonContent.hpp TreeFilter.cpp TreeFilter.hpp
    LazyTreeModel.hpp TreeFind.hpp ToolIcon.cpp ToolIcon.hpp
    PathCompletion.cpp PathCompletion.hpp
    DeviceBytes.cpp DeviceBytes.hpp WatchCoverage.cpp WatchCoverage.hpp EventLog.cpp EventLog.hpp
    WatchRows.cpp WatchRows.hpp WatchTraces.cpp WatchTraces.hpp TraceView.cpp TraceView.hpp TraceFrame.hpp TraceCurves.cpp TraceCurves.hpp
    UndoStep.cpp UndoStep.hpp UndoHistory.cpp UndoHistory.hpp UndoScope.cpp UndoScope.hpp UndoRouter.cpp UndoRouter.hpp
    Motion.cpp Motion.hpp Wording.cpp Wording.hpp ColumnArrangement.cpp ColumnArrangement.hpp
    PanelFacet.hpp PanelProvider.hpp ModbusMap.hpp DeviceTree.cpp DeviceTree.hpp TreePreviews.hpp TreeDrops.hpp ValueDeclarations.hpp
    EndpointDetails.hpp FieldActions.hpp CallActions.hpp
    WatchValues.cpp WatchValues.hpp WatchFormats.hpp WatchLimits.hpp WatchSets.hpp
    PlotFeed.hpp BatchList.hpp)
target_compile_features(telemetry_ux_configurator PUBLIC cxx_std_17)
target_include_directories(telemetry_ux_configurator PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../..>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(telemetry_ux_configurator PUBLIC TelemetryUX::core Qt6::Quick Qt6::QuickControls2)
# Private: Qt Canvas Painter links Qt6::Widgets publicly, and QT_WIDGETS_LIB in a
# consumer makes QtTest take its QGuiApplication for a QApplication.
target_link_libraries(telemetry_ux_configurator PRIVATE Qt6::CanvasPainter)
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
install(FILES ThemedPane.qml Configurator.qml FieldEditor.qml CommandPanel.qml ServicePanel.qml
    EndpointPanel.qml EndpointTreePanel.qml EndpointTreeRow.qml WatchlistPanel.qml PathAddRow.qml PathAddRowCandidate.qml PlotAddChip.qml WatchAddRow.qml BatchAddRow.qml BatchPanel.qml TracePlot.qml PlainToolTip.qml
    Theme.qml Type.qml ProgressLine.qml LinkButton.qml DeviceFileRow.qml DeviceFileAccessLetter.qml DeviceFilesPanel.qml FileViewer.qml
    HexPane.qml InspectorTable.qml DeviceFileMenu.qml DeviceTransfersPanel.qml RowCheckBox.qml Chevron.qml TreeChevron.qml FoldTitle.qml DeviceFileProperties.qml ValueProperties.qml ModbusExportDialog.qml ModbusMapView.qml DescriptorView.qml DescriptorRow.qml
    ValuesView.qml ValuesRow.qml FindBar.qml TextPane.qml TablePane.qml CapabilityView.qml
    JsonView.qml DecodedTreeView.qml HouseTree.qml UnsavedChangesDialog.qml IconToolButton.qml FileEditTools.qml ValueCell.qml GridCells.qml FoldMemory.qml ColumnHeader.qml
    UndoNotice.qml UndoButtons.qml KindIcon.qml ErrorGlyph.qml PathLabel.qml KindsMenuItem.qml
    TypeLabel.qml DragBadge.qml DropGhost.qml LogLine.qml TreeGuides.qml TreeBranch.js TreeKeys.js RowMenu.qml RowMenuItem.qml RowMenuSeparator.qml BranchGuide.qml TreeRowFill.qml
    "${CMAKE_CURRENT_BINARY_DIR}/qmldir"
    "${CMAKE_CURRENT_BINARY_DIR}/telemetry_ux_configurator.qmltypes"
    DESTINATION "${TELEMETRY_UX_QML_INSTALL_DIR}/Telemetry/UX")
install(FILES PresentationOverlay.hpp FileContent.hpp FileTextModels.hpp HexView.hpp QmlTypes.hpp Clipboard.hpp
    JsonContent.hpp TreeFilter.hpp LazyTreeModel.hpp TreeFind.hpp ToolIcon.hpp DeviceBytes.hpp WatchCoverage.hpp EventLog.hpp WatchRows.hpp WatchTraces.hpp TraceView.hpp TraceFrame.hpp
    UndoStep.hpp UndoHistory.hpp UndoScope.hpp UndoRouter.hpp PathCompletion.hpp Motion.hpp Wording.hpp ColumnArrangement.hpp
    PanelFacet.hpp PanelProvider.hpp ModbusMap.hpp DeviceTree.hpp TreePreviews.hpp TreeDrops.hpp ValueDeclarations.hpp
    EndpointDetails.hpp FieldActions.hpp CallActions.hpp
    WatchValues.hpp WatchFormats.hpp WatchLimits.hpp WatchSets.hpp
    PlotFeed.hpp BatchList.hpp
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Telemetry/UX")
