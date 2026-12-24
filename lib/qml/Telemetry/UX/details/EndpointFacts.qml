// The endpoint's facts beside its table (DE-3): a label and its fact, one a
// line, a long one wrapped. The first stands level with the table's heading.
// The same width for every Field, Command and Service, so the eye finds the ID
// where it was. MIT.
import QtQuick
import QtQuick.Controls

Item {
    id: facts
    objectName: "endpointFacts"
    // [{label, text, tip, menu}]: tip, more to say on hover; menu, a
    // right-click asks for its menu.
    property var list: []
    signal menuRequested()

    readonly property int pitch: Math.round(Type.bodyPixels * 1.35)
    readonly property real labelWidth: Math.round(Type.bodyPixels * 4.5)
    implicitHeight: column.y + column.implicitHeight
    Column {
        id: column
        y: Math.round((Type.rowHeight - facts.pitch) / 2)
        width: parent.width
        Repeater {
            model: facts.list
            Item {
                id: fact
                required property var modelData
                readonly property string tip: typeof modelData.tip === "string" ? modelData.tip : ""
                width: column.width
                height: factText.implicitHeight
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("%1: %2").arg(modelData.label).arg(modelData.text)
                Accessible.description: tip
                Label {
                    objectName: "factLabel"
                    width: facts.labelWidth
                    height: facts.pitch
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    font.pointSize: Type.caption
                    color: Theme.textMuted
                    text: fact.modelData.label
                    Accessible.ignored: true
                }
                Column {
                    id: factText
                    x: facts.labelWidth
                    width: fact.width - x
                    // A line of its own for every line of the fact, on the same pitch.
                    Repeater {
                        model: fact.modelData.text.split("\n")
                        Label {
                            required property string modelData
                            objectName: "factText"
                            width: factText.width
                            height: lineCount * facts.pitch
                            verticalAlignment: Text.AlignVCenter
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            lineHeightMode: lineCount > 1 ? Text.FixedHeight : Text.ProportionalHeight
                            lineHeight: lineCount > 1 ? facts.pitch : 1
                            font.pointSize: Type.caption
                            color: Theme.textSecondary
                            text: modelData
                            Accessible.ignored: true
                        }
                    }
                }
                HoverHandler { id: factHover }
                PlainToolTip {
                    delay: 700
                    visible: factHover.hovered && fact.tip.length > 0
                    text: fact.tip
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    enabled: fact.modelData.menu === true
                    onTapped: facts.menuRequested()
                }
            }
        }
    }
}
