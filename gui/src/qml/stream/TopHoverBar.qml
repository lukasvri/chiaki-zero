import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"

// Pill with Menu / Stats / Fullscreen / Disconnect that drops down when the (not captured) mouse
// touches the top edge of the window during a stream, and hides 3 s after the pointer left it.
// While shown, Chiaki.window.setQmlMouseRegion() sends the mouse inside the pill to QML instead of
// the stream. Mouse only: the buttons never take keyboard focus.
Item {
    id: bar

    // StreamView decides whether the bar may appear at all (session running, mouse not captured,
    // no menu / dialog open).
    property bool allowed: true
    // Stays down by itself, so that Disconnect can be seen and clicked
    property bool forced: false
    readonly property bool shown: allowed && (forced || Chiaki.window.pointerNearTop || hover.hovered || hideTimer.running)

    signal menuClicked()
    signal statsClicked()
    signal fullscreenClicked()
    signal disconnectClicked()

    implicitWidth: pill.implicitWidth
    implicitHeight: pill.implicitHeight + Theme.space3

    function updateRegion() {
        if (!Chiaki.window)
            return;
        if (shown && pill.width > 0) {
            const p = pill.mapToItem(null, 0, 0);
            Chiaki.window.setQmlMouseRegion(Qt.rect(p.x - 4, 0, pill.width + 8, p.y + pill.height + 4));
        } else {
            Chiaki.window.setQmlMouseRegion(Qt.rect(0, 0, 0, 0));
        }
    }

    onShownChanged: {
        if (shown)
            hideTimer.restart();
        updateRegion();
    }
    onAllowedChanged: if (!allowed) hideTimer.stop()
    Component.onDestruction: if (Chiaki.window) Chiaki.window.setQmlMouseRegion(Qt.rect(0, 0, 0, 0))

    Connections {
        target: Chiaki.window
        function onPointerNearTopChanged() {
            if (Chiaki.window.pointerNearTop && bar.allowed)
                hideTimer.restart();
        }
    }

    // Keeps the bar up for 3 s after the pointer left the top edge / the pill.
    Timer {
        id: hideTimer
        interval: 3000
        onTriggered: {
            if (hover.hovered || Chiaki.window.pointerNearTop)
                restart();
        }
    }

    component PillButton: AbstractButton {
        id: pb
        property string iconSource: ""
        property color tint: Theme.text
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        implicitHeight: Theme.controlHeight
        implicitWidth: pbRow.implicitWidth + 2 * Theme.space3
        background: Rectangle {
            radius: height / 2
            color: pb.down ? Theme.fillSelected : (pb.hovered ? Theme.cardHover : "transparent")
            Behavior on color { ColorAnimation { duration: Theme.animFast } }
        }
        contentItem: Item {
            Row {
                id: pbRow
                anchors.centerIn: parent
                spacing: Theme.space2
                Image {
                    anchors.verticalCenter: parent.verticalCenter
                    source: pb.iconSource
                    visible: source != ""
                    width: 18 * Theme.s
                    height: 18 * Theme.s
                    sourceSize: Qt.size(width, height)
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: pb.text
                    font.pixelSize: Theme.fontBody
                    color: pb.tint
                }
            }
        }
    }

    Rectangle {
        id: pill
        anchors.horizontalCenter: parent.horizontalCenter
        y: bar.shown ? Theme.space3 : -height - Theme.space2
        opacity: bar.shown ? 1.0 : 0.0
        visible: opacity > 0
        implicitWidth: buttons.implicitWidth + 2 * Theme.space2
        implicitHeight: buttons.implicitHeight + 2 * Theme.space1
        radius: height / 2
        color: Theme.alpha(Theme.surface2, 0.95)
        border.width: 1
        border.color: Theme.stroke
        Behavior on y { NumberAnimation { duration: Theme.animMed; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: Theme.animMed } }
        onXChanged: bar.updateRegion()
        onYChanged: if (bar.shown) bar.updateRegion()
        onWidthChanged: bar.updateRegion()

        HoverHandler {
            id: hover
            onHoveredChanged: if (!hovered && bar.shown) hideTimer.restart()
        }

        Row {
            id: buttons
            anchors.centerIn: parent
            spacing: Theme.space1

            PillButton {
                text: qsTr("Menu")
                iconSource: "qrc:/icons/settings-20px.svg"
                onClicked: bar.menuClicked()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Stream menu (F1 / %1+O)").arg(Chiaki.caps.modifierLabel)
            }
            PillButton {
                text: qsTr("Stats")
                iconSource: "qrc:/icons/stats.svg"
                onClicked: bar.statsClicked()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Cycle the statistics overlay (F2)")
            }
            PillButton {
                text: Chiaki.window.visibility === Window.FullScreen ? qsTr("Window") : qsTr("Fullscreen")
                iconSource: "qrc:/icons/fullscreen.svg"
                onClicked: bar.fullscreenClicked()
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Toggle fullscreen (F11)")
            }
            PillButton {
                text: qsTr("Disconnect")
                iconSource: "qrc:/icons/disconnect.svg"
                tint: Theme.danger
                onClicked: bar.disconnectClicked()
            }
        }
    }
}
