import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "ui"
import "controls" as C

// Console login passcode: the 4-digit code the console asks for when you log in on it. Stored per
// linked console and sent when a stream starts. Empty clears it.
//   push(ConsolePinDialog, { hostId })           (new)
//   push(ConsolePinDialog, { consoleIndex })     (legacy: index into Chiaki.hosts)
DialogView {
    id: dialog
    property var consoleIndex: undefined
    property string hostId: ""
    property string hostName: ""

    readonly property var host: {
        const hosts = Chiaki.hosts;
        if (hostId.length) {
            for (let i = 0; i < hosts.length; ++i) {
                if (hosts[i].id === hostId)
                    return hosts[i];
            }
            return null;
        }
        if (consoleIndex !== undefined && consoleIndex !== null && consoleIndex >= 0 && consoleIndex < hosts.length)
            return hosts[consoleIndex];
        return null;
    }
    readonly property string resolvedId: hostId.length ? hostId : (host ? host.id : "")
    readonly property string consoleName: hostName.length ? hostName : (host ? host.name : "")
    readonly property bool pinSet: !!host && !!host.consolePinSet
    property string errorText: ""

    title: qsTr("Console login passcode")
    buttonVisible: false

    function save(pin) {
        if (pin.length && pin.length !== 4) {
            errorText = qsTr("The passcode has 4 digits. Fill in all four, or clear it.");
            boxes.focusFirstEmpty();
            return;
        }
        if (!resolvedId.length || !Chiaki.setConsolePinId(resolvedId, pin)) {
            errorText = qsTr("The passcode could not be saved. The console must be linked and found (on the network or through PlayStation Network).");
            return;
        }
        root.notify("success", pin.length ? qsTr("Passcode saved") : qsTr("Passcode cleared"),
                    pin.length ? qsTr("It is entered for you when a stream to %1 starts.").arg(consoleName)
                               : qsTr("No passcode is sent to %1 any more.").arg(consoleName), "");
        root.closeDialog();
    }

    StackView.onActivated: Qt.callLater(() => boxes.focusBox(0))

    Item {
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.bgTop }
                GradientStop { position: 1.0; color: Theme.bgBottom }
            }
            DitheredBackground {}
        }

        SettingsPage {
            anchors.fill: parent
            maxContentWidth: 640 * Theme.s
            spacing: Theme.space4

            Item { Layout.preferredHeight: Theme.space4 }
            Label {
                Layout.fillWidth: true
                text: dialog.consoleName.length ? qsTr("Login passcode for %1").arg(dialog.consoleName)
                                                : qsTr("Console login passcode")
                font.pixelSize: Theme.fontHeadline
                font.weight: Theme.weightBold
                font.letterSpacing: Theme.trackingHeadline
                color: Theme.text
                wrapMode: Text.WordWrap
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("The 4-digit code you use to log in on the PS5 (not the 8-digit link code). Only needed if the console asks for it when a stream starts.")
                font.pixelSize: Theme.fontBody
                color: Theme.textSubtle
                wrapMode: Text.WordWrap
            }
            Label {
                Layout.fillWidth: true
                text: dialog.pinSet ? qsTr("A passcode is saved. Enter a new one, or clear it.")
                                    : qsTr("No passcode is saved.")
                font.pixelSize: Theme.fontBody
                color: dialog.pinSet ? Theme.success : Theme.textMuted
            }

            AddConsoleWizard.DigitBoxes {
                id: boxes
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: Theme.space2
                count: 4
                masked: true
                error: dialog.errorText.length > 0
                onSubmitted: dialog.save(value)
                onEdited: dialog.errorText = ""
            }
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: Chiaki.lastInputFromController
                      ? qsTr("D-pad ↑/↓ changes a digit, ←/→ moves. Type or paste on a keyboard.")
                      : qsTr("Type or paste the 4 digits.")
                font.pixelSize: Theme.fontSmall
                color: Theme.textMuted
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: dialog.errorText
                color: Theme.danger
                font.pixelSize: Theme.fontBody
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: Theme.space2
                spacing: Theme.space3
                AppButton {
                    kind: "primary"
                    glyph: "confirm"
                    text: qsTr("Save")
                    enabled: boxes.complete
                    onClicked: if (boxes.complete) dialog.save(boxes.value)
                }
                AppButton {
                    visible: dialog.pinSet || !boxes.empty
                    kind: "secondary"
                    text: qsTr("Clear passcode")
                    onClicked: {
                        boxes.clear();
                        if (dialog.pinSet)
                            dialog.save("");
                        else
                            boxes.focusBox(0);
                    }
                }
                AppButton {
                    kind: "tertiary"
                    glyph: "back"
                    text: qsTr("Cancel")
                    onClicked: root.closeDialog()
                }
            }
        }
    }
}
