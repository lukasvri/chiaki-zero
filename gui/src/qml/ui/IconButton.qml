import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T

import "."

// Small icon-only button (reset, close, more, ...): 32*s visual, the mouse / touch hit area is
// extended to Theme.touchMin (44*s) without taking more layout space.
//   IconButton { iconSource: "qrc:/icons/reset.svg"; tooltip: qsTr("Reset"); onClicked: ... }
// Not in the focus chain by default (focusPolicy: Qt.NoFocus): these are mouse shortcuts for actions
// that also have a key (e.g. Delete resets a setting row). With a focus policy it shows the FocusRing.
T.AbstractButton {
    id: control
    property url iconSource
    property string tooltip: ""
    property color tone: Theme.textSubtle
    property real size: Theme.controlHeightSmall
    property real iconSize: Theme.iconM

    readonly property bool active: hovered || area.containsMouse
    readonly property bool pressedVisual: down || area.pressed

    implicitWidth: size
    implicitHeight: size
    padding: 0
    focusPolicy: Qt.NoFocus
    hoverEnabled: true

    background: Rectangle {
        radius: Theme.radiusS
        color: !control.enabled ? "transparent"
             : control.pressedVisual ? Theme.fillPressed
             : control.active ? Theme.fillHover : "transparent"
        Behavior on color {
            enabled: control.visible
            ColorAnimation { duration: Theme.animFast }
        }
    }

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            size: control.iconSize
            source: control.iconSource
            color: !control.enabled ? Theme.textDisabled : (control.active ? Theme.text : control.tone)
        }
    }

    // Larger hit area than the visual (touch screens, mouse on a TV).
    MouseArea {
        id: area
        anchors.fill: parent
        anchors.margins: -Math.max(0, (Theme.touchMin - Math.min(control.width, control.height)) / 2)
        enabled: control.enabled
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: control.clicked()
    }

    FocusRing {
        target: control.background
        shown: control.visualFocus
    }

    ToolTip.visible: control.tooltip.length > 0 && control.active
    ToolTip.delay: 500
    ToolTip.text: control.tooltip
}
