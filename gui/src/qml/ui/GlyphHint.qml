import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "."

// One input hint with an optional label, e.g. [X] Play  or  [Enter] Play.
// action: confirm | back | menu | alt | alt2 | l1 | r1 | l3 | r3.
// With the controller in use (Chiaki.lastInputFromController) it shows the controller glyph; the
// face buttons follow the connected controller type (PlayStation or Steam Deck layout). Otherwise it
// shows a keyboard keycap: `keyText`, or the default key for the action (Enter, Esc, PgUp, ...).
// `available` is false when there is nothing to show (e.g. no keyboard key for this action).
Row {
    id: hint
    property string action: "confirm"
    property string label: ""
    property string keyText: ""
    property real glyphSize: 22 * Theme.s
    property bool controller: Chiaki.lastInputFromController
    property color labelColor: Theme.textSubtle
    property int labelPixelSize: Theme.fontSmall

    readonly property string keyboardText: keyText.length > 0 ? keyText : defaultKey(action)
    readonly property bool available: controller ? glyphSource !== "" : keyboardText !== ""

    visible: available
    spacing: Theme.space1 + Theme.spaceHalf

    readonly property string glyphSource: {
        switch (action) {
        case "confirm": return faceButton("cross");
        case "back": return faceButton("moon");
        case "alt": return faceButton("box");
        case "alt2": return faceButton("pyramid");
        case "menu": return "qrc:/icons/options.svg";
        case "l1": return "qrc:/icons/l1.svg";
        case "r1": return "qrc:/icons/r1.svg";
        case "l3": return "qrc:/icons/l3.svg";
        case "r3": return "qrc:/icons/r3.svg";
        default: return "";
        }
    }

    function defaultKey(a) {
        switch (a) {
        case "confirm": return qsTr("Enter");
        case "back": return qsTr("Esc");
        case "menu": return qsTr("Ctrl+Enter");
        case "l1": return qsTr("PgUp");
        case "r1": return qsTr("PgDn");
        case "l3": return "F1";
        case "r3": return "F2";
        default: return "";
        }
    }

    function faceButton(name) {
        let type = "deck";
        const controllers = Chiaki.controllers;
        for (let i = 0; i < controllers.length; ++i) {
            if (controllers[i].playStation) {
                type = "ps";
                break;
            }
        }
        return "image://svg/button-%1#%2".arg(type).arg(name);
    }

    Image {
        anchors.verticalCenter: parent.verticalCenter
        width: hint.glyphSize
        height: hint.glyphSize
        sourceSize: Qt.size(width, height)
        fillMode: Image.PreserveAspectFit
        source: hint.controller ? hint.glyphSource : ""
        visible: hint.controller && source != ""
    }

    // Keyboard keycap
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        visible: !hint.controller && hint.keyboardText !== ""
        height: hint.glyphSize
        width: Math.max(hint.glyphSize, keyLabel.implicitWidth + 2 * Theme.space2)
        radius: Theme.radiusXS
        color: Theme.fillHover
        border.width: 1
        border.color: Theme.alpha(Theme.text, 0.28)

        Label {
            id: keyLabel
            anchors.centerIn: parent
            text: hint.keyboardText
            color: Theme.text
            font.pixelSize: Math.max(Theme.fontCaption - 2, Math.round(hint.glyphSize * 0.5))
            font.weight: Theme.weightSemibold
        }
    }

    Label {
        anchors.verticalCenter: parent.verticalCenter
        visible: text.length > 0
        text: hint.label
        color: hint.labelColor
        font.pixelSize: hint.labelPixelSize
    }
}
