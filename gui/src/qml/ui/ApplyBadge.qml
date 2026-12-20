import QtQuick
import QtQuick.Controls

import "."

// Small pill telling when a setting takes effect.
// applies: "live" (immediately) | "next" (next stream / reconnect) | "restart" (app restart) | "" (hidden)
Chip {
    id: badge
    property string applies: ""

    tone: applies === "live" ? Theme.success
        : applies === "restart" ? Theme.warning
        : Theme.accent
    visible: applies.length > 0
    text: {
        switch (badge.applies) {
        case "live": return qsTr("Live");
        case "next": return qsTr("Next session");
        case "restart": return qsTr("Restart");
        default: return "";
        }
    }

    ToolTip.visible: hoverHandler.hovered
    ToolTip.delay: 500
    ToolTip.text: {
        switch (badge.applies) {
        case "live": return qsTr("Takes effect immediately, also during a stream");
        case "next": return qsTr("Takes effect when the next stream starts (or after Reconnect)");
        case "restart": return qsTr("Takes effect after restarting the app");
        default: return "";
        }
    }
    HoverHandler { id: hoverHandler }
}
