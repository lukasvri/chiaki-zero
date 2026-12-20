import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import "."

// Busy spinner in the accent colour. It only animates while running AND visible, so a hidden
// spinner costs nothing (it is drawn in the same window as the video).
//   Spinner { running: busy; size: 28 * Theme.s }
Item {
    id: spinner
    property bool running: true
    property real size: 24 * Theme.s
    property color color: Theme.accent

    implicitWidth: size
    implicitHeight: size

    BusyIndicator {
        anchors.fill: parent
        padding: 0
        running: spinner.running && spinner.visible
        Material.accent: spinner.color
    }
}
