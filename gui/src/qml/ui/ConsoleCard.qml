import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "."

// One console on the home screen: console art, name, status chip, address / running app,
// one primary action (Play / Wake and play / Link) and a "more" button.
// The card does not run actions itself: it emits primaryRequested() and menuRequested(anchorItem);
// the home screen decides (so keyboard, controller and mouse share one code path).
// The properties mirror the Chiaki.hosts keys (id -> hostId, state -> hostState).
Item {
    id: card

    property string hostId: ""
    property string name: ""
    property string address: ""
    property bool ps5: true
    property string hostState: "unknown"
    property string app: ""
    property bool discovered: false
    property bool manual: false
    property bool registered: false
    property bool psnOnly: false
    property string duid: ""
    property bool canWake: false
    property bool consolePinSet: false

    // true while this card is the keyboard / controller focus of the home grid
    property bool focused: false

    signal primaryRequested()
    signal menuRequested(Item anchorItem)
    signal selected()

    readonly property bool wakeFirst: registered && canWake && hostState === "standby"

    readonly property string primaryText: {
        if (!registered)
            return qsTr("Link");
        return wakeFirst ? qsTr("Wake and play") : qsTr("Play");
    }

    // status chip: text + colour
    readonly property string statusText: {
        if (!registered)
            return qsTr("Not linked");
        if (psnOnly)
            return qsTr("Over internet");
        switch (hostState) {
        case "ready": return qsTr("Ready");
        case "standby": return qsTr("Rest mode");
        default: return manual ? qsTr("Saved address") : qsTr("Not found on the network");
        }
    }
    readonly property color statusColor: {
        if (!registered)
            return Theme.textSubtle;
        if (psnOnly)
            return Theme.accent;
        switch (hostState) {
        case "ready": return Theme.success;
        case "standby": return Theme.warning;
        default: return Theme.textSubtle;
        }
    }

    readonly property string detailText: {
        const parts = [];
        if (address)
            parts.push(Chiaki.settings.streamerMode ? qsTr("Address hidden") : address);
        else if (psnOnly)
            parts.push(qsTr("PlayStation Network"));
        if (!registered && duid)
            parts.push(qsTr("can be linked through PSN"));
        else if (!registered)
            parts.push(qsTr("link it with a PIN"));
        return parts.join("  ·  ");
    }

    implicitWidth: Math.round(420 * Theme.s)
    implicitHeight: Math.round(244 * Theme.s)

    Rectangle {
        id: frame
        anchors.fill: parent
        radius: Theme.radiusM
        color: card.focused ? Theme.surface2 : Theme.surface1
        border.width: 1
        border.color: card.focused ? Theme.accentStroke : (cardHover.hovered ? Theme.strokeStrong : Theme.stroke)
        scale: card.focused ? 1.015 : 1.0
        Behavior on color {
            enabled: card.visible
            ColorAnimation { duration: Theme.animFast }
        }
        Behavior on scale {
            enabled: card.visible
            NumberAnimation { duration: Theme.animMed; easing.type: Theme.easeOut }
        }

        Elevation {
            level: card.focused ? 2 : 1
        }

        // top highlight (inset by the corner radius)
        Rectangle {
            x: frame.radius
            y: 1
            width: Math.max(0, frame.width - 2 * frame.radius)
            height: 1
            color: Theme.highlight
        }

        // keyboard / controller focus
        FocusRing {
            shown: card.focused
        }

        HoverHandler {
            id: cardHover
        }
        TapHandler {
            onTapped: card.selected()
            onDoubleTapped: card.primaryRequested()
        }

        ColumnLayout {
            anchors {
                fill: parent
                margins: Theme.space5
            }
            spacing: Theme.space3

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: Theme.space4

                Item {
                    Layout.preferredWidth: Math.round(132 * Theme.s)
                    Layout.fillHeight: true

                    Image {
                        anchors.centerIn: parent
                        width: parent.width
                        height: Math.min(parent.height, Math.round(110 * Theme.s))
                        fillMode: Image.PreserveAspectFit
                        sourceSize: Qt.size(width * 2, height * 2)
                        source: "image://svg/console-ps" + (card.ps5 ? "5" : "4")
                                + (card.hostState === "standby" ? "#light_standby" : "#light_on")
                        opacity: card.registered && (card.hostState === "ready" || card.psnOnly) ? 1.0 : 0.7
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    spacing: Theme.space2

                    Label {
                        Layout.fillWidth: true
                        text: card.name || qsTr("Unknown console")
                        font.pixelSize: Theme.fontTitleLarge
                        font.weight: Theme.weightSemibold
                        color: Theme.text
                        elide: Text.ElideRight
                    }

                    Chip {
                        Layout.preferredHeight: Math.round(26 * Theme.s)
                        tone: card.statusColor
                        text: card.statusText
                        dot: true
                        pixelSize: Theme.fontSmall
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: card.detailText
                        color: Theme.textSubtle
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: card.app ? qsTr("Playing %1").arg(card.app) : ""
                        color: Theme.text
                        opacity: 0.85
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space2

                AppButton {
                    id: primaryButton
                    Layout.fillWidth: true
                    kind: card.registered ? "primary" : "secondary"
                    large: true
                    text: card.primaryText
                    icon.source: card.registered && !card.focused ? "qrc:/icons/play.svg" : ""
                    glyph: card.focused ? "confirm" : ""
                    focusPolicy: Qt.NoFocus
                    onClicked: card.primaryRequested()
                }

                IconButton {
                    id: moreButton
                    Layout.preferredWidth: primaryButton.height
                    Layout.preferredHeight: primaryButton.height
                    size: primaryButton.height
                    iconSize: Theme.iconL
                    iconSource: "qrc:/icons/more-horiz.svg"
                    tooltip: qsTr("More")
                    onClicked: card.menuRequested(moreButton)
                }
            }
        }
    }
}
