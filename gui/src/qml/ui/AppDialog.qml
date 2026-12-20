import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import "."

// Themed modal dialog: centred in the window overlay, surface3 card with a soft shadow, dark scrim,
// title in fontTitleLarge, short scale + fade on open. Put the content in it like in a Dialog.
//   AppDialog { title: qsTr("Restart now?"); restoreFocusItem: someButton; Label { ... } }
// restoreFocusItem: gets the focus back after the dialog closed (when autoRestoreFocus).
// Esc / Circle and a click outside close it (closePolicy), like the stock Dialog.
Dialog {
    id: dialog
    property Item restoreFocusItem
    property bool autoRestoreFocus: true
    property real maxContentWidth: Math.round(560 * Theme.s)

    // Centred on the app's root item, not on Overlay.overlay: in this offscreen (render control)
    // window the overlay can report size 0, which put the dialog half outside the top-left corner
    // and made its size loop. A dialog that sets `parent` itself keeps that.
    anchors.centerIn: parent !== Overlay.overlay ? parent : undefined
    Component.onCompleted: {
        let p = parent;
        if (!p || p === Overlay.overlay)
            return;
        while (p.parent && p.parent.parent)
            p = p.parent;
        parent = p;
    }
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    padding: Theme.space6
    topPadding: title.length > 0 ? Theme.space4 : Theme.space6
    font.pixelSize: Theme.fontBody
    Material.roundedScale: Material.LargeScale

    onClosed: {
        if (autoRestoreFocus && restoreFocusItem && restoreFocusItem.visible)
            restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
    }

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"; from: 0.0; to: 1.0; duration: Theme.animMed
                easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveEmphasized
            }
            NumberAnimation {
                property: "scale"; from: 0.96; to: 1.0; duration: Theme.animMed
                easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveEmphasized
            }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: Theme.animFast; easing.type: Theme.easeIn }
    }

    background: Rectangle {
        radius: Theme.radiusL
        color: Theme.surface3
        border.width: 1
        border.color: Theme.strokeStrong
        Elevation {
            level: 3
        }
    }

    // Own footer: the Material DialogButtonBox paints its own grey strip in another radius.
    footer: DialogButtonBox {
        visible: count > 0
        padding: Theme.space6
        topPadding: 0
        spacing: Theme.space2
        background: null
    }

    header: Item {
        visible: dialog.title.length > 0
        implicitWidth: Math.min(titleLabel.implicitWidth, dialog.maxContentWidth) + 2 * Theme.space6
        implicitHeight: titleLabel.height + Theme.space6

        Label {
            id: titleLabel
            x: Theme.space6
            y: Theme.space6
            width: parent.width - 2 * Theme.space6
            text: dialog.title
            font.pixelSize: Theme.fontTitleLarge
            font.weight: Theme.weightSemibold
            color: Theme.text
            wrapMode: Text.Wrap
        }
    }
}
