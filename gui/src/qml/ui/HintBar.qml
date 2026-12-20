import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "."

// Bottom bar with the input hints for the current focus context.
// hints: array of { action, label, keyText (optional keyboard key), visible (optional, default true),
//                   trigger (optional function: clicking the hint runs it, for mouse users) }.
// Shows controller glyphs while the controller is in use (Chiaki.lastInputFromController),
// otherwise keyboard keycaps.
Rectangle {
    id: bar
    property var hints: []
    property alias leftText: leftLabel.text
    readonly property var shownHints: {
        const out = [];
        const list = hints || [];
        for (let i = 0; i < list.length; ++i) {
            const h = list[i];
            if (h && h.visible !== false)
                out.push(h);
        }
        return out;
    }

    implicitHeight: Math.round(Theme.barHeight)
    color: Theme.alpha(Theme.bgBottom, 0.6)

    Rectangle {
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 1
        color: Theme.stroke
    }

    Label {
        id: leftLabel
        anchors {
            left: parent.left
            leftMargin: Theme.space8
            verticalCenter: parent.verticalCenter
            right: hintRow.left
            rightMargin: Theme.space6
        }
        visible: text.length > 0
        elide: Text.ElideRight
        color: Theme.textMuted
        font.pixelSize: Theme.fontCaption
    }

    Row {
        id: hintRow
        anchors {
            right: parent.right
            rightMargin: Theme.space8
            verticalCenter: parent.verticalCenter
        }
        spacing: Theme.space6

        Repeater {
            model: bar.shownHints

            Item {
                id: hintItem
                required property var modelData
                implicitWidth: glyph.implicitWidth
                implicitHeight: glyph.implicitHeight
                width: implicitWidth
                height: implicitHeight
                visible: glyph.available

                GlyphHint {
                    id: glyph
                    action: hintItem.modelData.action || ""
                    label: hintItem.modelData.label || ""
                    keyText: hintItem.modelData.keyText || ""
                    labelColor: hintMouse.containsMouse ? Theme.text : Theme.textSubtle
                    labelPixelSize: Theme.fontSmall
                }

                MouseArea {
                    id: hintMouse
                    anchors.fill: parent
                    anchors.leftMargin: -Theme.space1
                    anchors.rightMargin: -Theme.space1
                    anchors.topMargin: -Theme.space3
                    anchors.bottomMargin: -Theme.space3
                    hoverEnabled: enabled
                    enabled: !!hintItem.modelData.trigger
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: hintItem.modelData.trigger()
                }
            }
        }
    }
}
