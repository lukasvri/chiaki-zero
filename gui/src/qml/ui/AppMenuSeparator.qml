import QtQuick
import QtQuick.Templates as T

import "."

// Hairline between groups of an AppMenu. `visible: false` with `height: 0` hides it.
T.MenuSeparator {
    id: control

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)
    verticalPadding: Theme.space1
    horizontalPadding: Theme.space2

    contentItem: Rectangle {
        implicitWidth: Math.round(180 * Theme.s)
        implicitHeight: 1
        color: Theme.stroke
    }
}
