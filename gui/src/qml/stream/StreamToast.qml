import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import "../ui"

// Short message over the stream (start-of-stream hints, "mouse captured", stats level ...).
// show(text, durationMs, iconSource). Not interactive; never takes focus.
Item {
    id: toast

    property string text: ""
    property string iconSource: ""
    property int duration: 5000
    readonly property bool shown: hideTimer.running

    function show(message, durationMs, icon) {
        text = message || "";
        iconSource = icon || "";
        duration = durationMs > 0 ? durationMs : 5000;
        hideTimer.restart();
    }
    function hide() {
        hideTimer.stop();
    }

    implicitWidth: bubble.implicitWidth
    implicitHeight: bubble.implicitHeight
    width: implicitWidth
    height: implicitHeight
    opacity: hideTimer.running ? 1.0 : 0.0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.animMed * 2 } }

    Timer {
        id: hideTimer
        interval: toast.duration
    }

    Rectangle {
        id: bubble
        implicitWidth: Math.min(toast.parent ? toast.parent.width - 2 * Theme.space8 : 900, content.implicitWidth + 2 * Theme.space4)
        implicitHeight: content.implicitHeight + 2 * Theme.space3
        width: implicitWidth
        height: implicitHeight
        radius: Theme.radiusM
        color: Theme.alpha(Theme.surface2, 0.94)
        border.width: 1
        border.color: Theme.stroke

        RowLayout {
            id: content
            anchors.fill: parent
            anchors.margins: Theme.space3
            anchors.leftMargin: Theme.space4
            anchors.rightMargin: Theme.space4
            spacing: Theme.space3

            Image {
                visible: toast.iconSource.length > 0
                source: toast.iconSource
                Layout.preferredWidth: 22 * Theme.s
                Layout.preferredHeight: 22 * Theme.s
                sourceSize: Qt.size(width, height)
                fillMode: Image.PreserveAspectFit
            }
            Label {
                Layout.fillWidth: true
                Layout.maximumWidth: toast.parent ? toast.parent.width - 2 * Theme.space8 - 80 : 820
                text: toast.text
                textFormat: Text.StyledText
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontBody
                color: Theme.text
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }
}
