import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "ui"
import "controls" as C

// "Sign in to PlayStation": one guided page.
//   1. Sign in in the browser (Chiaki.startPsnSignIn opens it and copies the same link)
//   2. When the page goes blank, copy its address (Ctrl+L, Ctrl+C; Cmd on macOS: Chiaki.caps.modifierLabel)
//   3. The app picks the copied address up by itself (clipboard watch in QmlBackend)
// A manual paste field stays as a fallback. Opened by root.showSignIn(reason).
DialogView {
    id: dialog

    // Legacy arguments from Main.showPSNTokenDialog(psnurl, expired); old callers pass `true` as the
    // first argument for "expired", so both are honoured.
    property var psnurl
    property var expired
    // onboarding | expired | settings | wizard. Main.showSignIn sets it after the push.
    property string reason: (expired === true || psnurl === true) ? "expired" : "settings"
    readonly property bool isExpired: reason === "expired"

    // Emitted once when the sign-in completed while this page was open.
    signal signedIn()

    title: isExpired ? qsTr("Sign-in expired") : qsTr("Sign in to PlayStation")
    buttonVisible: false

    // Local view of Chiaki.psnSignInStage: only follows changes made while the page is open, so an
    // old "done"/"failed" from an earlier attempt is not shown.
    property string stage: ""
    property string message: ""
    property string localError: ""
    property bool showManual: false
    property bool signalled: false

    readonly property bool waiting: stage === "waitingForBrowser"
    readonly property bool busy: stage === "exchanging" || stage === "fetchingAccount"
    readonly property bool done: stage === "done"
    readonly property bool failed: stage === "failed" || localError.length > 0
    readonly property int activeStep: done ? 3 : (busy ? 2 : (waiting ? 1 : 0))
    readonly property bool streamer: Chiaki.settings.streamerMode

    function begin() {
        localError = "";
        message = "";
        if (Chiaki.embeddedPsnLoginAvailable)
            Chiaki.openEmbeddedPsnLogin();
        else
            Chiaki.startPsnSignIn();
    }

    function readClipboard() {
        clip.text = "";
        clip.paste();
        const t = clip.text.trim();
        clip.text = "";
        return t;
    }

    function submitManual() {
        let t = manualField.text.trim();
        if (!t.length)
            t = readClipboard();
        if (!t.length) {
            localError = qsTr("Nothing to paste. Copy the address of the blank page in the browser first (%1+L, then %1+C).").arg(Chiaki.caps.modifierLabel);
            Qt.callLater(focusPrimary);
            return;
        }
        localError = "";
        manualField.readOnly = true;
        if (Chiaki.submitPsnRedirect(t))
            manualField.text = "";
    }

    // After success: onboarding / wizard continue to adding a console; otherwise go back.
    function finish() {
        const view = dialog.StackView.view;
        if ((reason === "onboarding" || reason === "wizard") && view) {
            const below = dialog.StackView.index > 0 ? view.get(dialog.StackView.index - 1, StackView.DontLoad) : null;
            if (below && ("startStep" in below) && ("presetDuid" in below)) {
                // Came from the Add-console wizard: return to it.
                root.closeDialog();
                return;
            }
            view.replace(dialog, Qt.resolvedUrl("AddConsoleWizard.qml"), { startStep: "pick" });
            return;
        }
        root.closeDialog();
    }

    function focusPrimary() {
        if (manualField.activeFocus && !manualField.readOnly)
            return;
        if (done)
            continueButton.forceActiveFocus(Qt.TabFocusReason);
        else if (failed)
            retryButton.forceActiveFocus(Qt.TabFocusReason);
        else if (waiting)
            reopenButton.forceActiveFocus(Qt.TabFocusReason);
        else if (!busy)
            startButton.forceActiveFocus(Qt.TabFocusReason);
    }

    onStageChanged: {
        if (stage === "done" && !signalled) {
            signalled = true;
            showManual = false;
            dialog.signedIn();
        }
        if (stage === "failed")
            showManual = true;
        Qt.callLater(focusPrimary);
    }

    Component.onCompleted: {
        const s = Chiaki.psnSignInStage;
        if (s === "waitingForBrowser" || s === "exchanging" || s === "fetchingAccount") {
            stage = s;
            message = Chiaki.psnSignInMessage;
        }
    }
    Component.onDestruction: {
        // Leaving while still waiting for the browser: stop watching the clipboard.
        if (stage === "waitingForBrowser")
            Chiaki.cancelPsnSignIn();
    }
    StackView.onActivated: Qt.callLater(focusPrimary)

    // ------------------------------------------------------------------ pieces
    component StepCard: Rectangle {
        id: sc
        property int number: 1
        property string heading: ""
        property string body: ""
        property bool active: false
        property bool complete: false
        default property alias illustration: illus.data

        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        implicitHeight: scCol.implicitHeight + 2 * Theme.space4
        radius: Theme.radiusM
        color: active ? Theme.accentSoft : Theme.card
        border.width: active ? Theme.focusWidth : 1
        border.color: active ? Theme.accent : Theme.cardBorder
        Behavior on color { ColorAnimation { duration: Theme.animMed } }

        ColumnLayout {
            id: scCol
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                margins: Theme.space4
            }
            spacing: Theme.space3

            RowLayout {
                spacing: Theme.space2
                Rectangle {
                    implicitWidth: 28 * Theme.s
                    implicitHeight: implicitWidth
                    radius: width / 2
                    color: sc.complete ? Theme.success : (sc.active ? Theme.accent : "transparent")
                    border.width: sc.complete || sc.active ? 0 : 1
                    border.color: Theme.textDisabled
                    Label {
                        anchors.centerIn: parent
                        text: sc.complete ? "✓" : String(sc.number)
                        font.pixelSize: Theme.fontBody
                        font.bold: true
                        color: sc.complete || sc.active ? Theme.text : Theme.textSubtle
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: sc.heading
                    font.pixelSize: Theme.fontLabel
                    font.bold: true
                    color: Theme.text
                    wrapMode: Text.WordWrap
                }
            }
            Item {
                id: illus
                Layout.fillWidth: true
                Layout.preferredHeight: 92 * Theme.s
            }
            Label {
                Layout.fillWidth: true
                text: sc.body
                font.pixelSize: Theme.fontBody
                color: Theme.textSubtle
                wrapMode: Text.WordWrap
            }
        }
    }

    // C.TextField that reports Return/Enter while editing (C.TextField makes itself read-only on
    // Return before the field sees the key, so its own accepted() never fires).
    component EntryField: C.TextField {
        id: ef
        signal submitted()
        function handleReturn(event) {
            if (ef.readOnly) {
                ef.readOnly = false;
                Qt.inputMethod.show();
            } else {
                ef.readOnly = true;
                ef.submitted();
            }
            event.accepted = true;
        }
        Keys.onReturnPressed: (event) => ef.handleReturn(event)
        Keys.onEnterPressed: (event) => ef.handleReturn(event)
    }

    component KeyCap: Rectangle {
        property string key: ""
        implicitWidth: Math.max(capLabel.implicitWidth + 2 * Theme.space2, 28 * Theme.s)
        implicitHeight: 26 * Theme.s
        radius: 5
        color: Qt.rgba(1, 1, 1, 0.1)
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.25)
        Label {
            id: capLabel
            anchors.centerIn: parent
            text: parent.key
            font.pixelSize: Theme.fontCaption
            font.bold: true
            color: Theme.text
        }
    }

    component Spinner: BusyIndicator {
        implicitWidth: 28 * Theme.s
        implicitHeight: 28 * Theme.s
        padding: 0
        Material.accent: Theme.accent
    }

    // ------------------------------------------------------------------ content
    Item {
        id: content

        TextInput {
            id: clip
            visible: false
        }

        Connections {
            target: Chiaki
            function onPsnSignInStateChanged(stage, message) {
                dialog.localError = "";
                dialog.message = message;
                dialog.stage = stage;
            }
        }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.bgTop }
                GradientStop { position: 1.0; color: Theme.bgBottom }
            }
            DitheredBackground {}
        }

        SettingsPage {
            id: page
            anchors.fill: parent
            maxContentWidth: 1000 * Theme.s
            spacing: Theme.space4

            // ---- heading ----
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space4
                Rectangle {
                    implicitWidth: 56 * Theme.s
                    implicitHeight: implicitWidth
                    radius: width / 2
                    color: dialog.isExpired ? Qt.rgba(1, 0.65, 0.15, 0.16) : Theme.accentSoft
                    Image {
                        anchors.centerIn: parent
                        width: 30 * Theme.s
                        height: width
                        sourceSize: Qt.size(width, height)
                        source: dialog.isExpired ? "qrc:/icons/warning.svg" : "qrc:/icons/account.svg"
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: dialog.isExpired ? qsTr("Your PlayStation sign-in has expired")
                                               : qsTr("Sign in to PlayStation Network")
                        font.pixelSize: Theme.fontHeadline
                        font.bold: true
                        color: Theme.text
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        Layout.fillWidth: true
                        text: dialog.isExpired
                              ? qsTr("Sign in again to keep playing over the internet, waking the console from anywhere and linking without a code.")
                              : qsTr("Lets you play over the internet, wake the console from anywhere and link a PS5 without a code.")
                        font.pixelSize: Theme.fontBody
                        color: Theme.textSubtle
                        wrapMode: Text.WordWrap
                    }
                }
            }

            // ---- the three steps ----
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space3

                StepCard {
                    number: 1
                    heading: qsTr("Sign in in the browser")
                    body: qsTr("Use your PlayStation account. The password is typed on Sony's own page, never in this app.")
                    active: dialog.activeStep === 0
                    complete: dialog.activeStep >= 1

                    // mini browser window with a sign-in form
                    Rectangle {
                        anchors.centerIn: parent
                        width: Math.min(parent.width, 190 * Theme.s)
                        height: parent.height
                        radius: 6
                        color: Qt.rgba(1, 1, 1, 0.06)
                        border.width: 1
                        border.color: Qt.rgba(1, 1, 1, 0.18)
                        Row {
                            x: 8
                            y: 7
                            spacing: 4
                            Repeater {
                                model: 3
                                Rectangle { width: 6; height: 6; radius: 3; color: Qt.rgba(1, 1, 1, 0.3) }
                            }
                        }
                        Rectangle {
                            x: 36; y: 4; width: parent.width - 44; height: 12; radius: 6
                            color: Qt.rgba(1, 1, 1, 0.08)
                        }
                        Column {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 26 * Theme.s
                            spacing: 5 * Theme.s
                            Rectangle { width: 110 * Theme.s; height: 10 * Theme.s; radius: 3; color: Qt.rgba(1, 1, 1, 0.14) }
                            Rectangle { width: 110 * Theme.s; height: 10 * Theme.s; radius: 3; color: Qt.rgba(1, 1, 1, 0.14) }
                            Rectangle {
                                width: 110 * Theme.s; height: 16 * Theme.s; radius: 8; color: Theme.accent
                                Label {
                                    anchors.centerIn: parent
                                    text: qsTr("Sign in")
                                    font.pixelSize: Math.round(10 * Theme.s)
                                    font.bold: true
                                    color: Theme.text
                                }
                            }
                        }
                    }
                }

                StepCard {
                    number: 2
                    heading: qsTr("Copy the address")
                    body: qsTr("When the page goes blank, copy the address (%1+L, %1+C).").arg(Chiaki.caps.modifierLabel)
                    active: dialog.activeStep === 1
                    complete: dialog.activeStep >= 2

                    Column {
                        anchors.centerIn: parent
                        spacing: Theme.space2
                        // address bar with the selected redirect address
                        Rectangle {
                            width: 200 * Theme.s
                            height: 26 * Theme.s
                            radius: 13 * Theme.s
                            color: Qt.rgba(1, 1, 1, 0.08)
                            border.width: 1
                            border.color: Qt.rgba(1, 1, 1, 0.18)
                            clip: true
                            Rectangle {
                                anchors {
                                    left: parent.left
                                    leftMargin: 10 * Theme.s
                                    verticalCenter: parent.verticalCenter
                                }
                                width: urlLabel.implicitWidth + 4
                                height: urlLabel.implicitHeight + 2
                                color: Qt.rgba(0, 0.655, 1, 0.45)
                                radius: 2
                                Label {
                                    id: urlLabel
                                    anchors.centerIn: parent
                                    text: "remoteplay.dl.playstation.net/…?code=…"
                                    font.pixelSize: Math.round(10 * Theme.s)
                                    color: Theme.text
                                }
                            }
                        }
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 4
                            KeyCap { key: Chiaki.caps.modifierLabel }
                            Label { text: "+"; color: Theme.textSubtle; anchors.verticalCenter: parent.verticalCenter }
                            KeyCap { key: "L" }
                            Item { width: Theme.space3; height: 1 }
                            KeyCap { key: Chiaki.caps.modifierLabel }
                            Label { text: "+"; color: Theme.textSubtle; anchors.verticalCenter: parent.verticalCenter }
                            KeyCap { key: "C" }
                        }
                    }
                }

                StepCard {
                    number: 3
                    heading: qsTr("Done")
                    body: qsTr("%1 picks the address up automatically. No need to paste it.").arg(Chiaki.caps.appName)
                    active: dialog.activeStep === 2
                    complete: dialog.activeStep >= 3

                    Rectangle {
                        anchors.centerIn: parent
                        width: 64 * Theme.s
                        height: width
                        radius: width / 2
                        color: dialog.done ? Qt.rgba(0.4, 0.73, 0.42, 0.2) : Qt.rgba(1, 1, 1, 0.06)
                        border.width: 2
                        border.color: dialog.done ? Theme.success : Qt.rgba(1, 1, 1, 0.18)
                        Label {
                            anchors.centerIn: parent
                            text: "✓"
                            font.pixelSize: Math.round(30 * Theme.s)
                            font.bold: true
                            color: dialog.done ? Theme.success : Theme.textDisabled
                        }
                    }
                }
            }

            // ---- status / actions ----
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: statusCol.implicitHeight + 2 * Theme.space4
                radius: Theme.radiusM
                color: Theme.card
                border.width: 1
                border.color: dialog.failed ? Theme.danger : (dialog.done ? Theme.success : Theme.cardBorder)

                ColumnLayout {
                    id: statusCol
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                        margins: Theme.space4
                    }
                    spacing: Theme.space3

                    // status line
                    RowLayout {
                        Layout.fillWidth: true
                        visible: dialog.stage.length > 0 || dialog.localError.length > 0
                        spacing: Theme.space3
                        Spinner {
                            visible: dialog.waiting || dialog.busy
                            running: visible
                        }
                        Image {
                            visible: dialog.done || dialog.failed
                            Layout.preferredWidth: 28 * Theme.s
                            Layout.preferredHeight: 28 * Theme.s
                            sourceSize: Qt.size(width, height)
                            source: dialog.done ? "qrc:/icons/success.svg" : "qrc:/icons/error.svg"
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                font.pixelSize: Theme.fontLabel
                                font.bold: true
                                wrapMode: Text.WordWrap
                                color: dialog.failed ? Theme.danger : (dialog.done ? Theme.success : Theme.text)
                                text: {
                                    if (dialog.localError.length)
                                        return qsTr("Could not continue");
                                    switch (dialog.stage) {
                                    case "waitingForBrowser": return qsTr("Waiting for you to copy the address in the browser…");
                                    case "exchanging": return qsTr("Checking the sign-in…");
                                    case "fetchingAccount": return qsTr("Getting your account details…");
                                    case "done":
                                        return Chiaki.psnOnlineId.length
                                               ? qsTr("Signed in as %1").arg(dialog.streamer ? qsTr("(hidden)") : Chiaki.psnOnlineId)
                                               : qsTr("Signed in");
                                    case "failed": return qsTr("Sign-in failed");
                                    default: return "";
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                font.pixelSize: Theme.fontBody
                                color: Theme.textSubtle
                                wrapMode: Text.WordWrap
                                text: {
                                    if (dialog.localError.length)
                                        return dialog.localError;
                                    if (dialog.stage === "failed")
                                        return dialog.message.length ? dialog.message : qsTr("Try again. If the browser shows an error page, sign in once more.");
                                    if (dialog.stage === "waitingForBrowser")
                                        return qsTr("The sign-in link is also in your clipboard, if you want to open it in another browser.");
                                    if (dialog.stage === "done")
                                        return qsTr("You can now play over the internet and link consoles without a code.");
                                    return dialog.message;
                                }
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: dialog.stage.length === 0 && !dialog.localError.length
                        text: qsTr("Your browser opens Sony's sign-in page. Come back here when the page goes blank.")
                        font.pixelSize: Theme.fontBody
                        color: Theme.textSubtle
                        wrapMode: Text.WordWrap
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space3

                        AppButton {
                            id: startButton
                            visible: dialog.stage.length === 0 && !dialog.localError.length
                            kind: "primary"
                            glyph: "confirm"
                            text: Chiaki.embeddedPsnLoginAvailable ? qsTr("Sign in") : qsTr("Open the sign-in page")
                            onClicked: dialog.begin()
                        }
                        AppButton {
                            id: continueButton
                            visible: dialog.done
                            kind: "primary"
                            glyph: "confirm"
                            text: (dialog.reason === "onboarding" || dialog.reason === "wizard") ? qsTr("Continue: add a console")
                                                                                                 : qsTr("Continue")
                            onClicked: dialog.finish()
                        }
                        AppButton {
                            id: retryButton
                            visible: dialog.failed
                            kind: "primary"
                            glyph: "confirm"
                            text: qsTr("Try again")
                            onClicked: dialog.begin()
                        }
                        AppButton {
                            id: reopenButton
                            visible: dialog.waiting
                            kind: "secondary"
                            text: qsTr("Open the browser again")
                            onClicked: dialog.begin()
                        }
                        AppButton {
                            id: manualToggle
                            visible: !dialog.done && !dialog.showManual
                            kind: "tertiary"
                            text: qsTr("Paste manually")
                            onClicked: {
                                dialog.showManual = true;
                                Qt.callLater(() => pasteButton.forceActiveFocus(Qt.TabFocusReason));
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }
                }
            }

            // ---- manual paste fallback ----
            Rectangle {
                Layout.fillWidth: true
                visible: dialog.showManual && !dialog.done
                implicitHeight: manualCol.implicitHeight + 2 * Theme.space4
                radius: Theme.radiusM
                color: Theme.card
                border.width: 1
                border.color: Theme.cardBorder

                ColumnLayout {
                    id: manualCol
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                        margins: Theme.space4
                    }
                    spacing: Theme.space3

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Paste the address yourself")
                        font.pixelSize: Theme.fontLabel
                        font.bold: true
                        color: Theme.text
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Copy the address of the blank page, then choose Paste and continue. Some browsers shorten the address in the bar; the copied text is still complete.")
                        font.pixelSize: Theme.fontBody
                        color: Theme.textSubtle
                        wrapMode: Text.WordWrap
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space3
                        EntryField {
                            id: manualField
                            Layout.fillWidth: true
                            placeholderText: qsTr("https://remoteplay.dl.playstation.net/…  (empty = use the clipboard)")
                            echoMode: dialog.streamer ? TextInput.Password : TextInput.Normal
                            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
                            enabled: !dialog.busy
                            onSubmitted: dialog.submitManual()
                        }
                        AppButton {
                            id: pasteButton
                            kind: "secondary"
                            text: qsTr("Paste and continue")
                            enabled: !dialog.busy
                            onClicked: dialog.submitManual()
                        }
                    }
                }
            }

            Item { Layout.preferredHeight: Theme.space4 }
        }
    }
}
