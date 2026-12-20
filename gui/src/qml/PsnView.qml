import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "ui"
import "controls" as C

// Connecting over PSN / linking a console through PSN (root of the StackView).
// The screen is ui/ConnectOverlay; this wrapper takes the input from the (not yet streaming) session,
// keeps session errors for the overlay and asks for the console's login passcode when needed.
Item {
    id: view
    property bool inputGrabbed: false
    property list<Item> restoreFocusItems

    function grab() {
        if (inputGrabbed)
            return;
        inputGrabbed = true;
        Chiaki.window.grabInput();
    }
    function ungrab() {
        if (!inputGrabbed)
            return;
        inputGrabbed = false;
        Chiaki.window.releaseInput();
    }

    StackView.onActivated: {
        grab();
        overlay.forceActiveFocus(Qt.TabFocusReason);
        overlay.focusPrimary();
    }
    StackView.onDeactivating: ungrab()
    Component.onDestruction: ungrab()

    ConnectOverlay {
        id: overlay
        anchors.fill: parent
        focus: true
        flow: "psn"
        onLeave: {
            view.ungrab();
            root.showMainView();
        }
    }

    // ---- console login passcode (asked by the console while connecting) ----
    Dialog {
        id: sessionPinDialog
        parent: Overlay.overlay
        x: Math.round((parent.width - width) / 2)
        y: Math.round((parent.height - height) / 2)
        title: qsTr("Console login passcode")
        modal: true
        closePolicy: Popup.NoAutoClose
        padding: Theme.space6
        font.pixelSize: Theme.fontBody
        Material.roundedScale: Material.LargeScale

        background: Rectangle {
            radius: Theme.radiusL
            color: "#151b24"
            border.width: 1
            border.color: Theme.cardBorder
        }

        function submit() {
            if (!pinField.acceptableInput)
                return;
            Chiaki.enterPin(pinField.text);
            sessionPinDialog.close();
        }
        function cancelPin() {
            Chiaki.stopSession(false);
            sessionPinDialog.close();
        }

        onAboutToShow: {
            pinField.text = "";
            pinField.forceActiveFocus(Qt.TabFocusReason);
        }
        onOpened: pinField.forceActiveFocus(Qt.TabFocusReason)

        ColumnLayout {
            spacing: Theme.space4

            Label {
                Layout.preferredWidth: Math.round(380 * Theme.s)
                wrapMode: Text.Wrap
                color: Theme.textSubtle
                text: qsTr("Your PS5 user has a login passcode. Enter the 4 digits to continue.")
            }
            C.TextField {
                id: pinField
                Layout.fillWidth: true
                echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
                inputMethodHints: Qt.ImhDigitsOnly
                placeholderText: "0000"
                font.pixelSize: Theme.fontTitle
                horizontalAlignment: TextInput.AlignHCenter
                validator: RegularExpressionValidator { regularExpression: /[0-9]{4}/ }
                firstInFocusChain: true
                onAccepted: sessionPinDialog.submit()
                Keys.onEscapePressed: sessionPinDialog.cancelPin()
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: Theme.space2
                AppButton {
                    id: pinCancel
                    kind: "secondary"
                    glyph: "back"
                    text: qsTr("Cancel")
                    onClicked: sessionPinDialog.cancelPin()
                    Keys.onEscapePressed: sessionPinDialog.cancelPin()
                    Keys.onRightPressed: pinOk.forceActiveFocus(Qt.TabFocusReason)
                    Keys.onDownPressed: {}
                }
                AppButton {
                    id: pinOk
                    kind: "primary"
                    enabled: pinField.acceptableInput
                    text: qsTr("Continue")
                    onClicked: sessionPinDialog.submit()
                    Keys.onEscapePressed: sessionPinDialog.cancelPin()
                    Keys.onLeftPressed: pinCancel.forceActiveFocus(Qt.TabFocusReason)
                    Keys.onDownPressed: {}
                }
            }
        }
    }

    Connections {
        target: Chiaki

        function onSessionError(title, text) {
            overlay.sessionErrorTitle = title;
            overlay.sessionErrorText = text;
        }

        function onSessionPinDialogRequested() {
            if (sessionPinDialog.opened)
                return;
            sessionPinDialog.open();
        }
    }
}
