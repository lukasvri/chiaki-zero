import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import "../ui"
import "../ui/FocusNav.js" as FocusNav

// Gamepad-aware button: Up/Down move the focus along the focus chain, Return / Enter (controller
// Cross) clicks. Themed like a secondary AppButton (fill + hairline); keyboard / controller focus
// shows the FocusRing. Grows with Theme.controlHeight in TV mode.
// AppButton builds on this file and replaces the background with its own kinds.
Button {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false
    // false: the instance handles every key itself (legacy screens with their own grid navigation)
    property bool handleKeys: true

    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             Theme.controlHeight + topInset + bottomInset)
    topInset: 0
    bottomInset: 0
    leftInset: 0
    rightInset: 0
    topPadding: Theme.space2
    bottomPadding: Theme.space2
    leftPadding: Theme.space4
    rightPadding: Theme.space4
    flat: true
    hoverEnabled: true
    font.capitalization: Font.MixedCase
    font.weight: Theme.weightMedium
    Material.foreground: enabled ? Theme.text : Theme.textDisabled
    Material.roundedScale: Material.SmallScale

    // press feedback (mouse / touch)
    scale: down ? 0.98 : 1.0
    Behavior on scale {
        enabled: control.visible
        NumberAnimation { duration: Theme.durInstant; easing.type: Theme.easeOut }
    }

    background: Rectangle {
        implicitWidth: Math.round(64 * Theme.s)
        implicitHeight: Theme.controlHeight
        radius: Theme.radiusS
        color: !control.enabled ? Theme.fill
             : control.down ? Theme.fillPressed
             : control.hovered ? Theme.fillHover : Theme.fill
        border.width: 1
        border.color: control.enabled && control.hovered ? Theme.strokeStrong : Theme.stroke
        opacity: control.enabled ? 1.0 : 0.6
        Behavior on color {
            enabled: control.visible
            ColorAnimation { duration: Theme.animFast }
        }
    }

    FocusRing {
        target: control.background
        shown: control.visualFocus
    }

    Component.onDestruction: {
        if (visualFocus) {
            let item = nextItemInFocusChain();
            if (item)
                item.forceActiveFocus(Qt.TabFocusReason);
        }
    }

    Keys.onPressed: (event) => {
        if (!control.handleKeys)
            return;
        if (FocusNav.handleUpDown(control, event))
            return;
        if (FocusNav.isActivate(event)) {
            if (event.modifiers & Qt.ControlModifier)
                return; // Ctrl+Enter is the dialog's accept shortcut
            if (visualFocus)
                clicked();
            event.accepted = true;
        }
    }
}
