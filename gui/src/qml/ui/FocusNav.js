.pragma library

// Shared keyboard / controller handling of the gamepad-aware controls (controls/*, AppSwitch,
// SegmentedControl). One copy, so the controls cannot drift apart again.
//
// Contract of the controls (unchanged):
//   firstInFocusChain - Up does not move the focus (the key is not accepted, a parent may use it)
//   lastInFocusChain  - Down does not move the focus (same)
//   sendOutput        - Up / Down move the focus but stay unaccepted, so a parent also sees them
//                       (a missing property counts as false)

// Move the focus to the next (forward) or previous item of the focus chain.
function moveFocus(control, forward) {
    const item = control.nextItemInFocusChain(forward);
    if (item)
        item.forceActiveFocus(Qt.TabFocusReason);
}

// Up / Down along the focus chain. Returns true when the key was an Up or Down key (handled or not).
function handleUpDown(control, event) {
    const sendOutput = control.sendOutput === true;
    switch (event.key) {
    case Qt.Key_Up:
        if (!control.firstInFocusChain) {
            moveFocus(control, false);
            if (!sendOutput)
                event.accepted = true;
        }
        return true;
    case Qt.Key_Down:
        if (!control.lastInFocusChain) {
            moveFocus(control, true);
            if (!sendOutput)
                event.accepted = true;
        }
        return true;
    }
    return false;
}

// Return or keypad Enter (controller Cross arrives as Return).
function isActivate(event) {
    return event.key === Qt.Key_Return || event.key === Qt.Key_Enter;
}

// Ctrl+Enter is the dialogs' accept shortcut: controls must let it through.
function isDialogAccept(event) {
    return isActivate(event) && (event.modifiers & Qt.ControlModifier) !== 0;
}
