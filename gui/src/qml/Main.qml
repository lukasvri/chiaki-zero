import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "ui"

// App shell: the StackView with the home screen / stream / connect screens, in-stream overlays
// (StreamOverlayHost), notifications and the modal question dialogs. Other screens navigate through
// the root.* functions below.
Item {
    id: root
    property list<Item> restoreFocusItems
    property bool initialAsk: false
    // Which screen is the root of the stack: "main" | "stream" | "psn" | "autoConnect"
    property string rootView: "main"
    readonly property bool sessionActive: !!Chiaki.session && rootView === "stream"
    // Hints follow the input device last used (controller glyphs or keyboard keys). The backend
    // debounces the switch (QmlController / main.cpp input filter).
    readonly property bool usingController: Chiaki.lastInputFromController
    property alias notifications: notificationHost
    property int knownControllerCount: 0

    Material.theme: Material.Dark

    // Glyph image for a controller face button. name: cross | moon | box | pyramid, or the hint
    // actions confirm | back | alt | alt2. Follows the controller type (PlayStation / Steam Deck).
    function controllerButton(name) {
        const actions = { confirm: "cross", back: "moon", alt: "box", alt2: "pyramid" };
        if (actions[name])
            name = actions[name];
        let type = "deck";
        for (let i = 0; i < Chiaki.controllers.length; ++i) {
            if (Chiaki.controllers[i].playStation) {
                type = "ps";
                break;
            }
        }
        return "image://svg/button-%1#%2".arg(type).arg(name);
    }

    function grabInput(item) {
        Chiaki.window.grabInput();
        restoreFocusItems.push(Window.window.activeFocusItem);
        if (item)
            item.forceActiveFocus(Qt.TabFocusReason);
    }

    function releaseInput() {
        Chiaki.window.releaseInput();
        let item = restoreFocusItems.pop();
        if (item && item.visible)
            item.forceActiveFocus(Qt.TabFocusReason);
    }

    // ---- in-stream overlays live in StreamOverlayHost.qml (overlayHost); these forward to it ----
    function openDisplaySettings() {
        overlayHost.openDisplaySettings();
    }
    function openPlaceboSettings() {
        overlayHost.openPlaceboSettings();
    }

    function closeDialog() {
        if (!overlayHost.closeTop())
            stack.pop();
    }

    // ---- root screens ----
    function showMainView() {
        overlayHost.closeAll();
        if (rootView === "main") {
            // the home screen is the root already: just close what is on top of it
            if (stack.depth > 1)
                stack.pop(stack.get(0));
            return;
        }
        // a stream / connect screen is the root (maybe with a page pushed over it): go home for real
        if (stack.depth > 1)
            stack.pop(stack.get(0), StackView.Immediate);
        rootView = "main";
        stack.replace(stack.get(0), mainViewComponent);
    }

    function showStreamView() {
        rootView = "stream";
        stack.replace(stack.get(0), streamViewComponent);
    }

    function showPsnView() {
        rootView = "psn";
        stack.replace(stack.get(0), psnViewComponent, {}, StackView.Immediate);
    }

    function showAutoConnectView() {
        rootView = "autoConnect";
        stack.replace(stack.get(0), autoConnectViewComponent, {}, StackView.Immediate);
    }

    // ---- modal questions ----
    // opts (optional): { acceptText, rejectText, cancelText, cancelCallback, danger }
    // Esc / click outside run cancelCallback, which defaults to rejectCallback.
    function showConfirmDialog(title, text, callback, rejectCallback = null, opts = null) {
        confirmDialog.resetOptions();
        confirmDialog.title = title || "";
        confirmDialog.text = text || "";
        confirmDialog.callback = callback;
        confirmDialog.rejectCallback = rejectCallback;
        if (opts) {
            if (opts.acceptText !== undefined)
                confirmDialog.acceptText = opts.acceptText;
            if (opts.rejectText !== undefined)
                confirmDialog.rejectText = opts.rejectText;
            if (opts.cancelText !== undefined)
                confirmDialog.cancelText = opts.cancelText;
            if (opts.cancelCallback !== undefined)
                confirmDialog.cancelCallback = opts.cancelCallback;
            confirmDialog.danger = !!opts.danger;
        }
        confirmDialog.restoreFocusItem = Window.window.activeFocusItem;
        confirmDialog.open();
    }

    function showInfoDialog(title, text) {
        showConfirmDialog(title, text, null, null, { acceptText: qsTr("OK"), rejectText: "" });
    }

    function showRendererFallbackDialog(reason) {
        showInfoDialog(qsTr("Renderer fallback"),
                       qsTr("The Vulkan renderer is not available, so %1 switched to OpenGL.\n\nReason: %2").arg(Chiaki.caps.appName).arg(reason));
    }

    // Kept for compatibility; the first-run questions are OnboardingView now.
    function showRemindDialog(title, text, remotePlay, callback) {
        remindDialog.title = title;
        remindDialog.text = text;
        remindDialog.remotePlay = remotePlay;
        remindDialog.callback = callback;
        remindDialog.restoreFocusItem = Window.window.activeFocusItem;
        remindDialog.open();
    }

    function dialogOpen() {
        return confirmDialog.visible || remindDialog.visible;
    }

    // ---- routing used by every screen (decision B2 / B6) ----

    // page: "stream" | "picture" | "sound" | "controller" | "keyboardMouse" | "consoles" | "account"
    //       | "advanced" | "about" ("network" opens "stream")
    // opts: { editLocation: "home" | "away" } (which place the Stream page edits)
    function showSettings(page, opts) {
        page = page || "stream";
        const loc = opts && (opts.editLocation === "home" || opts.editLocation === "away") ? opts.editLocation : "";
        const top = stack.currentItem;
        if (top && ("initialPage" in top) && typeof top.openPage === "function") {
            // Settings are already open: just switch the page.
            if (loc)
                top.editLocation = loc;
            top.openPage(page, true);
            return top;
        }
        const props = { initialPage: page };
        if (loc)
            props.editLocation = loc;
        return stack.push(settingsDialogComponent, props);
    }

    // reason: "onboarding" | "expired" | "settings" | "wizard"
    function showSignIn(reason) {
        if (rootView === "psn" || rootView === "autoConnect") {
            // never interrupt a connect: remind afterwards
            notify("warning", qsTr("Sign in to PlayStation"), qsTr("Finish or cancel the connection first."), "signIn");
            return null;
        }
        const item = stack.push(psnTokenDialogComponent, { psnurl: "", expired: reason === "expired" });
        if (item && reason && ("reason" in item))
            item.reason = reason;
        return item;
    }

    // opts: { startStep: "pick" | "register", presetHostId, presetAddress, presetDuid, presetPs5 }
    function showAddConsole(opts) {
        const props = {};
        const keys = ["startStep", "presetHostId", "presetAddress", "presetDuid", "presetPs5", "initialFocus"];
        if (opts) {
            for (const k of keys) {
                if (opts[k] !== undefined && opts[k] !== null)
                    props[k] = opts[k];
            }
        }
        return stack.push(Qt.resolvedUrl("AddConsoleWizard.qml"), props);
    }

    // Login passcode of a console (hostId from Chiaki.hosts, or 'mac:<MAC>' of a linked console).
    function showConsolePin(hostId, hostName) {
        const hosts = Chiaki.hosts || [];
        let index = -1;
        for (let i = 0; i < hosts.length; ++i) {
            if (hosts[i].id === hostId) {
                index = i;
                break;
            }
        }
        const props = { consoleIndex: index, hostId: hostId || "" };
        if (hostName)
            props.hostName = hostName;
        return stack.push(consolePinDialogComponent, props);
    }

    // level: "error" | "warning" | "info" | "success"; action: "" | "signIn" | "retry" | "openSettings:<page>"
    function notify(level, title, text, action) {
        notificationHost.push(level, title, text, action);
    }

    function runNotificationAction(action) {
        if (action === "signIn")
            showSignIn("settings");
        else if (action === "retry")
            Chiaki.retryLastConnect();
        else if (action.startsWith("openSettings:"))
            showSettings(action.substring("openSettings:".length));
        else if (action === "openSettings")
            showSettings("stream");
    }

    // Settings > About > "Show the welcome screen": open the first-start guide now (home screen only).
    function showOnboarding() {
        if (rootView !== "main")
            return false;
        showMainView();
        Qt.callLater(() => stack.push(Qt.resolvedUrl("OnboardingView.qml")));
        return true;
    }

    // First start: one onboarding screen instead of the old question chain.
    function maybeShowOnboarding() {
        if (root.initialAsk)
            return false;
        root.initialAsk = true;
        // CHIAKI_SETTINGS_SELFTEST=1 (CI, other machines): never cover the home screen with the
        // first-start guide, or the selftest could not open Settings. onboardingDone stays untouched.
        if (root.settingsSelfTest)
            return false;
        let linked = 0;
        const hosts = Chiaki.hosts || [];
        for (let i = 0; i < hosts.length; ++i) {
            if (hosts[i].registered)
                linked++;
        }
        if (!Chiaki.settings.onboardingDone && linked === 0) {
            Qt.callLater(() => stack.push(Qt.resolvedUrl("OnboardingView.qml")));
            return true;
        }
        // Not on Windows: the old Steam artwork question, once.
        if (Qt.platform.os !== "windows" && Chiaki.settings.addSteamShortcutAsk
                && typeof Chiaki.createSteamShortcut === "function") {
            showRemindDialog(qsTr("Official Steam artwork + controller layout"),
                             qsTr("Create a non-Steam game for %1, or update an existing one, with the official artwork and controller layout?").arg(Chiaki.caps.appName),
                             false, () => root.showSteamShortcutDialog(true));
        }
        return false;
    }

    // ---- legacy routes (kept so older screens keep working) ----
    function showManualHostDialog() {
        return showAddConsole({ startStep: "pick" });
    }
    function showRegistDialog(host, ps5) {
        return showAddConsole({ startStep: "register", presetAddress: host, presetPs5: ps5 });
    }
    function showSettingsDialog() {
        return showSettings("stream");
    }
    function showAdvancedSettingsDialog() {
        return showSettings("advanced");
    }
    function showDisplaySettingsDialog() {
        stack.push(displaySettingsDialogComponent);
    }
    function showPlaceboSettingsDialog() {
        stack.push(placeboSettingsDialogComponent);
    }
    function showPlaceboColorMappingDialog() {
        if (!overlayHost.openColorMapping())
            stack.push(placeboColorMappingDialogComponent);
    }
    function showProfileDialog() {
        stack.push(profileDialogComponent);
    }
    function showConsolePinDialog(consoleIndex) {
        stack.push(consolePinDialogComponent, { consoleIndex: consoleIndex });
    }
    function showSteamShortcutDialog(fromReminder) {
        stack.push(steamShortcutDialogComponent, { fromReminder: fromReminder });
    }
    function showPSNTokenDialog(psnurl, expired) {
        return showSignIn(expired === true ? "expired" : "settings");
    }
    function showControllerMappingDialog() {
        stack.push(controllerMappingDialogComponent);
    }

    Component.onCompleted: {
        knownControllerCount = Chiaki.controllers.length;
        if (knownControllerCount > 0)
            Chiaki.noteInputSource(true);
        if (Chiaki.session) {
            rootView = "stream";
            stack.replace(stack.get(0), streamViewComponent, {}, StackView.Immediate);
        } else if (Chiaki.autoConnect) {
            rootView = "autoConnect";
            stack.replace(stack.get(0), autoConnectViewComponent, {}, StackView.Immediate);
        }
        // CHIAKI_SETTINGS_SELFTEST=1: open Settings once; SettingsDialog runs the check and closes.
        if (settingsSelfTest) {
            if (rootView === "main")
                settingsSelfTestTimer.start();
            else
                console.warn("Settings selftest: FAIL (skipped: a stream or connect screen is shown)");
        }
    }

    // Read once at start; the selftest only runs at start.
    readonly property bool settingsSelfTest: Chiaki.settings.experimentOverride("CHIAKI_SETTINGS_SELFTEST") === "1"

    // Opens Settings once the home screen is the only page. Something may still sit on top of it
    // right after start (a page pushed by the backend): retry for a while, then report a failure.
    Timer {
        id: settingsSelfTestTimer
        property int tries: 0
        interval: 1500
        onTriggered: {
            if (root.rootView === "main" && stack.depth === 1) {
                root.showSettings("stream");
                return;
            }
            if (++tries < 8) {
                restart();
                return;
            }
            console.warn("Settings selftest: FAIL (skipped: home screen not shown, rootView %1, depth %2)"
                         .arg(root.rootView).arg(stack.depth));
        }
    }

    Pane {
        anchors.fill: parent
        visible: !Chiaki.window.hasVideo && !Chiaki.window.keepVideo
        background: Rectangle { color: Theme.bg }
    }

    StackView {
        id: stack
        anchors.fill: parent
        hoverEnabled: false
        initialItem: mainViewComponent
        // One font family on every OS (Theme picks the first modern UI family installed here).
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody

        replaceEnter: Transition {
            PropertyAnimation {
                property: "opacity"
                from: 0.01
                to: 1.0
                duration: 200
            }
        }

        replaceExit: Transition {
            PropertyAnimation {
                property: "opacity"
                from: 1.0
                to: 0.0
                duration: 200
            }
        }
    }

    StreamOverlayHost {
        id: overlayHost
        anchors.fill: parent
        displayComponent: displaySettingsDialogComponent
        placeboComponent: placeboSettingsDialogComponent
        colorMappingComponent: placeboColorMappingDialogComponent
        onGrabInputRequested: (item) => root.grabInput(item)
        onReleaseInputRequested: root.releaseInput()
    }

    NotificationHost {
        id: notificationHost
        anchors.fill: parent
        compact: root.rootView !== "main"
        interactive: !root.sessionActive
        actionKeyActive: root.rootView === "main" && stack.depth === 1
        onActionRequested: (action) => root.runNotificationAction(action)
    }

    ConfirmDialog {
        id: confirmDialog
    }

    RemindDialog {
        id: remindDialog
    }

    Connections {
        target: Chiaki

        function onSessionChanged() {
            if (!Chiaki.session)
                return;
            // Reconnect to apply settings (decision A12/E7), or Try again from the stream's error screen:
            // keep the stream view that is already shown; it resets itself for the new session.
            if (root.rootView === "stream")
                return;
            root.showStreamView();
        }

        function onShowPsnView() {
            root.showPsnView();
        }

        function onWakeupStartInitiated() {
            root.showAutoConnectView();
        }

        function onControllersChanged() {
            // a controller was connected: switch the hints to it
            if (Chiaki.controllers.length > root.knownControllerCount)
                Chiaki.noteInputSource(true);
            root.knownControllerCount = Chiaki.controllers.length;
        }

        // Automatic chose Away (PSN) but the round trip looks like a home network (once a day).
        function onLocationHint(text) {
            root.notify("info", qsTr("Home or Away?"), text, "openSettings:stream");
        }

        function onPsnCredsExpired() {
            // The backend keeps the account id, clears the tokens and posts a "Sign in again"
            // notice (Chiaki.notice -> NotificationHost). Never clear keys or open a page mid-connect here.
            console.log("PSN sign-in expired");
        }

        // Legacy path (connectToHost on a console that is not linked): open the Add PS5 wizard at the
        // link step instead of the old yes/no question.
        function onRegistDialogRequested(host, ps5, duid) {
            if (root.rootView !== "main")
                return;
            root.showAddConsole({ startStep: "register", presetAddress: host, presetPs5: ps5, presetDuid: duid });
        }
    }

    Component {
        id: mainViewComponent
        MainView { }
    }

    Component {
        id: streamViewComponent
        StreamView { }
    }

    Component {
        id: autoConnectViewComponent
        AutoConnectView { }
    }

    Component {
        id: psnViewComponent
        PsnView {}
    }

    Component {
        id: settingsDialogComponent
        SettingsDialog { }
    }

    Component {
        id: displaySettingsDialogComponent
        DisplaySettingsDialog { }
    }

    Component {
        id: placeboSettingsDialogComponent
        PlaceboSettingsDialog { }
    }

    Component {
        id: placeboColorMappingDialogComponent
        PlaceboColorMappingDialog { }
    }

    Component {
        id: profileDialogComponent
        ProfileDialog { }
    }

    Component {
        id: consolePinDialogComponent
        ConsolePinDialog { }
    }

    Component {
        id: steamShortcutDialogComponent
        SteamShortcutDialog { }
    }

    Component {
        id: psnTokenDialogComponent
        PSNTokenDialog { }
    }

    Component {
        id: controllerMappingDialogComponent
        ControllerMappingDialog { }
    }
}
