# The panels' Qt Quick Controls style, TelemetryDark (DS-4): the panels look as
# designed only with it, so it ships with them. A host selects it with
# QQuickStyle::setStyle("TelemetryDark") and Basic as the fallback; it reads the
# shared colour roles and type scale of Telemetry.UX. MIT.
set(_telemetry_ux_style_qml
    Button.qml CheckBox.qml ComboBox.qml Dial.qml Dialog.qml DialogButtonBox.qml GroupBox.qml Menu.qml MenuBar.qml
    MenuBarItem.qml MenuItem.qml MenuSeparator.qml ProgressBar.qml RadioButton.qml RangeSlider.qml Slider.qml SpinBox.qml
    Switch.qml TabButton.qml TextArea.qml TextField.qml ToolButton.qml ToolSeparator.qml ToolTip.qml)
qt_add_qml_module(telemetry_ux_style STATIC NO_PLUGIN NO_CACHEGEN
    URI TelemetryDark VERSION 2.15
    DEPENDENCIES QtQuick QtQuick.Shapes
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    QML_FILES ${_telemetry_ux_style_qml}
    OUTPUT_TARGETS _telemetry_ux_style_objects)
add_library(TelemetryUX::style ALIAS telemetry_ux_style)
set_target_properties(telemetry_ux_style PROPERTIES EXPORT_NAME style)
target_link_libraries(telemetry_ux_style PUBLIC TelemetryUX::configurator Qt6::Quick Qt6::QuickControls2)

install(TARGETS telemetry_ux_style ${_telemetry_ux_style_objects}
    EXPORT TelemetryUXTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    OBJECTS DESTINATION "${CMAKE_INSTALL_LIBDIR}/telemetry-ux/objects")
install(FILES ${_telemetry_ux_style_qml}
    "${CMAKE_CURRENT_BINARY_DIR}/qmldir"
    "${CMAKE_CURRENT_BINARY_DIR}/telemetry_ux_style.qmltypes"
    DESTINATION "${TELEMETRY_UX_QML_INSTALL_DIR}/TelemetryDark")
