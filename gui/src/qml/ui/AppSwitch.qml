import QtQuick

import "."
import "../controls" as C

// On/off switch for a SettingRow (the control is aligned to the right edge of its holder):
//   SettingRow { ...; AppSwitch { checked: Chiaki.settings.x; onToggled: Chiaki.settings.x = checked } }
// A C.CheckBox with switchStyle, so it keeps firstInFocusChain / lastInFocusChain / sendOutput and
// Return / Cross toggling. Shows "On" / "Off" next to the switch unless showText is false.
// alignRight: false when the switch sits in a Layout (anchors are not allowed there).
C.CheckBox {
    id: control
    property bool showText: true
    property bool alignRight: true

    switchStyle: true
    anchors.right: alignRight && parent ? parent.right : undefined
    text: showText ? (checked ? qsTr("On") : qsTr("Off")) : ""
}
