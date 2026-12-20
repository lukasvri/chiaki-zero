import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import "."

// Group of SettingRows with a small caps heading. Raised card: surface1, hairline border, 1 px top
// highlight and a level-1 shadow.
Rectangle {
    id: card
    property string title: ""
    property string location: ""        // "home" | "away": Home / Away pill after the title
    default property alias content: cardColumn.data

    Layout.fillWidth: true
    implicitWidth: cardColumn.implicitWidth + 2 * Theme.space4
    implicitHeight: cardColumn.implicitHeight + 2 * Theme.space4
    radius: Theme.radiusM
    color: Theme.surface1
    border.width: 1
    border.color: Theme.stroke

    Elevation {
        level: 1
    }

    // top highlight (inset by the corner radius)
    Rectangle {
        x: card.radius
        y: 1
        width: Math.max(0, card.width - 2 * card.radius)
        height: 1
        color: Theme.highlight
    }

    ColumnLayout {
        id: cardColumn
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            margins: Theme.space4
            leftMargin: Theme.space3
            rightMargin: Theme.space3
        }
        spacing: Theme.space1

        RowLayout {
            visible: card.title.length > 0
            spacing: Theme.space2
            Layout.leftMargin: Theme.space3
            Layout.bottomMargin: Theme.space1
            Label {
                text: card.title.toUpperCase()
                font.pixelSize: Theme.fontCaption
                font.letterSpacing: Theme.trackingOverline
                font.weight: Theme.weightSemibold
                color: Theme.textSubtle
            }
            LocationBadge {
                location: card.location
            }
        }
    }
}
