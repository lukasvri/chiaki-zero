// The screen while a console is being connected, and what it offers when that fails (ui/ConnectOverlay.qml):
//   qmltestrunner -platform offscreen -import test/qml/mock -input test/qml
import QtQuick
import QtTest

import org.streetpea.chiaking
import "../../gui/src/qml/ui"

Item {
    id: root
    width: 1280
    height: 720

    ConnectOverlay {
        id: overlay
        anchors.fill: parent
        flow: "psn"
    }

    TestCase {
        id: testCase
        name: "ConnectOverlay"
        when: windowShown
        readonly property string focused: root.Window.activeFocusItem && root.Window.activeFocusItem.text || ""

        function init() {
            Chiaki.connects = [];
            Chiaki.tailscaleHostId = "";
            Chiaki.connectProgress = { phase: "psnLinking", hostName: "PS5" };
            tryCompare(testCase, "focused", "Cancel");
        }
        function cleanupTestCase() {
            Chiaki.tailscaleHostId = "";
            Chiaki.connectProgress = {};
        }
        function fail(canRetry) {
            Chiaki.connectProgress = { phase: "failed", hostName: "PS5", error: "PSN failed", canRetry: canRetry };
        }

        function test_failed_without_tailscale() {
            Chiaki.tailscaleHostId = "mac:1";
            verify(!findText(overlay, "Play over Tailscale"), "not while it still connects");
            Chiaki.tailscaleHostId = "";
            fail(true);
            tryCompare(testCase, "focused", "Try again");
            verify(!findText(overlay, "Play over Tailscale"));
            keyClick(Qt.Key_Right);
            compare(focused, "Back");
            keyClick(Qt.Key_Left);
            keyClick(Qt.Key_Return);
            compare(Chiaki.connects, ["retry"]);
        }
        function test_failed_with_tailscale() {
            fail(true);
            tryCompare(testCase, "focused", "Try again");
            Chiaki.tailscaleHostId = "mac:1"; // the search finds the console a moment later
            compare(focused, "Try again");
            keyClick(Qt.Key_Right);
            compare(focused, "Play over Tailscale");
            keyClick(Qt.Key_Right);
            compare(focused, "Back");
            keyClick(Qt.Key_Left);
            compare(focused, "Play over Tailscale");
            keyClick(Qt.Key_Return);
            compare(Chiaki.connects, ["mac:1 tailscale"]);
            Chiaki.tailscaleHostId = "";
            tryCompare(testCase, "focused", "Try again");
        }
        function test_only_tailscale() { // signed out: trying again is of no use
            Chiaki.tailscaleHostId = "mac:1";
            fail(false);
            tryCompare(testCase, "focused", "Play over Tailscale");
            keyClick(Qt.Key_Left);
            compare(focused, "Play over Tailscale");
        }

        function findText(item, text) {
            if (!item.visible)
                return false;
            if (item.text === text)
                return true;
            for (const child of item.children)
                if (findText(child, text))
                    return true;
            return false;
        }
    }
}
