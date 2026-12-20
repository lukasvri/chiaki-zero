import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "ui"

// Modal question with up to three buttons: accept (primary, or red when `danger`), reject
// (secondary) and an optional cancel (tertiary). Left/Right move between the buttons,
// Enter/Cross presses the focused one, Esc/Circle or a click outside cancels.
//   callback        - accept
//   rejectCallback  - reject button
//   cancelCallback  - Esc / outside / cancel button; when not set, rejectCallback (compatibility)
// The callback runs after the dialog closed and the focus went back, so it may open another dialog.
// Chrome (card, scrim, title, motion) comes from ui/AppDialog.
AppDialog {
    id: dialog
    property alias text: label.text
    property var callback
    property var rejectCallback
    property var cancelCallback
    property string acceptText: qsTr("Yes")
    property string rejectText: qsTr("No")
    property string cancelText: ""
    property bool danger: false
    property bool newDialogOpen: false
    property string decision: ""

    // focus is restored in onClosed below, before the callback runs
    autoRestoreFocus: false

    // Restore the default labels and callbacks (Main calls this before configuring a new question).
    function resetOptions() {
        acceptText = qsTr("Yes");
        rejectText = qsTr("No");
        cancelText = "";
        danger = false;
        callback = null;
        rejectCallback = null;
        cancelCallback = null;
    }

    function choose(d) {
        decision = d;
        close();
    }

    function buttonsShown() {
        return [cancelButton, rejectButton, acceptButton].filter((b) => b.visible);
    }
    function step(item, dir) {
        const list = buttonsShown();
        const i = list.indexOf(item);
        const j = i + dir;
        if (i >= 0 && j >= 0 && j < list.length)
            list[j].forceActiveFocus(Qt.TabFocusReason);
    }

    onOpened: {
        decision = "";
        newDialogOpen = false;
        const first = danger && rejectButton.visible ? rejectButton : acceptButton;
        first.forceActiveFocus(Qt.TabFocusReason);
    }

    onClosed: {
        const d = decision;
        decision = "";
        let cb = null;
        if (d === "accept")
            cb = callback;
        else if (d === "reject")
            cb = rejectCallback;
        else
            cb = (cancelCallback !== undefined && cancelCallback !== null) ? cancelCallback : rejectCallback;
        if (restoreFocusItem && restoreFocusItem.visible)
            restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
        if (typeof cb === "function") {
            newDialogOpen = true;
            cb();
        }
    }

    contentItem: FocusScope {
        // Width from the unwrapped text and the button row only (never from the wrapped label's own
        // layout), so the width cannot feed back into itself (that gave a popup polish loop).
        implicitWidth: Math.max(Math.min(Math.ceil(textMetrics.advanceWidth) + 2, dialog.maxContentWidth),
                                buttonRow.implicitWidth, Math.round(360 * Theme.s))
        implicitHeight: column.implicitHeight

        TextMetrics {
            id: textMetrics
            font: label.font
            text: label.text
        }

        Keys.onEscapePressed: dialog.choose("cancel")

        ColumnLayout {
            id: column
            anchors.fill: parent
            spacing: Theme.space6

            Label {
                id: label
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Theme.textSubtle
                font.pixelSize: Theme.fontBody
                lineHeight: Theme.lineHeightBody
            }

            RowLayout {
                id: buttonRow
                Layout.alignment: Qt.AlignRight
                spacing: Theme.space2

                AppButton {
                    id: cancelButton
                    visible: dialog.cancelText.length > 0
                    kind: "tertiary"
                    text: dialog.cancelText
                    glyph: Chiaki.lastInputFromController ? (activeFocus ? "confirm" : "back") : ""
                    onClicked: dialog.choose("cancel")
                    Keys.onLeftPressed: dialog.step(cancelButton, -1)
                    Keys.onRightPressed: dialog.step(cancelButton, 1)
                    Keys.onUpPressed: {}
                    Keys.onDownPressed: {}
                }
                AppButton {
                    id: rejectButton
                    visible: dialog.rejectText.length > 0
                    kind: "secondary"
                    text: dialog.rejectText
                    glyph: Chiaki.lastInputFromController ? (activeFocus ? "confirm" : (cancelButton.visible ? "" : "back")) : ""
                    onClicked: dialog.choose("reject")
                    Keys.onLeftPressed: dialog.step(rejectButton, -1)
                    Keys.onRightPressed: dialog.step(rejectButton, 1)
                    Keys.onUpPressed: {}
                    Keys.onDownPressed: {}
                }
                AppButton {
                    id: acceptButton
                    kind: dialog.danger ? "danger" : "primary"
                    text: dialog.acceptText
                    glyph: Chiaki.lastInputFromController && activeFocus ? "confirm" : ""
                    onClicked: dialog.choose("accept")
                    Keys.onLeftPressed: dialog.step(acceptButton, -1)
                    Keys.onRightPressed: dialog.step(acceptButton, 1)
                    Keys.onUpPressed: {}
                    Keys.onDownPressed: {}
                }
            }
        }
    }
}
