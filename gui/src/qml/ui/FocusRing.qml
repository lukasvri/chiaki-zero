import QtQuick

import "."

// Keyboard / controller focus ring, drawn OUTSIDE the target with a small gap, so it reads on any
// fill (also on accent buttons). Show it for visualFocus only (keyboard / controller), never on a
// mouse click:
//   FocusRing { shown: control.visualFocus }                  // target = parent
//   FocusRing { target: handle; shown: control.visualFocus }  // target must be the parent or a sibling
// radius: the target's corner radius (the ring adds the gap and its own width to it).
Item {
    id: ring
    property Item target: parent
    property bool shown: false
    property real radius: target && target.radius !== undefined ? target.radius : Theme.radiusS
    property real gap: Theme.focusGap
    property color color: Theme.focusRing
    readonly property real offset: gap + Theme.focusWidth

    anchors.fill: target
    z: 100
    opacity: shown ? 1.0 : 0.0
    visible: opacity > 0

    Behavior on opacity {
        NumberAnimation { duration: Theme.durInstant }
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: -ring.offset
        radius: ring.radius > 0 ? ring.radius + ring.offset : 0
        color: "transparent"
        border.width: Theme.focusWidth
        border.color: ring.color
        antialiasing: true
    }
}
