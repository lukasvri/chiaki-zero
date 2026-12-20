import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import "../ui"
import "../ui/FocusNav.js" as FocusNav

// Gamepad-aware slider: Up/Down move the focus (firstInFocusChain / lastInFocusChain / sendOutput),
// Left/Right change the value (Slider's own keys). Thin track with an accent fill and a round handle;
// keyboard / controller focus shows the FocusRing around the handle. Horizontal only.
Slider {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitHandleWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitHandleHeight + topPadding + bottomPadding,
                             Theme.controlHeight)
    padding: Theme.space1
    hoverEnabled: true

    background: Rectangle {
        x: control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        implicitWidth: Math.round(200 * Theme.s)
        implicitHeight: Math.max(2, Math.round(4 * Theme.s))
        width: control.availableWidth
        height: implicitHeight
        radius: height / 2
        color: Theme.fillSelected

        Rectangle {
            width: control.visualPosition * parent.width
            height: parent.height
            radius: parent.radius
            color: control.enabled ? Theme.accent : Theme.textDisabled
        }
    }

    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + (control.availableHeight - height) / 2
        implicitWidth: Math.round(18 * Theme.s)
        implicitHeight: implicitWidth
        radius: width / 2
        color: control.enabled ? Theme.text : Theme.textDisabled
        border.width: control.enabled && (control.hovered || control.pressed) ? 3 : 0
        border.color: Theme.accent
        scale: control.pressed ? 1.1 : 1.0
        Behavior on scale {
            enabled: control.visible
            NumberAnimation { duration: Theme.durInstant; easing.type: Theme.easeOut }
        }
    }

    FocusRing {
        target: control.handle
        shown: control.visualFocus
    }

    Keys.onPressed: (event) => FocusNav.handleUpDown(control, event)
}
