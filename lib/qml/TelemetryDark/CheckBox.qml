// A compact check box: the Basic one with its box and room sized from the
// type scale, so it stays in proportion to its label at every zoom. One that
// cannot be ticked is quieter in its frame, its mark and its words, as the
// radio button.
import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl
import Telemetry.UX

T.CheckBox {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding)

    padding: Type.tight
    spacing: Type.spacing

    indicator: Rectangle {
        implicitWidth: Type.checkSize
        implicitHeight: Type.checkSize
        x: control.text ? (control.mirrored ? control.width - width - control.rightPadding : control.leftPadding)
                        : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: 2
        color: control.down ? control.palette.light : control.palette.base
        border.width: control.visualFocus ? 2 : 1
        // The focus ring's own colour: the palette's highlight is the
        // selection's quiet fill, 2.4:1 on the window, too faint for focus.
        border.color: control.visualFocus ? Theme.focusRing : control.enabled ? control.palette.mid : Theme.outlineVariant
        readonly property color markColor: control.enabled ? control.palette.text : Theme.textDisabled
        // The tick is drawn, as RowCheckBox's is, not taken from Qt's own images.
        Text {
            anchors.centerIn: parent
            text: "✓"
            font.pixelSize: Math.round(parent.width * 0.85)
            font.bold: true
            color: parent.markColor
            visible: control.checkState === Qt.Checked
        }
        Rectangle {
            anchors.centerIn: parent
            width: Math.round(parent.width * 0.55)
            height: 2
            color: parent.markColor
            visible: control.checkState === Qt.PartiallyChecked
        }
    }

    contentItem: CheckLabel {
        leftPadding: control.indicator && !control.mirrored ? control.indicator.width + control.spacing : 0
        rightPadding: control.indicator && control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: control.enabled ? control.palette.windowText : Theme.textDisabled
    }
}
