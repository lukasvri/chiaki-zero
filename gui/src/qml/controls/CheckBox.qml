import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import "../ui"
import "../ui/FocusNav.js" as FocusNav

// Gamepad-aware check box, drawn as a switch by default (switchStyle: false gives a check box).
// The text stays to the right of the indicator, so `text: checked ? qsTr("On") : qsTr("Off")` works.
// Up/Down move the focus (firstInFocusChain / lastInFocusChain / sendOutput), Return / Enter
// (controller Cross) toggles. Keyboard / controller focus shows the FocusRing around the indicator.
CheckBox {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false
    // false: the instance handles every key itself (legacy screens with their own grid navigation)
    property bool handleKeys: true
    property bool switchStyle: true

    // Indicator / text height plus the Theme minimum (only larger in TV mode).
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding,
                             Theme.controlHeight + topInset + bottomInset)
    topPadding: Theme.space1
    bottomPadding: Theme.space1
    leftPadding: Theme.space1
    rightPadding: Theme.space1
    spacing: Theme.space3
    hoverEnabled: true

    indicator: Rectangle {
        id: track
        implicitWidth: control.switchStyle ? Math.round(40 * Theme.s) : Math.round(20 * Theme.s)
        implicitHeight: control.switchStyle ? Math.round(22 * Theme.s) : Math.round(20 * Theme.s)
        x: control.text ? (control.mirrored ? control.width - width - control.rightPadding : control.leftPadding)
                        : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: control.switchStyle ? height / 2 : Theme.radiusXS
        color: {
            if (control.checked)
                return !control.enabled ? Theme.alpha(Theme.accent, 0.35)
                                        : (control.down ? Theme.accentPressed
                                                        : (control.hovered ? Theme.accentHover : Theme.accent));
            return control.enabled && control.hovered ? Theme.fillHover : Theme.fill;
        }
        border.width: control.checked ? 0 : 1
        border.color: control.enabled ? Theme.outline : Theme.alpha(Theme.outline, 0.5)
        Behavior on color {
            enabled: control.visible
            ColorAnimation { duration: Theme.animFast }
        }

        // switch knob
        Rectangle {
            visible: control.switchStyle
            width: Math.round(16 * Theme.s)
            height: width
            radius: width / 2
            y: (parent.height - height) / 2
            x: control.checked ? parent.width - width - (parent.height - height) / 2 : (parent.height - height) / 2
            color: control.checked ? Theme.textOnAccent : (control.enabled ? Theme.textSubtle : Theme.textDisabled)
            Behavior on x {
                enabled: control.visible
                NumberAnimation { duration: Theme.animFast; easing.type: Theme.easeOut }
            }
        }

        // check box tick
        Icon {
            visible: !control.switchStyle && control.checked
            anchors.centerIn: parent
            size: Math.round(parent.width * 0.8)
            source: "qrc:/icons/check.svg"
            color: Theme.textOnAccent
        }
    }

    contentItem: Text {
        leftPadding: control.indicator && !control.mirrored ? control.indicator.width + control.spacing : 0
        rightPadding: control.indicator && control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: control.enabled ? Theme.text : Theme.textDisabled
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }

    FocusRing {
        target: control.indicator
        shown: control.visualFocus
    }

    Keys.onPressed: (event) => {
        if (!control.handleKeys)
            return;
        if (FocusNav.handleUpDown(control, event))
            return;
        if (FocusNav.isActivate(event)) {
            if (event.modifiers & Qt.ControlModifier)
                return; // Ctrl+Enter is the dialog's accept shortcut
            if (visualFocus) {
                toggle();
                // toggle() alone does not emit toggled(), and the settings pages listen to onToggled
                toggled();
                clicked();
            }
            event.accepted = true;
        }
    }
}
