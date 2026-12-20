pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "."
import "../controls" as C

// Popup that captures the next key, mouse button or wheel step for one action of the key binding page.
//
//   KeyCaptureDialog {
//       id: capture
//       actionLabel: (a) => page.actionName(a)          // names for the "Already used by" text
//       onAccepted: (binding, replaceOthers) => ...      // binding = {input, action, mode, value}
//       onClearRequested: (action) => ...
//   }
//   capture.openFor("CROSS", currentBindingsArray)
//
// Keyboard: physical keys are captured by scan code (layout independent). Synthesized keys from a
// controller (scan code 0) navigate instead: Circle cancels, D-pad moves to the buttons, Cross presses
// them. A tap on Esc cancels, holding Esc for a moment binds Esc. F1 / F2 / F11 and the Windows keys
// are reserved. After a capture the dialog shows the input, conflicts and the mode before saving.
Popup {
    id: dialog

    property string action: ""
    property var bindings: []
    property var actionLabel: null
    signal accepted(var binding, bool replaceOthers)
    signal clearRequested(string action)

    // "listen" | "review"
    property string phase: "listen"
    property string capturedInput: ""
    property string message: ""
    property int modeIndex: 0
    property real strength: 1.0

    readonly property var modes: ["hold", "toggle", "turbo"]
    readonly property bool analogAction: ["L2", "R2", "LS_UP", "LS_DOWN", "LS_LEFT", "LS_RIGHT",
        "RS_UP", "RS_DOWN", "RS_LEFT", "RS_RIGHT"].indexOf(action) >= 0
    readonly property var disabledModes: {
        if (action === "MIC" || action === "CAPTURE_TOGGLE" || action === "TOUCHPAD_DRAG" || action === "VEHICLE_TOGGLE")
            return [1, 2];
        if (action === "WALK")
            return [2];
        return [];
    }
    readonly property var reservedScanCodes: ({
        59: qsTr("F1 opens the stream menu"),
        60: qsTr("F2 shows the stream statistics"),
        87: qsTr("F11 switches full screen"),
        347: qsTr("The system key belongs to the system"),
        348: qsTr("The system key belongs to the system")
    })

    function labelFor(a) {
        return typeof actionLabel === "function" ? actionLabel(a) : a;
    }
    function inputName(input) {
        return Chiaki.settings.kbmInputName(input);
    }
    function currentForAction() {
        return (bindings || []).filter((b) => b.action === action);
    }
    function conflicts() {
        if (!capturedInput)
            return [];
        return (bindings || []).filter((b) => b.input === capturedInput && b.action !== action);
    }
    function existingSame() {
        return (bindings || []).find((b) => b.input === capturedInput && b.action === action);
    }

    function openFor(actionId, currentBindings) {
        action = actionId;
        bindings = currentBindings || [];
        listen();
        open();
    }
    function listen() {
        phase = "listen";
        capturedInput = "";
        message = "";
        escHold.stop();
        captureArea.forceActiveFocus(Qt.TabFocusReason);
    }
    function capture(input) {
        if (phase !== "listen")
            return;
        capturedInput = input;
        const same = existingSame();
        modeIndex = same ? Math.max(0, modes.indexOf(same.mode || "hold")) : 0;
        if (disabledModes.indexOf(modeIndex) >= 0)
            modeIndex = 0;
        strength = same && same.value !== undefined ? same.value : 1.0;
        message = "";
        phase = "review";
        Qt.callLater(() => saveButton.forceActiveFocus(Qt.TabFocusReason));
    }
    function finish(replaceOthers) {
        const b = { input: capturedInput, action: action, mode: modes[modeIndex] };
        if (analogAction && strength < 0.999)
            b.value = Math.round(strength * 100) / 100;
        accepted(b, replaceOthers);
        close();
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(600 * Theme.s, (parent ? parent.width : 800) - 48)
    modal: true
    dim: true
    focus: true
    padding: Theme.space6
    closePolicy: Popup.CloseOnPressOutside
    onClosed: escHold.stop()

    background: Rectangle {
        radius: Theme.radiusL
        color: Theme.bgTop
        border.width: 1
        border.color: Theme.cardBorder
    }

    Timer {
        id: escHold
        interval: 700
        onTriggered: dialog.capture("key:1")
    }

    contentItem: ColumnLayout {
        spacing: Theme.space4

        // Circle / Esc in the review phase (or on a button) closes; the capture area handles its own keys
        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back) {
                if (!event.isAutoRepeat)
                    dialog.close();
                event.accepted = true;
            }
        }

        Label {
            text: qsTr("Bind “%1”").arg(dialog.labelFor(dialog.action))
            font.pixelSize: Theme.fontTitle
            font.bold: true
            color: Theme.text
            Layout.fillWidth: true
            elide: Text.ElideRight
        }

        // ---- listen phase -------------------------------------------------------------------
        Rectangle {
            id: captureArea
            visible: dialog.phase === "listen"
            Layout.fillWidth: true
            Layout.preferredHeight: 150 * Theme.s
            radius: Theme.radiusM
            color: activeFocus ? Theme.accentSoft : Theme.card
            border.width: activeFocus ? Theme.focusWidth : 1
            border.color: activeFocus ? Theme.accent : Theme.cardBorder
            activeFocusOnTab: true
            Behavior on color { ColorAnimation { duration: Theme.animFast } }

            SequentialAnimation on border.color {
                running: captureArea.activeFocus && dialog.visible
                loops: Animation.Infinite
                ColorAnimation { to: Theme.accent; duration: 600 }
                ColorAnimation { to: Qt.rgba(0, 0.655, 1, 0.35); duration: 600 }
            }

            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width - 2 * Theme.space4
                spacing: Theme.space2
                Label {
                    text: qsTr("Press a key, click a mouse button here, or scroll the wheel")
                    font.pixelSize: Theme.fontLabel
                    color: Theme.text
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    Layout.fillWidth: true
                }
                Label {
                    text: escHold.running ? qsTr("Keep holding Esc to bind it…")
                                          : qsTr("Tap Esc to cancel, hold Esc to bind it")
                    font.pixelSize: Theme.fontCaption
                    color: escHold.running ? Theme.accent : Theme.textSubtle
                    horizontalAlignment: Text.AlignHCenter
                    Layout.fillWidth: true
                }
                Label {
                    visible: dialog.message.length > 0
                    text: dialog.message
                    font.pixelSize: Theme.fontBody
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    Layout.fillWidth: true
                }
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                cursorShape: Qt.PointingHandCursor
                onPressed: (mouse) => {
                    captureArea.forceActiveFocus(Qt.MouseFocusReason);
                    switch (mouse.button) {
                    case Qt.LeftButton: dialog.capture("mouse:left"); break;
                    case Qt.RightButton: dialog.capture("mouse:right"); break;
                    case Qt.MiddleButton: dialog.capture("mouse:middle"); break;
                    case Qt.BackButton: dialog.capture("mouse:x1"); break;
                    case Qt.ForwardButton: dialog.capture("mouse:x2"); break;
                    default: break;
                    }
                }
            }
            WheelHandler {
                target: null
                onWheel: (event) => {
                    if (Math.abs(event.angleDelta.y) >= Math.abs(event.angleDelta.x)) {
                        if (event.angleDelta.y !== 0)
                            dialog.capture(event.angleDelta.y > 0 ? "wheel:up" : "wheel:down");
                    } else {
                        dialog.capture(event.angleDelta.x > 0 ? "wheel:right" : "wheel:left");
                    }
                }
            }

            Keys.onPressed: (event) => {
                event.accepted = true;
                if (event.isAutoRepeat)
                    return;
                // Set-1 code on every platform (Windows: unchanged). 0 = synthesized by a controller,
                // -1 = no usable scan code (macOS, unknown key): fall back to the Qt key id.
                const sc = Chiaki.kbmNormaliseScanCode(event.nativeScanCode);
                if (sc === 0) {
                    // synthesized by a controller (or another app): navigation, never captured
                    switch (event.key) {
                    case Qt.Key_Escape:
                    case Qt.Key_Back:
                        dialog.close();
                        break;
                    case Qt.Key_Down:
                    case Qt.Key_Tab: {
                        const next = captureArea.nextItemInFocusChain(true);
                        if (next)
                            next.forceActiveFocus(Qt.TabFocusReason);
                        break;
                    }
                    default:
                        break;
                    }
                    return;
                }
                if (sc === 1 || (sc < 0 && event.key === Qt.Key_Escape)) {
                    escHold.restart();
                    return;
                }
                if (sc < 0) {
                    const qtReserved = ({ [Qt.Key_F1]: 59, [Qt.Key_F2]: 60, [Qt.Key_F11]: 87 });
                    if (qtReserved[event.key] !== undefined) {
                        dialog.message = qsTr("%1 and can't be bound.").arg(dialog.reservedScanCodes[qtReserved[event.key]]);
                        return;
                    }
                    dialog.capture("qtkey:" + event.key);
                    return;
                }
                if (dialog.reservedScanCodes[sc] !== undefined) {
                    dialog.message = qsTr("%1 and can't be bound.").arg(dialog.reservedScanCodes[sc]);
                    return;
                }
                dialog.capture("key:" + sc);
            }
            Keys.onReleased: (event) => {
                event.accepted = true;
                const sc = Chiaki.kbmNormaliseScanCode(event.nativeScanCode);
                const isEsc = sc === 1 || (sc < 0 && event.key === Qt.Key_Escape);
                if (isEsc && !event.isAutoRepeat && escHold.running) {
                    escHold.stop();
                    dialog.close();
                }
            }
        }

        Flow {
            visible: dialog.phase === "listen"
            Layout.fillWidth: true
            spacing: Theme.space2
            Label {
                text: dialog.currentForAction().length > 0 ? qsTr("Bound now:") : qsTr("Not bound yet")
                font.pixelSize: Theme.fontCaption
                color: Theme.textSubtle
                height: Theme.fontCaption + 10
                verticalAlignment: Text.AlignVCenter
            }
            Repeater {
                model: dialog.phase === "listen" ? dialog.currentForAction() : []
                delegate: Rectangle {
                    required property var modelData
                    radius: Theme.radiusS
                    color: Theme.card
                    border.width: 1
                    border.color: Theme.cardBorder
                    width: chipText.implicitWidth + 2 * Theme.space2
                    height: chipText.implicitHeight + 6
                    Label {
                        id: chipText
                        anchors.centerIn: parent
                        text: dialog.inputName(parent.modelData.input)
                        font.pixelSize: Theme.fontCaption
                        color: Theme.text
                    }
                }
            }
        }

        RowLayout {
            visible: dialog.phase === "listen"
            Layout.fillWidth: true
            spacing: Theme.space2
            Item { Layout.fillWidth: true }
            AppButton {
                id: clearButton
                kind: "secondary"
                text: qsTr("Clear all")
                enabled: dialog.currentForAction().length > 0
                visible: dialog.phase === "listen"
                KeyNavigation.right: listenCancel
                onClicked: {
                    dialog.clearRequested(dialog.action);
                    dialog.close();
                }
            }
            AppButton {
                id: listenCancel
                kind: "tertiary"
                glyph: "back"
                text: qsTr("Cancel")
                visible: dialog.phase === "listen"
                lastInFocusChain: true
                KeyNavigation.left: clearButton
                onClicked: dialog.close()
            }
        }

        // ---- review phase -------------------------------------------------------------------
        RowLayout {
            visible: dialog.phase === "review"
            Layout.fillWidth: true
            spacing: Theme.space3
            Rectangle {
                radius: Theme.radiusS
                color: Theme.accentSoft
                border.width: 1
                border.color: Theme.accent
                Layout.preferredWidth: capturedLabel.implicitWidth + 2 * Theme.space4
                Layout.preferredHeight: capturedLabel.implicitHeight + 2 * Theme.space2
                Label {
                    id: capturedLabel
                    anchors.centerIn: parent
                    text: dialog.capturedInput ? dialog.inputName(dialog.capturedInput) : ""
                    font.pixelSize: Theme.fontTitle
                    font.bold: true
                    color: Theme.text
                }
            }
            Label {
                text: "→ " + dialog.labelFor(dialog.action)
                font.pixelSize: Theme.fontLabel
                color: Theme.textSubtle
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
        }

        Label {
            visible: dialog.phase === "review" && dialog.conflicts().length > 0
            text: qsTr("Already used by %1. Replace it?")
                .arg(dialog.conflicts().map((b) => dialog.labelFor(b.action)).join(", "))
            font.pixelSize: Theme.fontBody
            color: Theme.warning
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        ColumnLayout {
            visible: dialog.phase === "review"
            Layout.fillWidth: true
            spacing: Theme.space1
            Label {
                text: qsTr("Mode")
                font.pixelSize: Theme.fontCaption
                color: Theme.textSubtle
            }
            SegmentedControl {
                id: modeControl
                Layout.fillWidth: true
                model: [qsTr("Hold"), qsTr("Toggle"), qsTr("Turbo")]
                currentIndex: dialog.modeIndex
                disabledIndices: dialog.disabledModes
                onActivated: (i) => dialog.modeIndex = i
            }
            Label {
                text: [qsTr("Pressed while you hold the input."),
                       qsTr("Each press switches it on or off."),
                       qsTr("Pressed repeatedly while you hold the input.")][dialog.modeIndex]
                font.pixelSize: Theme.fontCaption
                color: Theme.textSubtle
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
        }

        ColumnLayout {
            visible: dialog.phase === "review" && dialog.analogAction
            Layout.fillWidth: true
            spacing: Theme.space1
            Label {
                text: qsTr("Strength: %1 %").arg(Math.round(dialog.strength * 100))
                font.pixelSize: Theme.fontCaption
                color: Theme.textSubtle
            }
            C.Slider {
                id: strengthSlider
                Layout.fillWidth: true
                from: 0.1
                to: 1.0
                stepSize: 0.05
                value: dialog.strength
                onMoved: dialog.strength = value
            }
        }

        RowLayout {
            visible: dialog.phase === "review"
            Layout.fillWidth: true
            spacing: Theme.space2
            AppButton {
                kind: "tertiary"
                text: qsTr("Try again")
                KeyNavigation.right: reviewCancel
                onClicked: dialog.listen()
            }
            AppButton {
                id: reviewCancel
                kind: "tertiary"
                glyph: "back"
                text: qsTr("Cancel")
                KeyNavigation.right: keepBoth.visible ? keepBoth : saveButton
                onClicked: dialog.close()
            }
            Item { Layout.fillWidth: true }
            AppButton {
                id: keepBoth
                kind: "secondary"
                text: qsTr("Keep both")
                visible: dialog.conflicts().length > 0
                KeyNavigation.left: reviewCancel
                KeyNavigation.right: saveButton
                onClicked: dialog.finish(false)
            }
            AppButton {
                id: saveButton
                kind: "primary"
                glyph: "confirm"
                text: dialog.conflicts().length > 0 ? qsTr("Replace") : qsTr("Save")
                lastInFocusChain: true
                KeyNavigation.left: keepBoth.visible ? keepBoth : reviewCancel
                onClicked: dialog.finish(true)
            }
        }
    }

}
