import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Templates as T

import "../ui"
import "../ui/FocusNav.js" as FocusNav

// Gamepad-aware combo box: Up/Down move the focus while closed, Return / Enter (controller Cross)
// opens it and picks the highlighted entry. Themed field with a chevron; the list opens on surface2
// with the current entry checked. Not editable (no screen uses an editable one).
ComboBox {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false

    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             implicitIndicatorHeight + topPadding + bottomPadding,
                             Theme.controlHeight + topInset + bottomInset)
    implicitContentWidthPolicy: ComboBox.WidestText
    topInset: 0
    bottomInset: 0
    leftInset: 0
    rightInset: 0
    topPadding: 0
    bottomPadding: 0
    leftPadding: Theme.space3
    rightPadding: Theme.space3 + (indicator ? indicator.width + Theme.space2 : 0)
    hoverEnabled: true

    background: Rectangle {
        implicitWidth: Math.round(140 * Theme.s)
        implicitHeight: Theme.controlHeight
        radius: Theme.radiusS
        color: !control.enabled ? Theme.fill
             : (control.down || control.popup.visible) ? Theme.fillPressed
             : control.hovered ? Theme.fillHover : Theme.fill
        border.width: 1
        border.color: control.popup.visible ? Theme.accent
                    : (control.enabled && control.hovered ? Theme.strokeStrong : Theme.stroke)
        opacity: control.enabled ? 1.0 : 0.6
        Behavior on color {
            enabled: control.visible
            ColorAnimation { duration: Theme.animFast }
        }
    }

    indicator: Icon {
        x: control.mirrored ? Theme.space3 : control.width - width - Theme.space3
        y: (control.height - height) / 2
        size: Theme.iconS
        source: "qrc:/icons/chevron-down.svg"
        color: control.enabled ? Theme.textSubtle : Theme.textDisabled
        rotation: control.popup.visible ? 180 : 0
        Behavior on rotation {
            enabled: control.visible
            NumberAnimation { duration: Theme.animFast; easing.type: Theme.easeOut }
        }
    }

    // TextInput based (like the style's own), so implicitContentWidthPolicy keeps working.
    contentItem: T.TextField {
        padding: 0
        text: control.editable ? control.editText : control.displayText
        enabled: control.editable
        autoScroll: control.editable
        readOnly: control.down
        inputMethodHints: control.inputMethodHints
        validator: control.validator
        selectByMouse: control.selectTextByMouse
        font: control.font
        color: control.enabled ? Theme.text : Theme.textDisabled
        selectionColor: Theme.accent
        selectedTextColor: Theme.textOnAccent
        verticalAlignment: Text.AlignVCenter
        background: null
    }

    delegate: T.ItemDelegate {
        id: entry
        width: ListView.view ? ListView.view.width : implicitWidth
        implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                                implicitContentWidth + leftPadding + rightPadding)
        implicitHeight: Math.max(Math.round(36 * Theme.s), implicitContentHeight + topPadding + bottomPadding)
        leftPadding: Theme.space3
        rightPadding: Theme.space3
        topPadding: Theme.space1
        bottomPadding: Theme.space1
        hoverEnabled: control.hoverEnabled
        highlighted: control.highlightedIndex === index
        text: control.textRole ? (Array.isArray(control.model) ? modelData[control.textRole] : model[control.textRole])
                               : modelData
        font: control.font
        readonly property bool current: control.currentIndex === index

        contentItem: Item {
            implicitWidth: entryText.implicitWidth + checkIcon.width + Theme.space2
            implicitHeight: Math.max(entryText.implicitHeight, checkIcon.height)
            Text {
                id: entryText
                anchors {
                    left: parent.left
                    right: checkIcon.left
                    rightMargin: Theme.space2
                    verticalCenter: parent.verticalCenter
                }
                text: entry.text
                font: entry.font
                color: entry.current ? Theme.accent : Theme.text
                elide: Text.ElideRight
            }
            Icon {
                id: checkIcon
                anchors {
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                }
                size: Theme.iconS
                source: "qrc:/icons/check.svg"
                color: Theme.accent
                visible: entry.current
            }
        }
        background: Rectangle {
            radius: Theme.radiusXS
            color: entry.down ? Theme.accentSubtleHover
                 : (entry.highlighted || entry.hovered) ? Theme.accentSubtle : "transparent"
        }
    }

    popup: T.Popup {
        y: control.height + Theme.space1
        width: control.width
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding,
                         control.Window.height - topMargin - bottomMargin)
        topMargin: Theme.space3
        bottomMargin: Theme.space3
        padding: Theme.space1
        font: control.font

        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: Theme.animFast; easing.type: Theme.easeOut }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: Theme.durInstant }
        }

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        background: Rectangle {
            radius: Theme.radiusM
            color: Theme.surface2
            border.width: 1
            border.color: Theme.strokeStrong
            Elevation {
                level: 2
            }
        }
    }

    FocusRing {
        target: control.background
        shown: control.visualFocus && !control.popup.visible
    }

    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
            // closed: move along the focus chain (always accepted, the list must not change)
            if (!popup.visible) {
                const forward = event.key === Qt.Key_Down;
                if (!(forward ? lastInFocusChain : firstInFocusChain))
                    FocusNav.moveFocus(control, forward);
                if (!sendOutput)
                    event.accepted = true;
            }
            break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (event.modifiers & Qt.ControlModifier)
                break; // Ctrl+Enter is the dialog's accept shortcut
            if (popup.visible) {
                activated(highlightedIndex);
                popup.close();
            } else {
                popup.open();
            }
            event.accepted = true;
            break;
        }
    }

    Keys.onReleased: (event) => {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
            event.accepted = true;
    }
}
