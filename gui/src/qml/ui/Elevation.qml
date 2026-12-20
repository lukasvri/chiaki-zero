import QtQuick

import "."

// Soft shadow behind a card, in plain QML (a few stacked translucent rounded rectangles: no shader,
// no layer, nothing animated). Put it inside the card; it fills the card and draws below it:
//   Rectangle { id: card; color: Theme.surface1; radius: Theme.radiusM; Elevation { level: 1 } }
// level: 1 = cards, 2 = menus / popups / toasts, 3 = dialogs. The card must be opaque.
Item {
    id: elevation
    property int level: 1
    property real radius: parent && parent.radius !== undefined ? parent.radius : Theme.radiusM

    readonly property int layers: level >= 3 ? 5 : (level === 2 ? 4 : 2)
    readonly property real step: (level >= 3 ? 3 : (level === 2 ? 2 : 1)) * Theme.s
    readonly property real offsetY: (level >= 3 ? 4 : (level === 2 ? 2 : 1)) * Theme.s
    readonly property real layerAlpha: level >= 3 ? 0.14 : (level === 2 ? 0.16 : 0.20)

    anchors.fill: parent
    z: -1

    Repeater {
        model: elevation.layers

        Rectangle {
            required property int index
            readonly property real spread: (index + 1) * elevation.step
            x: -spread
            y: -spread + elevation.offsetY
            width: elevation.width + 2 * spread
            height: elevation.height + 2 * spread
            radius: elevation.radius + spread
            color: Qt.rgba(0, 0, 0, elevation.layerAlpha)
        }
    }
}
