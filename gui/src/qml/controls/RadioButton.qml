import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import "../ui"
import "../ui/FocusNav.js" as FocusNav

// Gamepad-aware radio button (same look and key handling as controls/CheckBox.qml).
RadioButton {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false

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
        implicitWidth: Math.round(20 * Theme.s)
        implicitHeight: implicitWidth
        x: control.text ? (control.mirrored ? control.width - width - control.rightPadding : control.leftPadding)
                        : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: width / 2
        color: control.enabled && control.hovered ? Theme.fillHover : Theme.fill
        border.width: control.checked ? 2 : 1
        border.color: !control.enabled ? Theme.alpha(Theme.outline, 0.5)
                                       : (control.checked ? Theme.accent : Theme.outline)

        Rectangle {
            anchors.centerIn: parent
            width: Math.round(parent.width * 0.5)
            height: width
            radius: width / 2
            visible: control.checked
            color: control.enabled ? Theme.accent : Theme.textDisabled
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
        if (FocusNav.handleUpDown(control, event))
            return;
        if (FocusNav.isActivate(event)) {
            if (event.modifiers & Qt.ControlModifier)
                return; // Ctrl+Enter is the dialog's accept shortcut
            if (visualFocus) {
                toggle();
                toggled();
            }
            event.accepted = true;
        }
    }
}
