import QtQuick
import QtQuick.Templates as T

import "../ui"
import "../ui/FocusNav.js" as FocusNav

// Text field that works with mouse, keyboard and controller.
// - Editable as soon as it has focus (keyboard, mouse or controller); typing just works.
// - Up/Down move the focus along the focus chain (controller d-pad), like the other controls.
// - Physical Enter emits accepted() and is passed on, so a dialog can treat it as "OK".
//   Controller Cross (a synthesized Return) opens the on-screen keyboard instead.
// - Esc first stops editing (readOnly), the next Esc goes back. Typing or clicking edits again.
// `readOnly` is still the "not editing" state that some dialogs inspect.
// Look: filled field with an outline; 2 px accent outline while focused, danger outline with `error`.
// Built on the Templates type (not the Material one) so the placeholder does not float into the border.
T.TextField {
    id: field
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false
    // Draw the outline in the danger colour (invalid input).
    property bool error: false

    implicitWidth: implicitBackgroundWidth + leftInset + rightInset
                   || Math.max(contentWidth, placeholder.implicitWidth) + leftPadding + rightPadding
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             contentHeight + topPadding + bottomPadding,
                             placeholder.implicitHeight + topPadding + bottomPadding,
                             Theme.controlHeight + topInset + bottomInset)
    leftPadding: Theme.space3
    rightPadding: Theme.space3
    topPadding: Theme.space2
    bottomPadding: Theme.space2
    font.pixelSize: Theme.fontBody
    color: enabled ? Theme.text : Theme.textDisabled
    selectionColor: Theme.accent
    selectedTextColor: Theme.textOnAccent
    placeholderTextColor: Theme.textMuted
    verticalAlignment: TextInput.AlignVCenter
    selectByMouse: true
    hoverEnabled: true

    Text {
        id: placeholder
        x: field.leftPadding
        y: field.topPadding
        width: field.width - (field.leftPadding + field.rightPadding)
        height: field.height - (field.topPadding + field.bottomPadding)
        text: field.placeholderText
        font: field.font
        color: field.placeholderTextColor
        verticalAlignment: field.verticalAlignment
        horizontalAlignment: field.horizontalAlignment
        elide: Text.ElideRight
        renderType: field.renderType
        visible: !field.length && !field.preeditText
                 && (!field.activeFocus || field.horizontalAlignment !== Qt.AlignHCenter)
    }

    background: Rectangle {
        implicitWidth: Math.round(200 * Theme.s)
        implicitHeight: Theme.controlHeight
        radius: Theme.radiusS
        color: field.enabled && field.hovered && !field.activeFocus ? Theme.fillHover : Theme.fill
        border.width: field.activeFocus ? 2 : 1
        border.color: field.error ? Theme.danger
                    : (field.activeFocus ? Theme.accent : (field.enabled ? Theme.outline : Theme.stroke))
        opacity: field.enabled ? 1.0 : 0.6
    }

    function startEditing() {
        if (readOnly)
            readOnly = false;
    }

    onActiveFocusChanged: {
        if (activeFocus)
            startEditing();
    }
    onPressed: startEditing()

    Keys.onPressed: (event) => {
        if (FocusNav.handleUpDown(field, event))
            return;
        switch (event.key) {
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (event.modifiers & Qt.ControlModifier)
                break; // Ctrl+Enter: dialog accept
            if (readOnly) {
                readOnly = false;
                Qt.inputMethod.show();
                event.accepted = true;
            } else if (event.nativeScanCode === 0 && !event.isAutoRepeat) {
                // Controller Cross: bring up the on-screen keyboard, never "submit" the dialog.
                Qt.inputMethod.show();
                event.accepted = true;
            }
            // Physical Enter: not accepted here -> TextField emits accepted() and passes it on.
            break;
        case Qt.Key_Escape:
            if (!readOnly) {
                readOnly = true;
                Qt.inputMethod.hide();
                editingFinished();
                event.accepted = true;
            }
            break;
        default:
            // Typing into a field that was left with Esc starts editing again.
            if (readOnly && event.text.length > 0 && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))
                    && event.text.charCodeAt(0) >= 32) {
                readOnly = false;
                insert(cursorPosition, event.text);
                event.accepted = true;
            }
            break;
        }
    }
}
