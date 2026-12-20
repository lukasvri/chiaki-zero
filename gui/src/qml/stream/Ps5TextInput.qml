import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"

// Types into a PS5 text field with the PC keyboard. When the PS5 opens its on-screen keyboard
// (Chiaki.session.ps5KeyboardRequested, only with Settings > Keyboard & mouse > PS5 text entry on),
// a text field appears at the bottom, prefilled with the console's text. Typing is mirrored to the
// PS5 live; Enter sends and closes the PS5 keyboard, Esc cancels it.
Item {
    id: input

    readonly property bool active: bar.visible
    // StreamView grabs the keyboard for the field while it is shown (and releases it afterwards).
    signal grabRequested(Item item)
    signal releaseRequested()

    property bool grabbed: false

    function open(text) {
        field.text = text || "";
        field.cursorPosition = field.text.length;
        bar.visible = true;
        if (!grabbed) {
            grabbed = true;
            grabRequested(field);
        } else {
            field.forceActiveFocus(Qt.TabFocusReason);
        }
    }
    function close() {
        if (!bar.visible)
            return;
        bar.visible = false;
        if (grabbed) {
            grabbed = false;
            releaseRequested();
        }
    }
    function accept() {
        if (Chiaki.session) {
            Chiaki.session.sendPs5KeyboardText(field.text);
            Chiaki.session.acceptPs5Keyboard();
        }
        close();
    }
    function reject() {
        if (Chiaki.session)
            Chiaki.session.rejectPs5Keyboard();
        close();
    }

    Connections {
        target: Chiaki.session
        ignoreUnknownSignals: true
        function onPs5KeyboardRequested(initialText) { input.open(initialText); }
        function onPs5KeyboardTextChanged(text) {
            // The console changed its text (e.g. its own keyboard): follow unless the user is typing.
            if (bar.visible && text !== field.text && !field.activeFocus)
                field.text = text;
        }
        function onPs5KeyboardClosed() { input.close(); }
    }
    Connections {
        target: Chiaki
        function onSessionChanged() {
            if (!Chiaki.session)
                input.close();
        }
    }

    Rectangle {
        id: bar
        visible: false
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.space6
        anchors.leftMargin: Math.max(Theme.space6, (parent.width - 900 * Theme.s) / 2)
        anchors.rightMargin: anchors.leftMargin
        implicitHeight: barColumn.implicitHeight + 2 * Theme.space4
        radius: Theme.radiusL
        color: Theme.alpha(Theme.surface2, 0.97)
        border.width: 1
        border.color: Theme.stroke

        ColumnLayout {
            id: barColumn
            anchors.fill: parent
            anchors.margins: Theme.space4
            spacing: Theme.space2

            RowLayout {
                Layout.fillWidth: true
                Image {
                    source: "qrc:/icons/keyboard.svg"
                    Layout.preferredWidth: 20 * Theme.s
                    Layout.preferredHeight: 20 * Theme.s
                    sourceSize: Qt.size(width, height)
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Type for the PS5")
                    font.pixelSize: Theme.fontLabel
                    font.bold: true
                    color: Theme.text
                }
                Label {
                    text: qsTr("Enter sends · Esc cancels")
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textSubtle
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space3
                TextField {
                    id: field
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontLabel
                    selectByMouse: true
                    onTextEdited: if (Chiaki.session) Chiaki.session.sendPs5KeyboardText(text)
                    Keys.onReturnPressed: (event) => { input.accept(); event.accepted = true; }
                    Keys.onEnterPressed: (event) => { input.accept(); event.accepted = true; }
                    Keys.onEscapePressed: (event) => { input.reject(); event.accepted = true; }
                }
                AppButton {
                    kind: "secondary"
                    text: qsTr("Cancel")
                    focusPolicy: Qt.NoFocus
                    onClicked: input.reject()
                }
                AppButton {
                    kind: "primary"
                    text: qsTr("Send")
                    focusPolicy: Qt.NoFocus
                    onClicked: input.accept()
                }
            }
        }
    }
}
