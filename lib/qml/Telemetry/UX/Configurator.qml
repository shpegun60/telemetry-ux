// Authors: Ruslan Kovtun (shpegun60), codexAi. SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

// Presentation only: the caller owns this provider, its models and all I/O.
Control {
    id: configurator
    // Optional: a host hands the facets below one by one, or the provider that
    // has them all (UX-4c). The Watchlist and the Batch still come from it.
    property var provider: null
    // The selected endpoint, as Details shows it (see EndpointDetails).
    property EndpointDetails details: provider && provider.details ? provider.details : null
    // The device's tree.
    property DeviceTree tree: provider && provider.tree ? provider.tree : null
    // The device's Modbus map and the declarations of its values.
    property ModbusMap modbusMap: provider && provider.modbusMap ? provider.modbusMap : null
    property ValueDeclarations declarations: provider && provider.declarations ? provider.declarations : null
    property bool watchlistVisible: true
    property bool batchVisible: true
    property Component headerComponent: null
    property Component footerComponent: null
    padding: 0
    background: Rectangle { color: configurator.palette.window }
    // ScrollView's width depends on the host allocation. Keep the preferred
    // width independent so an enclosing RowLayout cannot feed its own width
    // back into its size hints (a polish loop on Qt 6.4).
    implicitWidth: 640
    implicitHeight: contentItem.implicitHeight
    // The Theme's roles, as ThemedPane writes them: a Pane here changes the geometry the layout check holds.
    palette.window: Theme.surfaceWindow
    palette.windowText: Theme.textPrimary
    palette.base: Theme.surface
    palette.alternateBase: Theme.surfaceAlternate
    palette.text: Theme.textPrimary
    palette.button: Theme.buttonFill
    palette.buttonText: Theme.textPrimary
    palette.highlight: Theme.stateSelected
    palette.highlightedText: Theme.selectedForeground
    palette.placeholderText: Theme.textMuted
    palette.mid: Theme.outline
    palette.midlight: Theme.buttonFill
    palette.light: Theme.buttonFillPressed
    palette.dark: Theme.surfaceBar
    palette.shadow: Theme.shadow
    palette.toolTipBase: Theme.surface
    palette.toolTipText: Theme.textPrimary

    contentItem: ScrollView {
        id: workspaceScroll
        objectName: "configuratorScroll"
        clip: true
        contentWidth: availableWidth
        contentHeight: workspace.height
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: workspace
            width: workspaceScroll.availableWidth
            height: implicitHeight
            spacing: Type.groupSpacing
            readonly property int visibleRows: 2 + Number(headerLoader.visible) + Number(watchLoader.visible)
                + Number(batchLoader.visible) + Number(footerLoader.visible)
            readonly property real auxiliaryHeight: (headerLoader.visible ? headerLoader.implicitHeight : 0)
                + (watchLoader.visible ? watchLoader.implicitHeight : 0)
                + (batchLoader.visible ? batchLoader.implicitHeight : 0)
                + connectionStatus.implicitHeight + (footerLoader.visible ? footerLoader.implicitHeight : 0)
                + spacing * (visibleRows - 1)
            Loader { id: headerLoader; Layout.fillWidth: true; active: configurator.headerComponent !== null; visible: active; sourceComponent: configurator.headerComponent }
            SplitView {
                objectName: "primaryWorkspace"
                Layout.fillWidth: true
                // Advanced panels may grow below this workspace, never consume it.
                Layout.minimumHeight: 400
                Layout.preferredHeight: Math.max(400, configurator.availableHeight - workspace.auxiliaryHeight)
                orientation: Qt.Horizontal
                EndpointTreePanel {
                    provider: configurator.provider
                    tree: configurator.tree
                    modbusMap: configurator.modbusMap
                    declarations: configurator.declarations
                    palette: configurator.palette
                    SplitView.preferredWidth: 300
                    SplitView.minimumWidth: 220
                }
                EndpointPanel {
                    provider: configurator.provider
                    details: configurator.details
                    tree: configurator.tree
                    modbusMap: configurator.modbusMap
                    declarations: configurator.declarations
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 360
                }
            }
            Loader {
                id: watchLoader
                Layout.fillWidth: true
                Layout.preferredHeight: item ? item.implicitHeight : 0
                Layout.minimumHeight: Layout.preferredHeight
                active: !!configurator.provider && configurator.provider.watchlist !== undefined && configurator.provider.watchlist !== null
                visible: configurator.watchlistVisible && active
                sourceComponent: Component { WatchlistPanel { provider: configurator.provider; palette: configurator.palette } }
            }
            Loader {
                id: batchLoader
                Layout.fillWidth: true
                Layout.preferredHeight: item ? item.implicitHeight : 0
                Layout.minimumHeight: Layout.preferredHeight
                active: !!configurator.provider && configurator.provider.batchItems !== undefined && configurator.provider.batchItems !== null
                visible: configurator.batchVisible && active
                sourceComponent: Component { BatchPanel { provider: configurator.provider } }
            }
            Label {
                id: connectionStatus
                textFormat: Text.PlainText
                objectName: "statusLabel"
                text: configurator.provider ? configurator.provider.statusText : ""
                color: configurator.details && configurator.details.connected ? Theme.success : Theme.textSecondary
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            Loader { id: footerLoader; Layout.fillWidth: true; active: configurator.footerComponent !== null; visible: active; sourceComponent: configurator.footerComponent }
        }
    }
    Connections {
        target: configurator.Window.window
        function onActiveFocusItemChanged() {
            const focused = configurator.Window.window.activeFocusItem
            let ancestor = focused
            while (ancestor && ancestor !== workspace)
                ancestor = ancestor.parent
            if (!ancestor)
                return
            // Keyboard navigation must reveal controls below the main workspace.
            const viewport = workspaceScroll.contentItem
            const position = focused.mapToItem(workspace, 0, 0)
            let offset = viewport.contentY
            if (position.y < offset)
                offset = position.y
            else if (position.y + focused.height > offset + viewport.height)
                offset = position.y + focused.height - viewport.height
            viewport.contentY = Math.max(0, Math.min(offset, viewport.contentHeight - viewport.height))
        }
    }
}
