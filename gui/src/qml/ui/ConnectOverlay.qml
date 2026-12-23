import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "."

// "Connecting to <PS5>" screen used by AutoConnectView (wake / auto-connect) and PsnView (PSN
// connect and linking). Driven by Chiaki.connectProgress:
//   steps with the current one highlighted, a countdown ring while waiting for the console,
//   "Attempt n of m", Cancel (Esc / Circle / right-click) from the first moment.
//   phase "failed": the error stays, with Try again (if possible) and Back.
//   phase "registered" (linking without play): "Linked" with Play now and Done.
// The view goes home by itself when the connect ended without a stream (phase idle, no session).
// The wrapper (AutoConnectView / PsnView) sets `flow` ("lan" | "psn") as a hint for the step list.
Rectangle {
    id: overlay
    property string flow: "lan"
    property string sessionErrorTitle: ""
    property string sessionErrorText: ""
    property bool cancelling: false

    readonly property var progress: Chiaki.connectProgress || ({})
    readonly property string phase: progress.phase || "idle"
    readonly property string hostName: progress.hostName || ""
    readonly property bool failed: phase === "failed" || (sessionErrorTitle.length > 0 && phase === "idle")
    readonly property bool linkedDone: phase === "registered" && !progress.playAfter
    readonly property bool busy: !failed && !linkedDone && !cancelling
    property string lastActivePhase: ""
    property bool linkFlow: false
    property bool psnFlow: flow === "psn"

    signal leave()

    color: Theme.bgBottom

    function noteProgress() {
        if (phase === "registering" || phase === "registered")
            linkFlow = true;
        if (phase === "psnRefreshingToken" || phase === "psnLinking" || phase === "psnDataConnection")
            psnFlow = true;
        if (phase !== "failed" && phase !== "idle")
            lastActivePhase = phase;
        focusTimer.restart();
    }
    onPhaseChanged: noteProgress()
    Component.onCompleted: noteProgress()

    readonly property var steps: {
        const s = [];
        if (linkFlow) {
            s.push({ id: "registering", label: qsTr("Linking the console with your PlayStation account") });
            s.push({ id: "registered", label: qsTr("Linked") });
            if (progress.playAfter)
                s.push({ id: "starting", label: qsTr("Starting the stream") });
        } else if (psnFlow) {
            s.push({ id: "psnRefreshingToken", label: qsTr("Signing in to PlayStation") });
            s.push({ id: "psnLinking", label: qsTr("Reaching the console over the internet") });
            s.push({ id: "psnDataConnection", label: qsTr("Opening the connection") });
            s.push({ id: "starting", label: qsTr("Starting the stream") });
        } else {
            s.push({ id: "waking", label: qsTr("Waking the console") });
            s.push({ id: "waitingForConsole", label: qsTr("Waiting for the console") });
            s.push({ id: "starting", label: qsTr("Starting the stream") });
        }
        return s;
    }
    readonly property int currentStep: {
        const p = failed ? lastActivePhase : (linkedDone ? "registered" : phase);
        for (let i = 0; i < steps.length; ++i) {
            if (steps[i].id === p)
                return i;
        }
        return phase === "idle" ? 0 : -1;
    }

    readonly property string titleText: {
        const name = hostName || qsTr("your console");
        if (cancelling)
            return qsTr("Cancelling…");
        if (failed)
            return linkFlow ? qsTr("Couldn't link %1").arg(name) : qsTr("Couldn't connect to %1").arg(name);
        if (linkedDone)
            return qsTr("%1 is linked").arg(name);
        if (linkFlow)
            return qsTr("Linking %1").arg(name);
        if (phase === "waking" || phase === "waitingForConsole")
            return qsTr("Waking %1").arg(name);
        return qsTr("Connecting to %1").arg(name);
    }
    readonly property string errorText: {
        if (progress.error)
            return progress.error;
        if (sessionErrorText)
            return sessionErrorText;
        return sessionErrorTitle;
    }

    // ---- actions ----
    function cancel() {
        if (failed || linkedDone) {
            back();
            return;
        }
        if (cancelling)
            return;
        cancelling = true;
        Chiaki.cancelConnect();
        if (Chiaki.autoConnect)
            Chiaki.stopAutoConnect();
        if (!Chiaki.session)
            leave();
        else
            cancelFallback.start();
    }
    function back() {
        if (phase !== "idle")
            Chiaki.cancelConnect();
        leave();
    }
    function retry() {
        sessionErrorTitle = "";
        sessionErrorText = "";
        Chiaki.retryLastConnect();
    }
    function playOverTailscale() {
        sessionErrorTitle = "";
        sessionErrorText = "";
        Chiaki.connectToHostVia(Chiaki.tailscaleHostId, "tailscale");
    }
    function playNow() {
        const id = progress.hostId;
        if (id)
            Chiaki.connectToHostId(id);
        else
            leave();
    }

    function firstButton() {
        return [retryButton, playButton, tailscaleButton].find((b) => b.visible) || backButton;
    }
    function focusPrimary() {
        if (failed)
            firstButton().forceActiveFocus(Qt.TabFocusReason);
        else if (linkedDone)
            playButton.forceActiveFocus(Qt.TabFocusReason);
        else if (cancelButton.visible)
            cancelButton.forceActiveFocus(Qt.TabFocusReason);
    }
    Timer {
        id: focusTimer
        interval: 0
        onTriggered: overlay.focusPrimary()
    }

    // ends without a stream -> home (after a short settle, phases can pass through idle)
    readonly property bool shouldLeave: phase === "idle" && !Chiaki.session && !Chiaki.autoConnect
                                        && !failed && !cancelling
    onShouldLeaveChanged: {
        if (shouldLeave)
            leaveTimer.restart();
        else
            leaveTimer.stop();
    }
    Timer {
        id: leaveTimer
        interval: 600
        onTriggered: {
            if (overlay.shouldLeave)
                overlay.leave();
        }
    }
    Timer {
        id: cancelFallback
        interval: 6000
        onTriggered: overlay.leave()
    }
    Connections {
        target: Chiaki
        function onSessionChanged() {
            if (overlay.cancelling && !Chiaki.session)
                overlay.leave();
        }
    }

    Keys.onEscapePressed: cancel()
    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Q && (event.modifiers & Qt.ControlModifier)) {
            cancel();
            event.accepted = true;
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onClicked: overlay.cancel()
    }

    // ---- background ----
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.bgHero }
            GradientStop { position: 0.6; color: Theme.bgTop }
            GradientStop { position: 1.0; color: Theme.bgBottom }
        }
        DitheredBackground { midStop: 0.6 }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Theme.space8, Math.round(620 * Theme.s))
        spacing: Theme.space4

        // console art + countdown ring
        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.round(220 * Theme.s)
            Layout.preferredHeight: Math.round(150 * Theme.s)

            Image {
                anchors.centerIn: parent
                width: parent.width
                height: parent.height
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(width * 2, height * 2)
                source: "image://svg/console-ps" + (overlay.progress.ps5 === false ? "4" : "5")
                        + (overlay.phase === "waking" || overlay.phase === "waitingForConsole" ? "#light_standby" : "#light_on")
                opacity: overlay.failed ? 0.4 : 0.9
            }

            // countdown ring (waiting for the console to wake up)
            Item {
                id: ring
                readonly property real fraction: Math.max(0, Math.min(1, (overlay.progress.secondsLeft || 0) / 25))
                visible: overlay.phase === "waitingForConsole" && !overlay.cancelling
                width: Math.round(64 * Theme.s)
                height: width
                anchors {
                    right: parent.right
                    bottom: parent.bottom
                    rightMargin: -Theme.space4
                    bottomMargin: -Theme.space2
                }
                onFractionChanged: ringCanvas.requestPaint()

                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: Theme.bgTop
                    border.width: 1
                    border.color: Theme.stroke
                }
                Canvas {
                    id: ringCanvas
                    anchors.fill: parent
                    onPaint: {
                        const ctx = getContext("2d");
                        ctx.reset();
                        const r = width / 2 - 4;
                        ctx.lineWidth = 4;
                        ctx.strokeStyle = "rgba(255, 255, 255, 0.12)";
                        ctx.beginPath();
                        ctx.arc(width / 2, height / 2, r, 0, 2 * Math.PI);
                        ctx.stroke();
                        ctx.strokeStyle = String(Theme.warning);
                        ctx.lineCap = "round";
                        ctx.beginPath();
                        ctx.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + 2 * Math.PI * ring.fraction);
                        ctx.stroke();
                    }
                }
                Label {
                    anchors.centerIn: parent
                    text: overlay.progress.secondsLeft || 0
                    font.pixelSize: Theme.fontTitle
                    font.bold: true
                    color: Theme.text
                }
            }
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: overlay.titleText
            font.pixelSize: Theme.fontHeadline
            font.weight: Theme.weightBold
            font.letterSpacing: Theme.trackingHeadline
            color: Theme.text
        }

        // attempt / status line
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            visible: text.length > 0
            color: Theme.textSubtle
            font.pixelSize: Theme.fontBody
            text: {
                if (overlay.failed || overlay.cancelling)
                    return "";
                if (overlay.linkedDone)
                    return qsTr("You can play on it from this PC now.");
                if (overlay.phase === "waitingForConsole")
                    return qsTr("The console is starting up. This usually takes 10–20 seconds.");
                if ((overlay.progress.maxAttempts || 0) > 1)
                    return qsTr("Attempt %1 of %2").arg(overlay.progress.attempt || 1).arg(overlay.progress.maxAttempts);
                if (overlay.phase === "idle" && Chiaki.autoConnect)
                    return qsTr("Waiting for the console to show up on the network…");
                return "";
            }
        }

        // steps
        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: Theme.space2
            visible: !overlay.cancelling
            implicitHeight: stepColumn.implicitHeight + 2 * Theme.space4
            radius: Theme.radiusM
            color: Theme.surface2
            border.width: 1
            border.color: Theme.strokeStrong

            Elevation {
                level: 2
            }

            ColumnLayout {
                id: stepColumn
                anchors {
                    left: parent.left
                    right: parent.right
                    top: parent.top
                    margins: Theme.space4
                }
                spacing: Theme.space3

                Repeater {
                    model: overlay.steps

                    RowLayout {
                        id: stepRow
                        required property var modelData
                        required property int index
                        readonly property bool done: overlay.currentStep > index || (overlay.linkedDone && index <= overlay.currentStep)
                        readonly property bool active: overlay.currentStep === index && !overlay.linkedDone
                        readonly property bool failedHere: overlay.failed && active

                        Layout.fillWidth: true
                        spacing: Theme.space3

                        Item {
                            Layout.preferredWidth: Math.round(22 * Theme.s)
                            Layout.preferredHeight: Layout.preferredWidth

                            Rectangle {
                                anchors.fill: parent
                                radius: width / 2
                                color: stepRow.failedHere ? Theme.danger : (stepRow.done ? Theme.success : "transparent")
                                border.width: stepRow.done || stepRow.failedHere ? 0 : 2
                                border.color: stepRow.active ? Theme.accent : Theme.outline
                            }
                            Icon {
                                anchors.centerIn: parent
                                visible: stepRow.done || stepRow.failedHere
                                source: stepRow.failedHere ? "qrc:/icons/close.svg" : "qrc:/icons/check.svg"
                                size: Math.round(parent.width * 0.7)
                                color: Theme.onColor(stepRow.failedHere ? Theme.danger : Theme.success)
                            }
                            Spinner {
                                anchors.centerIn: parent
                                size: parent.width + 10
                                visible: stepRow.active && !overlay.failed
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: stepRow.modelData.label
                            elide: Text.ElideRight
                            font.pixelSize: Theme.fontBody
                            font.weight: stepRow.active ? Theme.weightSemibold : Theme.weightRegular
                            color: stepRow.failedHere ? Theme.danger
                                 : (stepRow.active ? Theme.text : (stepRow.done ? Theme.textSubtle : Theme.textMuted))
                        }
                    }
                }
            }
        }

        // error
        Rectangle {
            Layout.fillWidth: true
            visible: overlay.failed && overlay.errorText.length > 0
            implicitHeight: errorLabel.implicitHeight + 2 * Theme.space4
            radius: Theme.radiusM
            color: Theme.tint(Theme.danger)
            border.width: 1
            border.color: Theme.tintStroke(Theme.danger)

            Label {
                id: errorLabel
                anchors {
                    left: parent.left
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                    margins: Theme.space4
                }
                text: overlay.errorText
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.text
                font.pixelSize: Theme.fontBody
            }
        }

        Spinner {
            Layout.alignment: Qt.AlignHCenter
            size: Math.round(40 * Theme.s)
            visible: overlay.cancelling
        }

        // buttons
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Theme.space2
            spacing: Theme.space3

            AppButton {
                id: cancelButton
                visible: overlay.busy
                kind: "secondary"
                large: true
                glyph: "back"
                text: qsTr("Cancel")
                onClicked: overlay.cancel()
                Keys.onUpPressed: {}
                Keys.onDownPressed: {}
            }
            AppButton {
                id: retryButton
                visible: overlay.failed && overlay.progress.canRetry !== false
                kind: "primary"
                large: true
                glyph: activeFocus ? "confirm" : ""
                text: qsTr("Try again")
                onClicked: overlay.retry()
                Keys.onUpPressed: {}
                Keys.onDownPressed: {}
                Keys.onRightPressed: (tailscaleButton.visible ? tailscaleButton : backButton).forceActiveFocus(Qt.TabFocusReason)
            }
            // PSN did not work, and the console answers this way right now
            AppButton {
                id: tailscaleButton
                visible: overlay.failed && Chiaki.tailscaleHostId !== ""
                kind: "secondary"
                large: true
                glyph: activeFocus ? "confirm" : ""
                text: qsTr("Play over Tailscale")
                onClicked: overlay.playOverTailscale()
                Keys.onUpPressed: {}
                Keys.onDownPressed: {}
                Keys.onLeftPressed: if (retryButton.visible) retryButton.forceActiveFocus(Qt.TabFocusReason)
                Keys.onRightPressed: backButton.forceActiveFocus(Qt.TabFocusReason)
                onVisibleChanged: if (!visible && activeFocus) overlay.focusPrimary()
            }
            AppButton {
                id: playButton
                visible: overlay.linkedDone
                kind: "primary"
                large: true
                glyph: activeFocus ? "confirm" : ""
                text: qsTr("Play now")
                onClicked: overlay.playNow()
                Keys.onUpPressed: {}
                Keys.onDownPressed: {}
                Keys.onRightPressed: backButton.forceActiveFocus(Qt.TabFocusReason)
            }
            AppButton {
                id: backButton
                visible: overlay.failed || overlay.linkedDone
                kind: "secondary"
                large: true
                glyph: "back"
                text: overlay.linkedDone ? qsTr("Done") : qsTr("Back")
                onClicked: overlay.back()
                Keys.onUpPressed: {}
                Keys.onDownPressed: {}
                Keys.onLeftPressed: (tailscaleButton.visible ? tailscaleButton : overlay.firstButton()).forceActiveFocus(Qt.TabFocusReason)
            }
        }
    }
}
