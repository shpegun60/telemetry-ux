// A compact spin box: the Basic one, a control high, with square step buttons
// of the same height.
import QtQuick
import QtQuick.Controls.Basic as Basic
import Telemetry.UX

Basic.SpinBox {
    id: control
    implicitHeight: Type.controlHeight
    Binding { target: control.up.indicator; property: "implicitWidth"; value: Type.controlHeight }
    Binding { target: control.up.indicator; property: "implicitHeight"; value: Type.controlHeight }
    Binding { target: control.down.indicator; property: "implicitWidth"; value: Type.controlHeight }
    Binding { target: control.down.indicator; property: "implicitHeight"; value: Type.controlHeight }
}
