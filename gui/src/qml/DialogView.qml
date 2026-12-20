import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "ui"

// Full-page dialog pushed on the main StackView: a toolbar with "Back" (Esc / Circle), the title
// (and an optional `header` line under it) and an accept button (Menu / Options, or Ctrl+Enter).
// Enter alone does NOT accept (the controller's Cross is Return, decision A9): only a physical Enter
// inside a single-line text field does.
Item {
    id: dialog
    property alias header: headerLabel.text
    property alias title: titleLabel.text
    property string buttonText: qsTr("Save")
    property alias acceptText: dialog.buttonText
    property alias buttonEnabled: okButton.enabled
    property alias buttonVisible: okButton.visible
    property Item restoreFocusItem
    default property Item mainItem: null

    signal accepted()
    signal rejected()

    function close() {
        root.closeDialog();
    }

    function accept() {
        if (okButton.visible && okButton.enabled)
            dialog.accepted();
    }

    // A single-line text input (TextField / TextInput) has the focus.
    function singleLineInputFocused() {
        const w = dialog.Window.window;
        const item = w ? w.activeFocusItem : null;
        return !!item && ("echoMode" in item) && ("acceptableInput" in item);
    }

    Keys.onEscapePressed: {
        dialog.rejected();
        close();
    }

    Keys.onMenuPressed: accept()

    Keys.onPressed: (event) => {
        if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter)
            return;
        if (event.modifiers & Qt.ControlModifier) {
            accept();
            event.accepted = true;
        } else if (event.nativeScanCode !== 0 && singleLineInputFocused() && okButton.visible && okButton.enabled) {
            // physical Enter in a text field (it already emitted its own accepted())
            accept();
            event.accepted = true;
        }
    }

    StackView.onDeactivating: {
        restoreFocusItem = Window.window.activeFocusItem;
    }

    StackView.onActivated: {
        if (!restoreFocusItem) {
            let item = mainItem ? mainItem.nextItemInFocusChain() : null;
            if (item)
                item.forceActiveFocus(Qt.TabFocusReason);
        } else {
            restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
            restoreFocusItem = null;
        }
    }

    onMainItemChanged: {
        if (mainItem) {
            mainItem.parent = contentItem;
            mainItem.anchors.fill = contentItem;
        }
    }

    // Page background (not when the dialog is shown inside a stream overlay panel).
    Rectangle {
        anchors.fill: parent
        visible: dialog.StackView.view !== null
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.bgTop }
            GradientStop { position: 1.0; color: Theme.bgBottom }
        }
        DitheredBackground {}
    }

    Rectangle {
        id: toolBar
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
        height: Math.round(Theme.toolbarHeight) + (headerLabel.visible ? headerLabel.implicitHeight + Theme.space1 : 0)
        color: Theme.surface1

        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 1
            color: Theme.stroke
        }

        AppButton {
            id: backButton
            anchors {
                left: parent.left
                leftMargin: Theme.space4
                verticalCenter: titleLabel.verticalCenter
            }
            kind: "tertiary"
            glyph: "back"
            icon.source: "qrc:/icons/chevron-left.svg"
            text: qsTr("Back")
            focusPolicy: Qt.NoFocus
            textColor: Theme.text
            onClicked: {
                dialog.rejected();
                dialog.close();
            }
        }

        Label {
            id: titleLabel
            anchors {
                top: parent.top
                topMargin: Math.round(16 * Theme.s)
                horizontalCenter: parent.horizontalCenter
            }
            width: Math.min(implicitWidth, parent.width - 2 * Math.max(backButton.width, okButton.visible ? okButton.width : 0) - 4 * Theme.space4)
            horizontalAlignment: Qt.AlignHCenter
            verticalAlignment: Qt.AlignVCenter
            elide: Text.ElideRight
            font.weight: Theme.weightSemibold
            font.pixelSize: Theme.fontTitleLarge
            color: Theme.text
        }

        Label {
            id: headerLabel
            anchors {
                top: titleLabel.bottom
                topMargin: Theme.space1
                horizontalCenter: parent.horizontalCenter
            }
            width: titleLabel.width > 0 ? Math.max(titleLabel.width, Math.min(implicitWidth, parent.width * 0.6)) : implicitWidth
            visible: text.length > 0
            horizontalAlignment: Qt.AlignHCenter
            elide: Text.ElideRight
            color: Theme.textSubtle
            font.pixelSize: Theme.fontSmall
        }

        AppButton {
            id: okButton
            anchors {
                right: parent.right
                rightMargin: Theme.space4
                verticalCenter: titleLabel.verticalCenter
            }
            kind: "primary"
            glyph: "menu"
            text: dialog.buttonText
            focusPolicy: Qt.NoFocus
            onClicked: dialog.accepted()
            ToolTip.visible: hovered
            ToolTip.delay: 800
            ToolTip.text: qsTr("Ctrl+Enter")
        }
    }

    Item {
        id: contentItem
        anchors {
            top: toolBar.bottom
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
    }
}
