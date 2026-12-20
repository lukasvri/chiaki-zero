import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "ui"

// Waking a console / waiting for the auto-connect console (root of the StackView).
// The screen itself is ui/ConnectOverlay; this wrapper takes the keyboard and mouse from the
// (not yet streaming) session so Esc and the buttons work, and goes home when the overlay is done.
Item {
    id: view
    property bool inputGrabbed: false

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
        flow: "lan"
        onLeave: {
            view.ungrab();
            root.showMainView();
        }
    }
}
