import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import "."

// Themed context menu: surface2 card with a soft shadow, radiusM, 36*s rows (use AppMenuItem and
// AppMenuSeparator inside; a plain MenuItem works too but keeps the Material look).
//   AppMenu { id: menu; AppMenuItem { text: qsTr("Play"); onTriggered: ... }
//             AppMenuSeparator {}
//             AppMenuItem { text: qsTr("Delete…"); danger: true } }
Menu {
    id: menu

    padding: Theme.space1
    margins: Theme.space2
    font.pixelSize: Theme.fontBody
    Material.roundedScale: Material.MediumScale

    delegate: AppMenuItem {}

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: Theme.animFast; easing.type: Theme.easeOut }
            NumberAnimation { property: "scale"; from: 0.97; to: 1.0; duration: Theme.animFast; easing.type: Theme.easeOut }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: Theme.durInstant }
    }

    background: Rectangle {
        implicitWidth: Math.round(220 * Theme.s)
        radius: Theme.radiusM
        color: Theme.surface2
        border.width: 1
        border.color: Theme.strokeStrong
        Elevation {
            level: 2
        }
    }
}
