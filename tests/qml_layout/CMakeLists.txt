# Geometry regression over the real disconnected Session presentation. MIT.
cmake_minimum_required(VERSION 3.25)
project(telemetry_qml_layout LANGUAGES CXX)
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Test)
find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS qt_connection workbench core encoded_server encoded_backend)
set(TELEMETRY_UX_BUILD_DYNAMIC_CONFIGURATOR ON)
set(TELEMETRY_UX_BUILD_QT_CONNECTION ON)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../lib" ux)
qt_add_executable(telemetry_qml_layout_check main.cpp ../support/PanelFakes.hpp ../support/ScriptedWatch.hpp)
set_target_properties(telemetry_qml_layout_check PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_layout_check "layout-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES Main.qml Standalone.qml Narrow.qml Search.qml EndpointStates.qml)
target_compile_features(telemetry_qml_layout_check PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_layout_check PRIVATE TelemetryUX::qt_connection Qt6::Test)
qt_add_executable(telemetry_qml_search_providers SearchProviders.cpp)
qt_add_resources(telemetry_qml_search_providers "search-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES SearchNative.qml)
target_compile_features(telemetry_qml_search_providers PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_search_providers PRIVATE QT_NO_KEYWORDS)
target_link_libraries(telemetry_qml_search_providers PRIVATE TelemetryUX::dynamic_configurator
    Telemetry::core Telemetry::encoded_server Telemetry::encoded_backend Qt6::Test)
qt_add_executable(telemetry_qml_bulk_selection Bulk.cpp ScriptSteps.hpp ../support/PanelFakes.hpp ../support/ScriptedWatch.hpp)
set_target_properties(telemetry_qml_bulk_selection PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_bulk_selection "bulk-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES Bulk.qml)
target_compile_features(telemetry_qml_bulk_selection PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_bulk_selection PRIVATE TelemetryUX::qt_connection Qt6::Test)
qt_add_executable(telemetry_qml_typed_watch TypedWatch.cpp ../support/ScriptedWatch.hpp)
set_target_properties(telemetry_qml_typed_watch PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_typed_watch "typed-watch-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES TypedWatch.qml)
target_compile_features(telemetry_qml_typed_watch PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_typed_watch PRIVATE TelemetryUX::qt_connection Qt6::Test)
qt_add_executable(telemetry_qml_watch_tree WatchTree.cpp ScriptSteps.hpp ../support/ScriptedWatch.hpp)
set_target_properties(telemetry_qml_watch_tree PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_watch_tree "watch-tree-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES WatchTree.qml)
target_compile_features(telemetry_qml_watch_tree PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_watch_tree PRIVATE TelemetryUX::qt_connection Qt6::Test)
# The Watchlist design of 20 November 2026 (WL-9, section H).
qt_add_executable(telemetry_qml_watch_look WatchLook.cpp ScriptSteps.hpp PathLabelChecks.hpp ../support/ScriptedWatch.hpp)
set_target_properties(telemetry_qml_watch_look PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_watch_look "watch-look-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES WatchLook.qml)
target_compile_features(telemetry_qml_watch_look PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_watch_look PRIVATE TelemetryUX::qt_connection Qt6::Test)
qt_add_executable(telemetry_qml_batch_add BatchAdd.cpp ../support/PanelFakes.hpp ../support/PlotBatchFakes.hpp)
set_target_properties(telemetry_qml_batch_add PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_batch_add "batch-add-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES BatchAdd.qml)
target_compile_features(telemetry_qml_batch_add PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_batch_add PRIVATE TelemetryUX::qt_connection Qt6::Test)
# UX-4a: ModbusExportDialog over a Modbus map that is no provider's - a test
# backend deriving from the ModbusMap facet alone.
qt_add_executable(telemetry_qml_modbus_export ModbusExport.cpp ../support/PanelFakes.hpp)
set_target_properties(telemetry_qml_modbus_export PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_modbus_export "modbus-export-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ModbusExport.qml)
target_compile_features(telemetry_qml_modbus_export PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_modbus_export PRIVATE TelemetryUX::configurator Qt6::Test)
# UX-4e: the Plot over a program's own samples and the Batch over a list of its
# own - facets that derive from the contract alone, no provider, session or protocol.
qt_add_executable(telemetry_qml_independent_plot IndependentPlot.cpp ../support/PlotBatchFakes.hpp)
set_target_properties(telemetry_qml_independent_plot PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_independent_plot "independent-plot-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES IndependentPlot.qml)
target_compile_features(telemetry_qml_independent_plot PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_independent_plot PRIVATE TelemetryUX::configurator Qt6::Test)
qt_add_executable(telemetry_qml_independent_batch IndependentBatch.cpp ../support/PlotBatchFakes.hpp ../support/PressUnderChecks.hpp)
set_target_properties(telemetry_qml_independent_batch PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_independent_batch "independent-batch-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES IndependentBatch.qml)
target_compile_features(telemetry_qml_independent_batch PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_independent_batch PRIVATE TelemetryUX::configurator Qt6::Test)
# UX-4b: the Device tree over a backend of someone's own - a plain item model and
# facets that derive from the contract alone, no provider, session or protocol.
qt_add_executable(telemetry_qml_independent_tree IndependentTree.cpp ../support/PanelFakes.hpp ../support/PressUnderChecks.hpp)
set_target_properties(telemetry_qml_independent_tree PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_independent_tree "independent-tree-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES IndependentTree.qml)
target_compile_features(telemetry_qml_independent_tree PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_independent_tree PRIVATE TelemetryUX::configurator Qt6::Test)
# UX-4c: Details over backends of someone's own - plain item models and facets
# that derive from the contracts alone, no provider, session or protocol.
qt_add_executable(telemetry_qml_independent_details IndependentDetails.cpp ../support/PanelFakes.hpp)
set_target_properties(telemetry_qml_independent_details PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_independent_details "independent-details-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES IndependentDetails.qml)
target_compile_features(telemetry_qml_independent_details PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_independent_details PRIVATE TelemetryUX::configurator Qt6::Test)
# UX-4d: the Watchlist over a backend of someone's own - a plain item model and
# a facet that derives from WatchValues alone, no provider, session or protocol.
qt_add_executable(telemetry_qml_independent_watch IndependentWatch.cpp ../support/PanelFakes.hpp ../support/PressUnderChecks.hpp)
set_target_properties(telemetry_qml_independent_watch PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_independent_watch "independent-watch-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES IndependentWatch.qml)
target_compile_features(telemetry_qml_independent_watch PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_independent_watch PRIVATE TelemetryUX::configurator Qt6::Test)
qt_add_executable(telemetry_qml_trace_plot TracePlot.cpp)
set_target_properties(telemetry_qml_trace_plot PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_trace_plot "trace-plot-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES TracePlot.qml)
target_compile_features(telemetry_qml_trace_plot PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_trace_plot PRIVATE TelemetryUX::qt_connection Qt6::Test)
qt_add_executable(telemetry_qml_tree_actions TreeActions.cpp ../support/PanelFakes.hpp ../support/ScriptedWatch.hpp)
set_target_properties(telemetry_qml_tree_actions PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_tree_actions "tree-actions-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES TreeActions.qml)
target_compile_features(telemetry_qml_tree_actions PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_tree_actions PRIVATE TelemetryUX::qt_connection Qt6::Test)
qt_add_executable(telemetry_qml_theme ThemeTypes.cpp)
qt_add_resources(telemetry_qml_theme "theme-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ThemeTypes.qml)
target_compile_features(telemetry_qml_theme PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_theme PRIVATE TelemetryUX::configurator Qt6::Quick)
qt_add_executable(telemetry_qml_details_tree DetailsTree.cpp DetailsTreeChecks.inc ../support/PanelFakes.hpp)
set_target_properties(telemetry_qml_details_tree PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_details_tree "details-tree-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES DetailsTree.qml)
target_compile_features(telemetry_qml_details_tree PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_details_tree PRIVATE TelemetryUX::qt_connection Qt6::Test)
qt_add_executable(telemetry_qml_value_cell ValueCell.cpp)
qt_add_resources(telemetry_qml_value_cell "value-cell-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ValueCellStates.qml)
target_compile_features(telemetry_qml_value_cell PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_value_cell PRIVATE TelemetryUX::configurator Qt6::Test)
# One press, one step (UR-1): Ctrl+Z on every place of a window.
qt_add_executable(telemetry_qml_columns Columns.cpp)
set_target_properties(telemetry_qml_columns PROPERTIES AUTOMOC ON)
target_compile_features(telemetry_qml_columns PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_columns PRIVATE TelemetryUX::qt_connection Qt6::Test)
qt_add_executable(telemetry_qml_undo_keys UndoKeys.cpp ScriptSteps.hpp)
set_target_properties(telemetry_qml_undo_keys PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_undo_keys "undo-keys-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES UndoKeys.qml)
target_compile_features(telemetry_qml_undo_keys PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_undo_keys PRIVATE TelemetryUX::qt_connection Qt6::Test)
qt_add_executable(telemetry_qml_metadata_tree MetadataTree.cpp ../support/PanelFakes.hpp)
set_target_properties(telemetry_qml_metadata_tree PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_metadata_tree "metadata-tree-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES MetadataTree.qml)
target_compile_features(telemetry_qml_metadata_tree PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_metadata_tree PRIVATE TelemetryUX::qt_connection Qt6::Test)
# The Details layout spec's checks (one stack from the top, every structure
# shown, the Batch's split and list, the action's result seen) over real
# ValueModels made from a real descriptor.
qt_add_executable(telemetry_qml_details_layout DetailsLayout.cpp PathLabelChecks.hpp ../support/PanelFakes.hpp)
set_target_properties(telemetry_qml_details_layout PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_details_layout "details-layout-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES DetailsLayout.qml)
target_compile_features(telemetry_qml_details_layout PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_details_layout PRIVATE QT_NO_KEYWORDS)
target_link_libraries(telemetry_qml_details_layout PRIVATE TelemetryUX::qt_connection Telemetry::core Telemetry::workbench Qt6::Test)
# DF-1: the device's defaults under Details' table - the button, what stands
# beside it, Undo, the states - over the real provider of an in-process device.
qt_add_executable(telemetry_qml_details_defaults DetailsDefaults.cpp ../support/DynamicFixture.hpp)
qt_add_resources(telemetry_qml_details_defaults "details-defaults-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES DetailsDefaults.qml)
target_compile_features(telemetry_qml_details_defaults PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_details_defaults PRIVATE QT_NO_KEYWORDS)
target_link_libraries(telemetry_qml_details_defaults PRIVATE TelemetryUX::dynamic_configurator Telemetry::core
    Telemetry::encoded_server Telemetry::encoded_backend Qt6::Test)
# The Device tree design's checks (kinds, types, keys, find, memory) over a
# real EndpointModel made from a real descriptor.
qt_add_executable(telemetry_qml_device_tree_kinds DeviceTreeKinds.cpp ../support/EndpointModelTree.hpp ../support/PanelFakes.hpp ../support/ScriptedWatch.hpp)
set_target_properties(telemetry_qml_device_tree_kinds PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_device_tree_kinds "device-tree-kinds-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES DeviceTreeKinds.qml)
target_compile_features(telemetry_qml_device_tree_kinds PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_device_tree_kinds PRIVATE QT_NO_KEYWORDS)
target_link_libraries(telemetry_qml_device_tree_kinds PRIVATE TelemetryUX::qt_connection Telemetry::core Telemetry::workbench
    Telemetry::encoded_backend Qt6::Test)
# The designer's review of 20 November 2026 (section 14, part A): the path
# grammar, and the tree's groups inside groups over a model shaped as a
# group tree will be (counts, the indent step, the context line, find by
# path and type, the kinds filter, the path label).
qt_add_executable(telemetry_qml_device_tree_groups DeviceTreeGroups.cpp PathLabelChecks.hpp)
set_target_properties(telemetry_qml_device_tree_groups PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_device_tree_groups "device-tree-groups-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES DeviceTreeGroups.qml)
target_compile_features(telemetry_qml_device_tree_groups PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_device_tree_groups PRIVATE QT_NO_KEYWORDS)
target_link_libraries(telemetry_qml_device_tree_groups PRIVATE TelemetryUX::qt_connection Qt6::Test)
# Part B of that review and the tree's side of drag and drop (section 16),
# over real EndpointModels made from real descriptors v3.1: nested groups,
# scoped type names, the ceilings, attributes skipped, picking and drops.
qt_add_executable(telemetry_qml_device_tree_named DeviceTreeNamed.cpp ../support/EndpointModelTree.hpp ../support/ScriptedWatch.hpp)
set_target_properties(telemetry_qml_device_tree_named PROPERTIES AUTOMOC ON)
qt_add_resources(telemetry_qml_device_tree_named "device-tree-named-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES DeviceTreeNamed.qml)
target_compile_features(telemetry_qml_device_tree_named PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_device_tree_named PRIVATE QT_NO_KEYWORDS
    UX_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/../support/descriptors")
target_link_libraries(telemetry_qml_device_tree_named PRIVATE TelemetryUX::qt_connection Telemetry::core Telemetry::workbench
    Telemetry::encoded_backend Qt6::Test)
# The Watchlist's and the Batch's "+" completing in the one grammar (WL-10a),
# through the real provider of a TCP connection to the demo peer serving a
# group tree.
find_package(Qt6 6.12 REQUIRED COMPONENTS Network)
# modbus_server: the fixture's own Modbus map, served as modbus.bin (MB-1c).
find_package(Telemetry 1.0.0 CONFIG REQUIRED COMPONENTS tcp_server modbus_server)
qt_add_executable(telemetry_qml_path_completion PathCompletion.cpp
    ../../examples/inspector/DemoPeer.cpp ../../examples/inspector/TcpDemoServer.cpp)
target_compile_features(telemetry_qml_path_completion PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_path_completion PRIVATE QT_NO_KEYWORDS QT_NO_FOREACH)
# lib/dynamic_configurator: the export's internal header (ModbusExport.hpp), never installed,
# for reading back the workbook it writes.
target_include_directories(telemetry_qml_path_completion PRIVATE ../../examples/inspector ../../lib/dynamic_configurator)
target_link_libraries(telemetry_qml_path_completion PRIVATE TelemetryUX::qt_connection Telemetry::tcp_server
    Telemetry::modbus_server Qt6::Network Qt6::Quick Qt6::QuickControls2 Qt6::Test)
# Every menu that stands on a row, a chip or a line, its row taken away while it is open (SC-1), in the
# style whose menus are windows of their own.
qt_add_executable(telemetry_qml_row_menus RowMenus.cpp
    ../../examples/inspector/DemoPeer.cpp ../../examples/inspector/TcpDemoServer.cpp)
target_compile_features(telemetry_qml_row_menus PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_row_menus PRIVATE QT_NO_KEYWORDS QT_NO_FOREACH)
target_include_directories(telemetry_qml_row_menus PRIVATE ../../examples/inspector)
target_link_libraries(telemetry_qml_row_menus PRIVATE TelemetryUX::qt_connection TelemetryUX::style Telemetry::tcp_server
    Qt6::Network Qt6::Quick Qt6::QuickControls2 Qt6::Test)
# The Log's lines (LG-1): a Command, a refused write, a Service, a grouped
# warning and its resolution, over a real LogModel and ProblemsModel.
qt_add_executable(telemetry_qml_log_lines LogLines.cpp)
qt_add_resources(telemetry_qml_log_lines "log-lines-entry" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES LogLines.qml)
target_compile_features(telemetry_qml_log_lines PRIVATE cxx_std_20)
target_link_libraries(telemetry_qml_log_lines PRIVATE TelemetryUX::configurator Qt6::Test)
# VL-1, UX-1: the device's range, unit and default in the words every
# panel shows, over a descriptor the SDK's producer writes. No window.
qt_add_executable(telemetry_qml_value_limits ValueLimits.cpp)
target_compile_features(telemetry_qml_value_limits PRIVATE cxx_std_20)
target_compile_definitions(telemetry_qml_value_limits PRIVATE QT_NO_KEYWORDS)
target_link_libraries(telemetry_qml_value_limits PRIVATE TelemetryUX::qt_connection Telemetry::core Qt6::Core)
