import QtQuick
import QtQuick.Controls

import "."

// Small pill (status, badge): tinted fill and border of `tone`, text in `tone`.
//   Chip { tone: Theme.success; text: qsTr("Ready"); dot: true }
// dot: a filled status dot before the text. iconSource: a single-colour icon before the text.
Rectangle {
    id: chip
    property color tone: Theme.accent
    property string text: ""
    property bool dot: false
    property url iconSource
    property int pixelSize: Theme.fontCaption
    property bool strong: true            // Semibold text (false = Medium)

    readonly property bool hasIcon: iconSource.toString() !== ""

    implicitWidth: row.implicitWidth + 2 * (dot || hasIcon ? Theme.space2 + Theme.spaceHalf : Theme.space2)
    implicitHeight: Math.max(Math.round(20 * Theme.s), row.implicitHeight + Theme.space1)
    radius: height / 2
    color: Theme.tint(tone)
    border.width: 1
    border.color: Theme.tintStroke(tone)

    Row {
        id: row
        anchors.centerIn: parent
        spacing: Theme.space1 + Theme.spaceHalf

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.dot
            width: Math.round(7 * Theme.s)
            height: width
            radius: width / 2
            color: chip.tone
        }
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.hasIcon
            source: chip.iconSource
            size: Math.round(chip.pixelSize * 1.15)
            color: chip.tone
        }
        Label {
            id: chipLabel
            anchors.verticalCenter: parent.verticalCenter
            visible: text.length > 0
            text: chip.text
            color: chip.tone
            font.pixelSize: chip.pixelSize
            font.weight: chip.strong ? Theme.weightSemibold : Theme.weightMedium
        }
    }
}
