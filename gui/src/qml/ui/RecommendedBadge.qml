import QtQuick
import QtQuick.Controls

import "."

// Small pill with the recommended value of a setting: "Recommended: 100 Mbps", or a check mark and
// "Recommended" (success colour) when the setting already has that value. Same pattern as ApplyBadge.
// source: names where the value comes from instead of "Recommended", e.g. the chosen stream profile
// ("Weak connection: 30 Mbps" / check mark + "Weak connection").
Item {
    id: badge
    property string text: ""            // the recommended value as text ("" hides the pill)
    property bool matches: false        // the setting currently has the recommended value
    property string source: ""          // "" = Recommended; otherwise e.g. a profile name

    readonly property color tone: matches ? Theme.success : Theme.accent

    visible: text.length > 0
    implicitWidth: chip.implicitWidth
    implicitHeight: chip.implicitHeight

    Chip {
        id: chip
        anchors.fill: parent
        tone: badge.tone
        strong: badge.matches
        iconSource: badge.matches ? "qrc:/icons/check.svg" : ""
        text: badge.source.length > 0
              ? (badge.matches ? badge.source : qsTr("%1: %2").arg(badge.source).arg(badge.text))
              : (badge.matches ? qsTr("Recommended") : qsTr("Recommended: %1").arg(badge.text))
    }

    ToolTip.visible: hoverHandler.hovered
    ToolTip.delay: 500
    ToolTip.text: badge.source.length > 0
                  ? (badge.matches ? qsTr("This is the value of your chosen profile, %1 (%2)").arg(badge.source).arg(badge.text)
                                   : qsTr("Your chosen profile, %1, uses %2").arg(badge.source).arg(badge.text))
                  : (badge.matches ? qsTr("This is the recommended setting (%1)").arg(badge.text)
                                   : qsTr("Recommended: %1").arg(badge.text))
    HoverHandler { id: hoverHandler }
}
