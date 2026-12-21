// What StreamView.qml shows when the connection to the console drops, and where the input goes:
//   qmltestrunner -platform offscreen -import test/qml/mock -input test/qml/tst_streamview.qml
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
    function showMainView() {}
    Item {
        id: overlayHost
        property bool anyOpen: false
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

        // OpenGL draws no QML over the video, so there the same texts are in windows of their own
        function openWindows(text) {
            const windows = [];
            for (const object of view.resources)
                if (object.contentItem && object.visible && shows(text, object.contentItem))
                    windows.push(object);
            return windows;
        }
        function test_opengl_windows() {
            stack.clear(StackView.Immediate);
            wait(0); // the first view is deleted now
            Chiaki.window.runtimeRendererBackend = 1;
            stack.push(viewComponent, {}, StackView.Immediate);
            view = stack.currentItem;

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
