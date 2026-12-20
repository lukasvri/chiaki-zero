import QtQuick
// The only file that uses the private QtQuick.Controls.impl module (IconImage tints single-colour
// images). If that module changes between Qt versions, only this file needs to change.
import QtQuick.Controls.impl

import "."

// Single-colour SVG icon (qrc:/icons/<name>.svg), tinted with `color`.
//   Icon { source: "qrc:/icons/chevron-right.svg"; size: Theme.iconS; color: Theme.textSubtle }
IconImage {
    id: icon
    property real size: Theme.iconM

    width: size
    height: size
    sourceSize: Qt.size(Math.ceil(size), Math.ceil(size))
    fillMode: Image.PreserveAspectFit
    color: Theme.text
}
