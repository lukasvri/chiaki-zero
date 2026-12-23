// What StreamView.qml shows when the connection to the console drops, and where the input goes:
//   qmltestrunner -platform offscreen -import test/qml/mock -input test/qml
// The page is the real one; mock/ stands in for the C++ side. Missing icons and settings only give warnings.
import QtQuick
import QtQuick.Controls.Material
import QtTest

import org.streetpea.chiaking
import "../../gui/src/qml"

Item {
    id: root // Main.qml has this id and overlayHost
    width: 1280
    height: 720
    property int homes: 0
    function showMainView() { homes++; }
    Item {
        id: overlayHost
        anchors.fill: parent
        z: 1
        property bool anyOpen: false
        function closeTop() { anyOpen = false; }
    }

    Component {
        id: sessionComponent
        QtObject {
            property bool connected: true
            property bool reconnecting: false
            property int secondsWithoutData: 0
            property real averagePacketLoss: 0
            property bool cantDisplay: false
            property bool mouseCaptured: false
            property bool clickToCapture: false
            property bool mouseAimAvailable: false
            property bool muted: true
            property int kbmLayer: 0
        }
    }
    Component {
        id: viewComponent
        StreamView {}
    }
    StackView {
        id: stack
        anchors.fill: parent
    }

    TestCase {
        id: testCase
        name: "StreamView"
        when: windowShown
        property var session
        property var view
        // Text of the item that has the keyboard and the controller
        readonly property string focused: root.Window.activeFocusItem && root.Window.activeFocusItem.text || ""

        function init() {
            Chiaki.stops = [];
            Chiaki.pins = [];
            Chiaki.grabs = 0;
            Chiaki.homes = 0;
            Chiaki.reconnecting = false;
            Chiaki.connectProgress = {};
            root.homes = 0;
            Chiaki.window.runtimeRendererBackend = 0;
            session = sessionComponent.createObject(root);
            Chiaki.session = session;
            stack.push(viewComponent, {}, StackView.Immediate);
            view = stack.currentItem;
            compare(view.streaming, true);
        }
        function cleanup() {
            overlayHost.anyOpen = false;
            Chiaki.session = null;
            stack.clear(StackView.Immediate);
            session.destroy();
        }
        function shows(text, item) {
            item = item || view;
            if (!item.visible || item.opacity === 0)
                return false;
            if (item.text !== undefined && String(item.text).includes(text))
                return true;
            for (const child of item.children)
                if (shows(text, child))
                    return true;
            return false;
        }

        function test_short_outage_shows_nothing() {
            session.secondsWithoutData = 2;
            wait(300);
            verify(!shows("console"));
        }

        // wifiDroppedNotif is 0 (off) in the mock
        function test_notice_after_3_seconds() {
            session.secondsWithoutData = 3;
            tryVerify(() => shows("No data from the console"));
            verify(shows("Menu: F1 / Ctrl+O"));
            tryVerify(() => shows("Disconnect"));
            verify(Chiaki.window.mouseRegion.width > 0, "the buttons at the top take the mouse");
            compare(Chiaki.grabs, 0); // the game keeps the input
            session.secondsWithoutData = 0;
            tryVerify(() => !shows("No data from the console"));
        }

        function test_leave_from_notice() {
            session.secondsWithoutData = 3;
            Chiaki.sessionStopDialogRequested(); // Disconnect and closing the window
            compare(Chiaki.stops, [false]);      // no question about rest mode: the console would not hear it
        }

        function test_overlay_after_8_seconds() {
            session.secondsWithoutData = 8;
            tryVerify(() => shows("Connection lost"));
            verify(!shows("No data from the console"));
            compare(Chiaki.grabs, 1);
            compare(Chiaki.window.overlayActive, true);
            tryCompare(testCase, "focused", "Disconnect");
            Chiaki.window.menuRequested();
            compare(view.menuOpen, false);

            session.secondsWithoutData = 0;
            compare(Chiaki.grabs, 0);
            compare(Chiaki.window.overlayActive, false);
            tryVerify(() => !shows("Connection lost"));
            compare(Chiaki.stops, []);
        }

        function test_leave_from_overlay_data() {
            return [{ tag: "confirm", key: Qt.Key_Return }, { tag: "back", key: Qt.Key_Escape }];
        }
        function test_leave_from_overlay(data) {
            session.secondsWithoutData = 8;
            tryCompare(testCase, "focused", "Disconnect");
            keyClick(data.key); // meant for the game, the overlay has just appeared
            compare(Chiaki.stops, []);
            wait(1100);
            keyClick(data.key);
            compare(Chiaki.stops, [false]);
        }

        // The button must work each time, not only for the first loss of a stream
        function test_leave_from_second_overlay() {
            // As in a stream: no control has the focus
            for (let i = 0; i < 5 && root.Window.activeFocusItem; ++i)
                root.Window.activeFocusItem.focus = false;
            for (let i = 0; i < 2; ++i) {
                session.secondsWithoutData = 8;
                tryCompare(testCase, "focused", "Disconnect");
                session.secondsWithoutData = 0;
                tryVerify(() => !shows("Connection lost"));
            }
            session.secondsWithoutData = 8;
            tryCompare(testCase, "focused", "Disconnect");
            wait(1100);
            compare(root.Window.activeFocusItem.visualFocus, true);
            keyClick(Qt.Key_Return);
            compare(Chiaki.stops, [false]);
        }

        function test_overlay_replaces_menu() {
            Chiaki.window.menuRequested();
            compare(Chiaki.grabs, 1);
            session.secondsWithoutData = 8;
            compare(Chiaki.grabs, 1);
            tryCompare(view, "menuOpen", false);
            tryCompare(testCase, "focused", "Disconnect");
            session.secondsWithoutData = 0;
            compare(Chiaki.grabs, 0);
        }

        function test_overlay_waits_for_dialog() {
            view.askDisconnect();
            tryCompare(Chiaki, "grabs", 1);
            session.secondsWithoutData = 8;
            compare(Chiaki.grabs, 1);
            verify(!shows("Connection lost"));
            keyClick(Qt.Key_Escape);
            tryVerify(() => shows("Connection lost"));
            compare(Chiaki.grabs, 1);
            tryCompare(testCase, "focused", "Disconnect");
        }

        function loseConnection() { // as StreamSession does it
            session.reconnecting = true;
            session.connected = false;
            session.secondsWithoutData = 0;
        }
        function test_overlay_while_reconnecting() {
            session.secondsWithoutData = 8;
            tryCompare(testCase, "focused", "Disconnect");
            loseConnection();
            compare(Chiaki.grabs, 1); // the input has not gone back to the game in between
            tryVerify(() => shows("Connection lost"));
            verify(shows("Reconnecting"));
            compare(focused, "Cancel");
            Chiaki.window.menuRequested();
            compare(view.menuOpen, false);

            session.connected = true;
            session.reconnecting = false;
            compare(Chiaki.grabs, 0);
            tryVerify(() => !shows("Connection lost"));
            compare(Chiaki.stops, []);
        }
        function test_cancel_reconnecting() {
            loseConnection(); // without the overlay before it
            tryCompare(testCase, "focused", "Cancel");
            wait(1100);
            keyClick(Qt.Key_Return);
            compare(Chiaki.stops, [false]);
        }
        function test_close_window_while_reconnecting() {
            loseConnection();
            Chiaki.sessionStopDialogRequested();
            compare(Chiaki.stops, [false]);
        }

        function test_pin_while_reconnecting_data() {
            return [{ tag: "enter", key: Qt.Key_Return, stops: [] }, { tag: "cancel", key: Qt.Key_Escape, stops: [false] }];
        }
        function test_pin_while_reconnecting(data) {
            loseConnection();
            tryCompare(testCase, "focused", "Cancel");
            Chiaki.sessionPinDialogRequested();
            tryVerify(() => root.Window.activeFocusItem.echoMode !== undefined); // the field for the PIN
            tryVerify(() => !shows("Reconnecting"));
            compare(Chiaki.grabs, 1);
            for (const digit of "1234")
                keyClick(digit);
            compare(focused, "1234");
            keyClick(data.key);
            compare(Chiaki.stops, data.stops);
            compare(Chiaki.pins, data.stops.length ? [] : ["1234"]);
            tryVerify(() => shows("Reconnecting")); // until the console answers
            compare(Chiaki.grabs, 1);
        }

        // Over PSN every attempt is a new session, and there is none in between
        function progress(reconnect, changes) {
            Chiaki.connectProgress = Object.assign({ phase: "psnRefreshingToken", reconnect: reconnect, attempt: 1, maxAttempts: 5,
                                                     offline: false }, changes || {});
        }
        function loseOverPsn() { // as QmlBackend does it
            progress("lost");
            Chiaki.reconnecting = true;
            Chiaki.session = null;
        }
        function test_psn_reconnect() {
            session.secondsWithoutData = 8;
            tryCompare(testCase, "focused", "Disconnect");
            loseOverPsn();
            compare(Chiaki.grabs, 1); // the input has not gone back to the game in between
            tryVerify(() => shows("Connection lost"));
            verify(shows("Attempt 1 of 5"));
            verify(!shows("apply your changes"));
            compare(focused, "Cancel");
            progress("lost", { offline: true });
            verify(shows("Waiting for the internet"));
            progress("lost", { attempt: 2 });
            verify(!shows("Waiting for the internet"));
            verify(shows("Attempt 2 of 5"));

            session.secondsWithoutData = 0; // the new session, not connected yet
            session.connected = false;
            Chiaki.session = session;
            tryVerify(() => shows("Attempt 2 of 5"));
            verify(!shows("Connecting to"));
            compare(Chiaki.grabs, 1);
            compare(focused, "Cancel");

            session.connected = true;
            Chiaki.connectProgress = {};
            Chiaki.reconnecting = false;
            compare(Chiaki.grabs, 0);
            tryVerify(() => !shows("Connection lost"));
            compare(Chiaki.stops, []);
            compare(root.homes, 0);
        }
        function test_psn_reconnect_leave_data() {
            return [{ tag: "cancel", leave: () => { wait(1100); keyClick(Qt.Key_Return); } },
                    { tag: "back", leave: () => { wait(1100); keyClick(Qt.Key_Escape); } },
                    { tag: "close the window", leave: () => Chiaki.sessionStopDialogRequested() }];
        }
        function test_psn_reconnect_leave(data) {
            loseOverPsn();
            tryCompare(testCase, "focused", "Cancel");
            data.leave();
            compare(Chiaki.stops, [false]);
            Chiaki.connectProgress = { phase: "idle" };
            Chiaki.reconnecting = false;
            Chiaki.sessionChanged();
            compare(root.homes, 1);
            compare(Chiaki.grabs, 0);
        }
        function test_psn_reconnect_fails() {
            loseOverPsn();
            tryCompare(testCase, "focused", "Cancel");
            Chiaki.connectProgress = { phase: "failed", error: "Check the network" };
            Chiaki.reconnecting = false;
            Chiaki.sessionChanged();
            tryVerify(() => shows("Could not reconnect"));
            verify(shows("Check the network"));
            tryCompare(testCase, "focused", "Try again");
            compare(root.homes, 0);
        }
        function test_psn_reconnect_asks_for_pin() {
            loseOverPsn();
            session.connected = false;
            Chiaki.session = session;
            Chiaki.sessionPinDialogRequested();
            tryVerify(() => root.Window.activeFocusItem.echoMode !== undefined);
            for (const digit of "1234")
                keyClick(digit);
            keyClick(Qt.Key_Return);
            compare(Chiaki.pins, ["1234"]);
            tryCompare(testCase, "focused", "Cancel");
            compare(Chiaki.grabs, 1);
        }
        function test_apply_over_psn() {
            progress("apply");
            Chiaki.reconnecting = true;
            tryVerify(() => shows("Applying your changes"));
            verify(!shows("Connection lost"));
            Chiaki.session = null;
            tryCompare(testCase, "focused", "Cancel");
            compare(Chiaki.grabs, 1);
        }
        function test_apply_at_home() { // takes a few seconds, without the overlay
            Chiaki.reconnecting = true;
            Chiaki.session = null;
            tryVerify(() => shows("Reconnecting to apply your changes"));
            verify(!shows("Cancel"));
            compare(Chiaki.grabs, 0);
        }

        // Afterwards the keys belong to the game again, also when the menu was used before
        function useMenu() {
            Chiaki.window.menuRequested();
            tryCompare(view, "menuOpen", true);
            view.closeMenu();
            tryCompare(view, "menuOpen", false);
            compare(Chiaki.grabs, 0);
        }
        function pressInGame() {
            wait(1100);
            compare(Chiaki.grabs, 0);
            verify(!["Disconnect", "Cancel", "Go to PS5 home screen"].includes(focused), "still in focus: " + focused);
            keyClick(Qt.Key_Return);
            keyClick(Qt.Key_Escape);
            compare(Chiaki.stops, []);
            compare(Chiaki.homes, 0);
        }
        function test_keys_after_outage() {
            useMenu();
            session.secondsWithoutData = 8;
            tryCompare(testCase, "focused", "Disconnect");
            session.secondsWithoutData = 0;
            tryVerify(() => !shows("Connection lost"));
            pressInGame();
            session.secondsWithoutData = 8; // and once more
            tryCompare(testCase, "focused", "Disconnect");
            session.secondsWithoutData = 0;
            tryVerify(() => !shows("Connection lost"));
            pressInGame();
        }
        function test_keys_after_reconnect() {
            useMenu();
            loseConnection();
            tryCompare(testCase, "focused", "Cancel");
            session.connected = true;
            session.reconnecting = false;
            tryVerify(() => !shows("Connection lost"));
            pressInGame();
        }
        function test_keys_after_blocked_screen() {
            useMenu();
            session.cantDisplay = true;
            tryCompare(testCase, "focused", "Go to PS5 home screen");
            session.cantDisplay = false;
            tryVerify(() => !shows("can't be displayed"));
            pressInGame();
        }

        // The stream ends for good while something is open over it: the error screen gets the input
        function test_error_closes_what_is_open_data() {
            return [{ tag: "pin", open: () => Chiaki.sessionPinDialogRequested() },
                    { tag: "disconnect", open: () => view.askDisconnect() },
                    { tag: "page", open: () => overlayHost.anyOpen = true },
                    { tag: "pin, OpenGL", opengl: true, open: () => Chiaki.sessionPinDialogRequested() },
                    { tag: "disconnect, OpenGL", opengl: true, open: () => view.askDisconnect() }];
        }
        function test_error_closes_what_is_open(data) {
            if (data.opengl)
                useOpenGl();
            data.open();
            tryVerify(() => view.dialogOpen || overlayHost.anyOpen);
            wait(300); // the dialog has the focus now
            Chiaki.sessionError("Connection lost", "Try again");
            Chiaki.session = null;
            tryVerify(() => !view.dialogOpen && !overlayHost.anyOpen);
            tryCompare(testCase, "focused", "Try again");
            wait(500);
            compare(focused, "Try again");
            compare(Chiaki.stops, []);
        }

        // PSN did not work, but the console answers over Tailscale: one more button
        function test_error_offers_tailscale() {
            Chiaki.connects = [];
            Chiaki.sessionError("Connection lost", "Try again");
            Chiaki.session = null;
            tryCompare(testCase, "focused", "Try again");
            verify(!shows("Tailscale"));
            Chiaki.tailscaleHostId = "mac:1"; // found a moment later
            verify(shows("Play over Tailscale"));
            compare(focused, "Try again");
            keyClick(Qt.Key_Right);
            compare(focused, "Play over Tailscale");
            keyClick(Qt.Key_Right);
            compare(focused, "Back");
            keyClick(Qt.Key_Left);
            keyClick(Qt.Key_Return);
            compare(Chiaki.connects, ["mac:1 tailscale"]);
            Chiaki.tailscaleHostId = ""; // gone again
            compare(focused, "Try again");
        }

        // A settings page keeps the input, so the overlay waits, but the player still reads what is going on
        function test_notice_over_page() {
            overlayHost.anyOpen = true;
            session.secondsWithoutData = 3;
            tryVerify(() => shows("No data from the console", overlayHost));
            session.secondsWithoutData = 8;
            wait(300);
            verify(shows("Connection lost", overlayHost));
            verify(!shows("Connection lost"));
            compare(Chiaki.grabs, 0);
            loseConnection();
            wait(300);
            verify(shows("Reconnecting", overlayHost));
            overlayHost.anyOpen = false;
            tryVerify(() => shows("Reconnecting"));
            tryVerify(() => !shows("Reconnecting", overlayHost));
        }

        // The console would not hear the command, so the dialog must not offer it
        function test_no_rest_mode_while_lost() {
            view.askDisconnect();
            tryCompare(testCase, "focused", "Disconnect and put PS5 in rest mode");
            session.secondsWithoutData = 8;
            tryCompare(testCase, "focused", "Disconnect, keep PS5 on");
            loseConnection();
            for (let i = 0; i < 4; ++i) { // around the other two buttons
                keyClick(Qt.Key_Up);
                verify(focused === "Cancel" || focused === "Disconnect, keep PS5 on", focused);
            }
            compare(focused, "Disconnect, keep PS5 on");
            keyClick(Qt.Key_Return);
            tryCompare(Chiaki, "stops", [false]);
        }

        // A shortcut without buttons is off, so the tips must not name it
        function test_tips_name_only_shortcuts_in_use() {
            const tips = (menu, dpad) => {
                Chiaki.settings.streamHint = true;
                Chiaki.settings.menuCombo = menu;
                Chiaki.settings.dpadCombo = dpad;
                Chiaki.controllers = [{}];
                view.hintsShown = false;
                view.showStartHints();
                Chiaki.settings.streamHint = false;
                Chiaki.controllers = [];
            };
            tips("L1+R1+L3+R3", "L1+R1+Up");
            tryVerify(() => shows("Ctrl+O / L1+R1+L3+R3"));
            verify(shows("D-pad touch: L1+R1+Up"));
            tips("", "");
            tryVerify(() => shows("Menu: F1 / Ctrl+O"));
            verify(!shows("Ctrl+O /"));
            verify(!shows("D-pad touch"));
            Chiaki.settings.menuCombo = "L1+R1+L3+R3";
        }

        // OpenGL draws no QML over the video, so there the same texts are in windows of their own
        function openWindows(text) {
            const windows = [];
            for (const object of view.resources)
                if (object.contentItem && object.visible && shows(text, object.contentItem))
                    windows.push(object);
            return windows;
        }
        function useOpenGl() {
            stack.clear(StackView.Immediate);
            wait(0); // the first view is deleted now
            Chiaki.window.runtimeRendererBackend = 1;
            stack.push(viewComponent, {}, StackView.Immediate);
            view = stack.currentItem;
        }
        function test_opengl_windows() {
            useOpenGl();

            session.secondsWithoutData = 3;
            compare(openWindows("No data from the console").length, 1);
            compare(openWindows("Disconnect").length, 1);
            compare(Chiaki.grabs, 0);

            session.secondsWithoutData = 8;
            compare(openWindows("No data from the console").length, 0);
            const windows = openWindows("Connection lost");
            compare(windows.length, 1);
            compare(Chiaki.grabs, 1);
            tryVerify(() => windows[0].activeFocusItem && windows[0].activeFocusItem.text === "Disconnect");
            verify(!shows("Connection lost"));

            loseConnection();
            compare(openWindows("Reconnecting").length, 1);
            compare(Chiaki.grabs, 1);
            compare(windows[0].activeFocusItem.text, "Cancel");

            session.reconnecting = false;
            compare(openWindows("Connection lost").length, 0);
            compare(Chiaki.grabs, 0);
        }
    }
}
