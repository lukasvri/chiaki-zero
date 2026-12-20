pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

import "."

// DualSense outline with clickable hotspots, for the key binding page.
//
//   DualSenseDiagram {
//       highlightedAction: "CROSS"                 // drawn in the accent colour (e.g. the focused row)
//       boundText: ({ CROSS: "Space", R2: "Left mouse button" })   // tooltip text; bound hotspots are tinted
//       actionLabel: (a) => qsTr(...)              // optional label function for tooltips
//       onActionClicked: (action) => ...
//   }
//
// Mouse only (hover + click). Keyboard / controller users use the binding list next to it.
Item {
    id: diagram

    property string highlightedAction: ""
    property var boundText: ({})
    property var actionLabel: null
    signal actionClicked(string action)

    // Coordinates are in the outline's 320 x 200 space, shifted down 16 for the L2 / R2 pills.
    readonly property real k: Math.min(width / 320, height / 216)
    readonly property real ox: (width - 320 * k) / 2
    readonly property real oy: (height - 216 * k) / 2

    implicitWidth: 320 * 1.5 * Theme.s
    implicitHeight: 216 * 1.5 * Theme.s

    readonly property var hotspots: [
        // action, x, y, w, h, round (circle)
        { a: "L2", x: 62, y: 1, w: 50, h: 12, r: false },
        { a: "R2", x: 208, y: 1, w: 50, h: 12, r: false },
        { a: "L1", x: 58, y: 28, w: 58, h: 12, r: false },
        { a: "R1", x: 204, y: 28, w: 58, h: 12, r: false },
        { a: "TOUCHPAD", x: 118, y: 52, w: 84, h: 52, r: false },
        { a: "CREATE", x: 100, y: 56, w: 12, h: 18, r: false },
        { a: "OPTIONS", x: 208, y: 56, w: 12, h: 18, r: false },
        { a: "DPAD_UP", x: 62, y: 78, w: 12, h: 10, r: false },
        { a: "DPAD_DOWN", x: 62, y: 100, w: 12, h: 10, r: false },
        { a: "DPAD_LEFT", x: 52, y: 88, w: 10, h: 12, r: false },
        { a: "DPAD_RIGHT", x: 74, y: 88, w: 10, h: 12, r: false },
        { a: "TRIANGLE", x: 249, y: 71, w: 14, h: 14, r: true },
        { a: "CIRCLE", x: 265, y: 87, w: 14, h: 14, r: true },
        { a: "CROSS", x: 249, y: 103, w: 14, h: 14, r: true },
        { a: "SQUARE", x: 233, y: 87, w: 14, h: 14, r: true },
        { a: "L3", x: 103, y: 117, w: 22, h: 22, r: true },
        { a: "R3", x: 195, y: 117, w: 22, h: 22, r: true },
        { a: "LS_UP", x: 108, y: 104, w: 12, h: 9, r: false },
        { a: "LS_DOWN", x: 108, y: 143, w: 12, h: 9, r: false },
        { a: "LS_LEFT", x: 90, y: 122, w: 9, h: 12, r: false },
        { a: "LS_RIGHT", x: 129, y: 122, w: 9, h: 12, r: false },
        { a: "RS_UP", x: 200, y: 104, w: 12, h: 9, r: false },
        { a: "RS_DOWN", x: 200, y: 143, w: 12, h: 9, r: false },
        { a: "RS_LEFT", x: 182, y: 122, w: 9, h: 12, r: false },
        { a: "RS_RIGHT", x: 221, y: 122, w: 9, h: 12, r: false },
        { a: "PS", x: 153, y: 121, w: 14, h: 14, r: true },
        { a: "MIC", x: 150, y: 140, w: 20, h: 9, r: false }
    ]

    function labelFor(action) {
        if (typeof actionLabel === "function")
            return actionLabel(action);
        return action;
    }

    // L2 / R2 (not part of the outline image)
    Repeater {
        model: [62, 208]
        delegate: Rectangle {
            required property var modelData
            x: diagram.ox + modelData * diagram.k
            y: diagram.oy + 2 * diagram.k
            width: 50 * diagram.k
            height: 10 * diagram.k
            radius: height / 2
            color: "transparent"
            border.color: Theme.textSubtle
            border.width: Math.max(1, 2 * diagram.k)
        }
    }

    Image {
        x: diagram.ox
        y: diagram.oy + 16 * diagram.k
        width: 320 * diagram.k
        height: 200 * diagram.k
        source: "qrc:/icons/dualsense-outline.svg"
        sourceSize.width: width
        sourceSize.height: height
        opacity: 0.55
        smooth: true
    }

    Repeater {
        model: diagram.hotspots
        delegate: Rectangle {
            id: spot
            required property var modelData
            readonly property string action: modelData.a
            readonly property bool bound: (diagram.boundText[action] || "").length > 0
            readonly property bool lit: spotMouse.containsMouse || diagram.highlightedAction === action
            x: diagram.ox + modelData.x * diagram.k
            y: diagram.oy + modelData.y * diagram.k
            width: modelData.w * diagram.k
            height: modelData.h * diagram.k
            radius: modelData.r ? width / 2 : Math.min(width, height) / 3
            color: lit ? Theme.accent : (bound ? Theme.accentSoft : "transparent")
            opacity: lit ? 0.85 : 1.0
            border.width: lit ? 0 : (bound ? 1 : 0)
            border.color: Qt.rgba(0, 0.655, 1, 0.5)
            Behavior on color { ColorAnimation { duration: Theme.animFast } }

            MouseArea {
                id: spotMouse
                anchors.fill: parent
                anchors.margins: -2
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: diagram.actionClicked(spot.action)
            }
            ToolTip.visible: spotMouse.containsMouse
            ToolTip.delay: 250
            ToolTip.text: {
                const name = diagram.labelFor(spot.action);
                const keys = diagram.boundText[spot.action] || "";
                return keys.length > 0 ? name + ": " + keys : qsTr("%1: not bound").arg(name);
            }
        }
    }
}
