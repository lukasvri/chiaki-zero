import QtQuick
import QtQuick.Controls

import "."

// Small "Home" / "Away" pill: the setting next to it belongs to that place only.
// location: "home" | "away" | "" (hidden)
Chip {
    id: badge
    property string location: ""

    tone: location === "home" ? Theme.success : Theme.accent
    visible: location === "home" || location === "away"
    text: badge.location === "home" ? qsTr("Home") : qsTr("Away")

    ToolTip.visible: hoverHandler.hovered
    ToolTip.delay: 500
    ToolTip.text: badge.location === "home"
        ? qsTr("Used when the PS5 is found on your own network")
        : qsTr("Used when you play over the internet (PSN)")
    HoverHandler { id: hoverHandler }
}
