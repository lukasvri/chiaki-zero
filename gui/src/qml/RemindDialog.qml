import QtQuick

import org.streetpea.chiaking

// Kept for compatibility (the first-run question chain is now OnboardingView): Yes runs the
// callback, No stops asking (remotePlayAsk / addSteamShortcutAsk = false), "Remind me later"
// (or Esc / Circle) just closes.
ConfirmDialog {
    id: dialog
    property var remotePlay

    acceptText: qsTr("Yes")
    rejectText: qsTr("No")
    cancelText: qsTr("Remind me later")
    rejectCallback: function() {
        if (dialog.remotePlay)
            Chiaki.settings.remotePlayAsk = false;
        else
            Chiaki.settings.addSteamShortcutAsk = false;
    }
    cancelCallback: function() {}
}
