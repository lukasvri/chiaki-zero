import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import "."
import "../controls" as C

// Slider with its value shown to the right (keyboard / D-pad: Left/Right change it, Up/Down move
// the focus). Same API as the per-page `component ValueSlider` it replaces:
//   ValueSlider { from: 0; to: 100; stepSize: 5; value: x; valueText: qsTr("%1 %").arg(x)
//                 onMoved: (v) => x = v }
// fillParent: false when placed inside another layout (that layout sizes it via Layout.fillWidth).
// firstInFocusChain / lastInFocusChain / sendOutput are passed to the slider.
RowLayout {
    id: vs
    property real from: 0
    property real to: 100
    property real stepSize: 1
    property real value: 0
    property string valueText: ""
    property bool fillParent: true
    property real valueWidth: 96 * Theme.s
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false
    readonly property alias slider: slider
    signal moved(real value)

    width: fillParent && parent ? parent.width : implicitWidth
    spacing: Theme.space3

    C.Slider {
        id: slider
        Layout.fillWidth: true
        from: vs.from
        to: vs.to
        stepSize: vs.stepSize
        snapMode: Slider.SnapAlways
        value: vs.value
        firstInFocusChain: vs.firstInFocusChain
        lastInFocusChain: vs.lastInFocusChain
        sendOutput: vs.sendOutput
        onMoved: vs.moved(value)
    }
    Label {
        Layout.preferredWidth: vs.valueWidth
        visible: vs.valueWidth > 0
        horizontalAlignment: Text.AlignRight
        text: vs.valueText
        color: vs.enabled ? Theme.text : Theme.textDisabled
        font.pixelSize: Theme.fontBody
        elide: Text.ElideRight
    }
}
