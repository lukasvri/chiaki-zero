import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T

import "."

// Row of an AppMenu: 36*s high, accentSubtle highlight, danger: red text for destructive actions.
// A disabled item with bold text works as a heading (e.g. the console name).
// Setting `height: 0` together with `visible: false` hides a row, as with MenuItem.
T.MenuItem {
    id: control
    property bool danger: false

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding,
                             Math.round(36 * Theme.s))
    leftPadding: Theme.space3
    rightPadding: Theme.space3
    topPadding: Theme.space1
    bottomPadding: Theme.space1
    spacing: Theme.space2
    hoverEnabled: true

    readonly property color textColor: !enabled ? Theme.textMuted : (danger ? Theme.danger : Theme.text)

    contentItem: Item {
        implicitWidth: label.implicitWidth + (checkIcon.visible ? checkIcon.width + control.spacing : 0)
                       + (arrowIcon.visible ? arrowIcon.width + control.spacing : 0)
        implicitHeight: Math.max(label.implicitHeight, Theme.iconS)

        Text {
            id: label
            anchors {
                left: parent.left
                right: checkIcon.visible ? checkIcon.left : (arrowIcon.visible ? arrowIcon.left : parent.right)
                rightMargin: checkIcon.visible || arrowIcon.visible ? control.spacing : 0
                verticalCenter: parent.verticalCenter
            }
            text: control.text
            font: control.font
            color: control.textColor
            elide: Text.ElideRight
        }
        Icon {
            id: checkIcon
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            visible: control.checkable && control.checked
            size: Theme.iconS
            source: "qrc:/icons/check.svg"
            color: Theme.accent
        }
        Icon {
            id: arrowIcon
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            visible: !!control.subMenu
            size: Theme.iconS
            source: "qrc:/icons/chevron-right.svg"
            color: control.textColor
        }
    }

    background: Rectangle {
        implicitWidth: Math.round(200 * Theme.s)
        radius: Theme.radiusS
        color: !control.enabled ? "transparent"
             : control.down ? (control.danger ? Theme.alpha(Theme.danger, 0.22) : Theme.accentSubtleHover)
             : control.highlighted ? (control.danger ? Theme.tint(Theme.danger) : Theme.accentSubtle)
             : "transparent"
    }
}
