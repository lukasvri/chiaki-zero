import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "ui"

// First-run screen (replaces the old yes/no popup chain). Shown once, when onboarding is not done
// and no console is linked. Every choice marks onboarding as done:
//   Sign in with PlayStation (recommended) -> sign-in flow
//   Home network only                      -> Add console wizard
//   Skip (Esc / Circle)                    -> home screen
Item {
    id: view

    function finish() {
        Chiaki.settings.onboardingDone = true;
        Chiaki.settings.remotePlayAsk = false;
    }
    function signIn() {
        finish();
        root.showMainView();
        root.showSignIn("onboarding");
    }
    function homeNetwork() {
        finish();
        root.showMainView();
        root.showAddConsole({ startStep: "pick" });
    }
    function skip() {
        finish();
        root.showMainView();
    }

    StackView.onActivated: signInButton.forceActiveFocus(Qt.TabFocusReason)

    Keys.onEscapePressed: skip()

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#0f1d2c" }
            GradientStop { position: 0.55; color: Theme.bgTop }
            GradientStop { position: 1.0; color: Theme.bgBottom }
        }
        DitheredBackground { midStop: 0.55 }
    }

    Flickable {
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            bottom: hintBar.top
        }
        contentWidth: width
        contentHeight: Math.max(height, column.implicitHeight + 2 * Theme.space8)
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        ColumnLayout {
            id: column
            width: Math.min(parent.width - 2 * Theme.space8, Math.round(640 * Theme.s))
            anchors.centerIn: parent
            spacing: Theme.space4

            Image {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Math.round(72 * Theme.s)
                Layout.preferredHeight: Layout.preferredWidth
                source: "qrc:/icons/chiaking-logo-white.svg"
                sourceSize: Qt.size(Math.round(144 * Theme.s), Math.round(144 * Theme.s))
                fillMode: Image.PreserveAspectFit
            }

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Welcome to %1").arg(Chiaki.caps.appName)
                font.pixelSize: Theme.fontDisplay
                font.bold: true
                color: Theme.text
            }

            Label {
                Layout.fillWidth: true
                Layout.bottomMargin: Theme.space4
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.textSubtle
                font.pixelSize: Theme.fontLabel
                text: qsTr("Play your PS5 on %1 – at home over your own network, or anywhere over the internet. Pick how you want to connect; you can change it later in Settings.").arg(Chiaki.caps.deviceNoun)
            }

            // ---- choice: PlayStation account ----
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: signInColumn.implicitHeight + 2 * Theme.space6
                radius: Theme.radiusM
                color: signInButton.activeFocus ? Qt.rgba(0, 0.655, 1, 0.12) : Theme.card
                border.width: signInButton.activeFocus ? Theme.focusWidth : 1
                border.color: signInButton.activeFocus ? Theme.accent : Theme.cardBorder

                ColumnLayout {
                    id: signInColumn
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                        margins: Theme.space6
                    }
                    spacing: Theme.space2

                    Label {
                        text: qsTr("Recommended")
                        color: Theme.accent
                        font.pixelSize: Theme.fontCaption
                        font.bold: true
                        font.letterSpacing: 1.5
                        font.capitalization: Font.AllUppercase
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Theme.textSubtle
                        font.pixelSize: Theme.fontBody
                        text: qsTr("Sign in once with your PlayStation account. Your PS5 is found automatically, links without a PIN, and you can play away from home too.")
                    }
                    AppButton {
                        id: signInButton
                        Layout.topMargin: Theme.space2
                        Layout.fillWidth: true
                        kind: "primary"
                        large: true
                        icon.source: "qrc:/icons/account.svg"
                        text: qsTr("Sign in with PlayStation")
                        glyph: activeFocus ? "confirm" : ""
                        onClicked: view.signIn()
                        Keys.onUpPressed: {}
                        Keys.onDownPressed: homeButton.forceActiveFocus(Qt.TabFocusReason)
                    }
                }
            }

            // ---- choice: home network only ----
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: homeColumn.implicitHeight + 2 * Theme.space6
                radius: Theme.radiusM
                color: homeButton.activeFocus ? Qt.rgba(1, 1, 1, 0.07) : Theme.card
                border.width: homeButton.activeFocus ? Theme.focusWidth : 1
                border.color: homeButton.activeFocus ? Theme.accent : Theme.cardBorder

                ColumnLayout {
                    id: homeColumn
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                        margins: Theme.space6
                    }
                    spacing: Theme.space2

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Theme.textSubtle
                        font.pixelSize: Theme.fontBody
                        text: qsTr("For playing on this network. Link the PS5 with the 8-digit code from its Remote Play settings. You also need your PlayStation account ID: sign in once, look it up or type it in.")
                    }
                    AppButton {
                        id: homeButton
                        Layout.topMargin: Theme.space2
                        Layout.fillWidth: true
                        kind: "secondary"
                        large: true
                        icon.source: "qrc:/icons/consoles.svg"
                        text: qsTr("Home network only")
                        glyph: activeFocus ? "confirm" : ""
                        onClicked: view.homeNetwork()
                        Keys.onUpPressed: signInButton.forceActiveFocus(Qt.TabFocusReason)
                        Keys.onDownPressed: skipButton.forceActiveFocus(Qt.TabFocusReason)
                    }
                }
            }

            AppButton {
                id: skipButton
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: Theme.space2
                kind: "tertiary"
                text: qsTr("Skip for now")
                onClicked: view.skip()
                Keys.onUpPressed: homeButton.forceActiveFocus(Qt.TabFocusReason)
                Keys.onDownPressed: {}
            }
        }
    }

    HintBar {
        id: hintBar
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        hints: [
            { action: "confirm", label: qsTr("Select") },
            { action: "back", label: qsTr("Skip"), trigger: () => view.skip() }
        ]
    }
}
