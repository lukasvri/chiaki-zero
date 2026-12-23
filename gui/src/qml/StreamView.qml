import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Window

import org.streetpea.chiaking

import "controls" as C
import "ui"
import "stream"
import "stream/ConnectionState.js" as ConnectionState

// The stream screen: loading / error / "can't display" states, the in-stream side panel (F1,
// Ctrl+O, the controller chord, the top hover bar), the QML stats overlay (F2), start-of-stream
// hints, the network warning chip, the lost connection notices, PS5 text entry and the disconnect /
// console PIN dialogs.
Item {
    id: view

    readonly property var hostWindow: view.Window.window
    property bool sessionError: false
    property bool sessionLoading: true
    property list<Item> restoreFocusItems
    // OpenGL draws no QML over the video: menu and dialogs are separate windows there.
    readonly property bool useSeparateMenuWindow: Chiaki.window.runtimeRendererBackend === 1
    property int separateDialogX: 0
    property int separateDialogY: 0
    property bool sessionStopDialogActive: false
    property bool sessionPinDialogActive: false
    readonly property bool menuOpen: menuController.open || menuController.closing
    readonly property bool dialogOpen: sessionStopDialog.opened || separateSessionStopWindow.visible
                                       || sessionPinDialog.opened || separateSessionPinWindow.visible
    readonly property bool streaming: Chiaki.session !== null && !sessionLoading && !sessionError
    // reconnectSession(): the stream view stays while the old session ends and the new one starts
    readonly property bool reconnecting: Chiaki.reconnecting
    // Over PSN a new session takes the place of the lost one, or of the one with the old settings, and there is
    // none in between: "lost" or "apply" until the stream is back
    readonly property string psnReconnect: reconnecting && Chiaki.connectProgress.reconnect || ""
    readonly property string connectionStage: psnReconnect ? "reconnecting" : Chiaki.session && !sessionError
                                              ? ConnectionState.stage(Chiaki.session.secondsWithoutData,
                                                                      Chiaki.session.reconnecting) : ""
    // The dialogs and the settings pages over the stream need the input more than the overlay does
    readonly property bool connectionOverlayWanted: (connectionStage === "lost" || connectionStage === "reconnecting")
                                                    && !sessionStopDialogActive
                                                    && !sessionPinDialogActive && !separateSessionStopWindow.visible
                                                    && !separateSessionPinWindow.visible && !overlayHost.anyOpen
    property bool connectionOverlayGrabbed: false
    onConnectionOverlayWantedChanged: updateConnectionOverlay()
    property bool hintsShown: false
    // The side panel exists once per stream view (inline on Vulkan, a separate window on OpenGL) and is
    // created after the loading transition (or by the first menu request), never while it is unused.
    property bool panelWanted: false
    readonly property var inlinePanel: !useSeparateMenuWindow && inlinePanelLoader.item ? inlinePanelLoader.item : null
    readonly property var separateMenuWindow: useSeparateMenuWindow && menuWindowLoader.item ? menuWindowLoader.item : null
    // Shortcut labels: Ctrl on Windows / Linux, Cmd on macOS (Qt::ControlModifier is Command there).
    readonly property string mod: Chiaki.caps.modifierLabel

    // ---- statistics ----
    // QML overlay in the scene (Vulkan). The old always-on-top QWidget overlay stays for OpenGL and as
    // a fallback: CHIAKI_EXP_STATS_WIDGET=1 in chiaki_exp.txt (or the environment).
    // (reading the revision re-evaluates the binding when chiaki_exp.txt changes)
    readonly property bool statsWidgetForced: Chiaki.settings.experimentOverridesRevision >= 0
                                              && Chiaki.settings.experimentOverride("CHIAKI_EXP_STATS_WIDGET") === "1"
    readonly property bool useStatsWidget: useSeparateMenuWindow || statsWidgetForced
    readonly property int statsLevel: Chiaki.settings.statsLevel
    readonly property bool statsAllowed: streaming && statsLevel > 0
    readonly property bool streamStatsVisible: statsAllowed && useStatsWidget && !menuOpen

    // ---- network history for the panel sparklines (1 sample per second, 60 s) ----
    QtObject {
        id: netHistory
        property var mbps: []
        property var rtt: []
        property var loss: []
        function push(list, v) {
            const out = list.slice(-59);
            out.push(isFinite(v) ? v : 0);
            return out;
        }
        function sample() {
            const s = Chiaki.session;
            if (!s)
                return;
            mbps = push(mbps, s.measuredBitrate);
            rtt = push(rtt, s.rttMs);
            loss = push(loss, isFinite(s.averagePacketLoss) ? s.averagePacketLoss * 100 : 0);
        }
        function clear() {
            mbps = [];
            rtt = [];
            loss = [];
        }
    }

    function grabInput(item) {
        Chiaki.window.grabInput();
        restoreFocusItems.push(hostWindow ? hostWindow.activeFocusItem : null);
        if (item)
            item.forceActiveFocus(Qt.TabFocusReason);
    }

    function releaseInput() {
        Chiaki.window.releaseInput();
        let item = restoreFocusItems.pop();
        if (item && item.visible && item.enabled)
            item.forceActiveFocus(Qt.TabFocusReason);
    }

    function updateSeparateDialogGeometry(width, height) {
        if (!useSeparateMenuWindow || !hostWindow)
            return;
        separateDialogX = Math.round(hostWindow.x + (hostWindow.width - width) / 2);
        separateDialogY = Math.round(hostWindow.y + (hostWindow.height - height) / 2);
    }

    function updateOverlayInteractionActive() {
        Chiaki.window.setOverlayInteractionActive(
            menuController.open ||
            menuController.closing ||
            sessionStopDialogActive ||
            separateSessionStopWindow.visible ||
            sessionPinDialogActive ||
            separateSessionPinWindow.visible ||
            connectionOverlayGrabbed
        );
    }

    // Focus the first panel row (inline). The OpenGL window focuses itself when it becomes visible.
    function focusPanelInitial() {
        if (!useSeparateMenuWindow && inlinePanel)
            inlinePanel.focusInitial();
    }

    // ---- actions used by the side panel (stream/StreamPanel.qml) and the top bar ----
    function closeMenu() {
        menuController.close();
    }
    function openMenu() {
        if (!menuController.open)
            menuController.toggle();
    }
    function openKeyBindings() {
        menuController.close();
        overlayHost.openPanel(Qt.resolvedUrl("settings/KeyboardMousePage.qml"), { title: qsTr("Keyboard & mouse") });
    }
    function captureMouseAfterClose() {
        menuController.close();
        // the panel released the input block synchronously; capture on the next turn of the event loop
        Qt.callLater(() => {
            if (Chiaki.session)
                Chiaki.session.setMouseCaptured(true);
        });
    }
    function reconnectToApply() {
        menuController.close();
        Chiaki.reconnectSession();
    }
    function disconnect(sleep) {
        menuController.close();
        Chiaki.stopSession(sleep);
    }
    function goHome() {
        menuController.close();
        Chiaki.sessionGoHome();
    }
    function cycleStats() {
        const next = (Chiaki.settings.statsLevel + 1) % 3;
        Chiaki.settings.statsLevel = next;
        toast.show([qsTr("Statistics off"), qsTr("Statistics: compact"), qsTr("Statistics: detailed")][next], 1500,
                   "qrc:/icons/stats.svg");
    }
    // Nothing reaches the console, so there is no point in asking about rest mode
    function leaveLostStream() {
        disconnect(false);
    }
    function updateConnectionOverlay() {
        if (connectionOverlayWanted === connectionOverlayGrabbed)
            return;
        connectionOverlayGrabbed = connectionOverlayWanted;
        if (connectionOverlayWanted) {
            menuController.close();
            grabInput(null);
            // Once the button is on screen; an item that is not visible cannot take the focus
            Qt.callLater(() => {
                if (connectionOverlayGrabbed)
                    (useSeparateMenuWindow ? connectionContentWindow : connectionContentOverlay).show();
            });
        } else {
            (useSeparateMenuWindow ? connectionContentWindow : connectionContentOverlay).hide();
            releaseInput();
        }
        updateOverlayInteractionActive();
        Chiaki.window.requestOverlayUpdate();
    }
    function askDisconnect() {
        if (dialogOpen)
            return;
        if (connectionStage) {
            leaveLostStream();
            return;
        }
        menuController.close();
        if (useSeparateMenuWindow)
            separateSessionStopWindow.visible = true;
        else
            sessionStopDialog.open();
        Chiaki.window.requestOverlayUpdate();
    }
    function backToHome() {
        root.showMainView();
    }
    function tryAgain() {
        root.showMainView();
        Chiaki.retryLastConnect();
    }
    function playOverTailscale() {
        const id = Chiaki.tailscaleHostId;
        root.showMainView();
        Chiaki.connectToHostVia(id, "tailscale");
    }
    function menuKeys() {
        const keys = ["F1", view.mod + "+O"];
        const combo = Chiaki.settings.stringForStreamMenuShortcut();
        if (Chiaki.controllers.length && combo)
            keys.push(combo);
        return keys.join(" / ");
    }
    function showStartHints() {
        if (hintsShown || !Chiaki.session)
            return;
        hintsShown = true;
        if (!Chiaki.settings.takeStreamHint())
            return;
        let text = qsTr("Menu: %1").arg(menuKeys());
        // The left Ctrl + left Alt release combo only works where key ids are normalised (caps.kbmPlay).
        if (Chiaki.session.mouseAimAvailable && Chiaki.caps.kbmPlay)
            text += "  ·  " + qsTr("Mouse: click to aim, left Ctrl + left Alt releases");
        const dpadCombo = Chiaki.settings.stringForDpadShortcut();
        if (dpadCombo)
            text += "<br>" + qsTr("D-pad touch: %1").arg(dpadCombo);
        toast.show(text, 5000, "qrc:/icons/info.svg");
    }

    StackView.onActivating: {
        Chiaki.window.keepVideo = true;
        sessionError = false;
        errorTitleLabel.text = "";
        errorTextLabel.text = "";
        sessionLoading = !Chiaki.window.loadingTransitionComplete;
    }
    StackView.onDeactivated: Chiaki.window.keepVideo = false

    Component.onCompleted: {
        updateOverlayInteractionActive();
        Chiaki.window.setStatsOverlayActive(streamStatsVisible);
        // Build the one stream panel now, while the connect / loading screen is up: Loaders are
        // synchronous in this window (no incubation controller), so creating it mid-game would hitch.
        panelWanted = true;
        if (Chiaki.window.loadingTransitionComplete)
            showStartHints();
    }
    Component.onDestruction: {
        if (Chiaki.window)
            Chiaki.window.setStatsOverlayActive(false);
    }
    onStreamStatsVisibleChanged: {
        if (Chiaki.window)
            Chiaki.window.setStatsOverlayActive(streamStatsVisible);
    }

    QtObject {
        id: menuController
        property bool closing: false
        property bool open: false

        property real lastToggleTime: 0
        function toggle() {
            var now = Date.now();
            if (now - lastToggleTime < 200)
                return;
            lastToggleTime = now;
            if (open)
                close();
            else {
                if (!Chiaki.session || view.sessionError)
                    return;
                // Reopened during the slide-out: the close animation now ends with the panel open,
                // so finishClosing() would never run and `closing` would stay true for good.
                closing = false;
                view.grabInput(null);
                open = true;
                // The panel is created once, shortly after the stream started; a very early F1
                // creates it now and the Loader focuses it when it is ready.
                view.panelWanted = true;
                view.focusPanelInitial();
            }
            view.updateOverlayInteractionActive();
        }

        function close() {
            if (!open)
                return;
            closing = true;
            open = false;
            view.releaseInput();
            view.updateOverlayInteractionActive();
            // Closed before the panel was created: no slide-out runs that could end the closing state.
            if (!(view.useSeparateMenuWindow ? view.separateMenuWindow : view.inlinePanel))
                finishClosing();
        }

        function finishClosing() {
            if (!closing)
                return;
            closing = false;
            view.updateOverlayInteractionActive();
        }
    }

    // ---------------- loading / error ----------------
    Rectangle {
        id: loadingView
        anchors.fill: parent
        color: "black"
        opacity: sessionError || sessionLoading ? 1.0 : 0.0
        visible: opacity

        Behavior on opacity { NumberAnimation { duration: 250 } }

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * Theme.space8, 760 * Theme.s)
            spacing: Theme.space4

            BusyIndicator {
                id: spinner
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 56 * Theme.s
                Layout.preferredHeight: 56 * Theme.s
                visible: sessionLoading && !sessionError && !view.psnReconnect
                running: visible
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                visible: sessionLoading && !sessionError && !view.psnReconnect
                font.pixelSize: Theme.fontTitle
                color: Theme.textSubtle
                text: {
                    if (view.reconnecting)
                        return qsTr("Reconnecting to apply your changes…");
                    if (Chiaki.session && !Chiaki.session.connected)
                        return qsTr("Connecting to %1…").arg(Chiaki.settings.streamerMode ? qsTr("your PlayStation") : Chiaki.sessionName);
                    return qsTr("Starting the stream…");
                }
            }

            // ---- error ----
            Image {
                Layout.alignment: Qt.AlignHCenter
                visible: errorTitleLabel.visible
                source: "qrc:/icons/error.svg"
                Layout.preferredWidth: 48 * Theme.s
                Layout.preferredHeight: 48 * Theme.s
                sourceSize: Qt.size(width, height)
            }
            Label {
                id: errorTitleLabel
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontHeadline
                font.bold: true
                color: Theme.text
                visible: text
                onVisibleChanged: if (visible) Qt.callLater(view.focusErrorButtons)
            }
            Label {
                id: errorTextLabel
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontLabel
                color: Theme.textSubtle
                visible: text && errorTitleLabel.visible
            }
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: Theme.space4
                spacing: Theme.space4
                visible: errorTitleLabel.visible
                // Escape / Circle goes back from anywhere on the error screen
                Keys.onEscapePressed: view.backToHome()

                AppButton {
                    id: tryAgainButton
                    kind: "primary"
                    glyph: Chiaki.controllers.length ? "confirm" : ""
                    text: qsTr("Try again")
                    Layout.preferredWidth: 200 * Theme.s
                    KeyNavigation.right: errorTailscaleButton.visible ? errorTailscaleButton : errorBackButton
                    onClicked: view.tryAgain()
                }
                // PSN did not work, and the console answers this way right now
                AppButton {
                    id: errorTailscaleButton
                    kind: "secondary"
                    visible: Chiaki.tailscaleHostId !== ""
                    glyph: Chiaki.controllers.length && activeFocus ? "confirm" : ""
                    text: qsTr("Play over Tailscale")
                    Layout.preferredWidth: 240 * Theme.s
                    KeyNavigation.left: tryAgainButton
                    KeyNavigation.right: errorBackButton
                    onVisibleChanged: if (!visible && activeFocus) tryAgainButton.forceActiveFocus(Qt.TabFocusReason)
                    onClicked: view.playOverTailscale()
                }
                AppButton {
                    id: errorBackButton
                    kind: "secondary"
                    glyph: Chiaki.controllers.length ? "back" : ""
                    text: qsTr("Back")
                    Layout.preferredWidth: 200 * Theme.s
                    KeyNavigation.left: errorTailscaleButton.visible ? errorTailscaleButton : tryAgainButton
                    onClicked: view.backToHome()
                }
            }
        }
    }
    function focusErrorButtons() {
        if (!errorTitleLabel.visible)
            return;
        // What lies over the stream has no use any more and would hide the buttons
        const fromOtherWindow = separateSessionStopWindow.visible || separateSessionPinWindow.visible;
        menuController.close();
        sessionStopDialog.close();
        sessionPinDialog.close();
        separateSessionStopWindow.visible = false;
        separateSessionPinWindow.visible = false;
        if (fromOtherWindow && hostWindow)
            hostWindow.requestActivate();
        overlayHost.closeTop();
        // A dialog gives the input back after its closing animation, and calls this again then
        if (sessionStopDialogActive || sessionPinDialogActive)
            return;
        // The error screen needs the keyboard / controller (the session may still be ending).
        if (Chiaki.session)
            view.grabInput(tryAgainButton);
        else
            tryAgainButton.forceActiveFocus(Qt.TabFocusReason);
    }

    // ---------------- "can't display" ----------------
    ColumnLayout {
        id: cantDisplayMessage
        anchors.centerIn: parent
        readonly property bool wanted: Chiaki.window.hasVideo && Chiaki.session !== null && Chiaki.session.cantDisplay
        opacity: wanted ? 1.0 : 0.0
        visible: opacity
        enabled: wanted // a hidden button would keep the focus, and with it the next press meant for the game
        spacing: Theme.space6

        Behavior on opacity { NumberAnimation { duration: 250 } }

        onVisibleChanged: {
            if (visible) {
                menuController.close();
                view.grabInput(goToHomeButton);
            } else {
                view.releaseInput();
            }
        }

        Rectangle {
            Layout.alignment: Qt.AlignCenter
            implicitWidth: cantDisplayColumn.implicitWidth + 2 * Theme.space8
            implicitHeight: cantDisplayColumn.implicitHeight + 2 * Theme.space6
            radius: Theme.radiusL
            color: Theme.panelBg
            border.width: 1
            border.color: Theme.cardBorder

            ColumnLayout {
                id: cantDisplayColumn
                anchors.centerIn: parent
                spacing: Theme.space4
                Label {
                    Layout.alignment: Qt.AlignCenter
                    text: qsTr("The screen contains content that can't be displayed using Remote Play.")
                    font.pixelSize: Theme.fontLabel
                    color: Theme.text
                }
                AppButton {
                    id: goToHomeButton
                    Layout.alignment: Qt.AlignCenter
                    kind: "primary"
                    glyph: Chiaki.controllers.length ? "confirm" : ""
                    text: qsTr("Go to PS5 home screen")
                    onClicked: Chiaki.sessionGoHome()
                    Keys.onEscapePressed: clicked()
                }
            }
        }
    }

    // ---------------- network warning ----------------
    Rectangle {
        id: networkChip
        anchors {
            right: parent.right
            top: parent.top
            margins: Theme.space6
        }
        readonly property real lossPct: Chiaki.session && isFinite(Chiaki.session.averagePacketLoss) ? Chiaki.session.averagePacketLoss * 100 : 0
        readonly property bool bad: Chiaki.session && Chiaki.settings.wifiDroppedNotif > 0 // 0 = off
                                    ? Chiaki.session.averagePacketLoss > (Chiaki.settings.wifiDroppedNotif * 0.01) : false
        implicitWidth: chipRow.implicitWidth + 2 * Theme.space3
        implicitHeight: chipRow.implicitHeight + 2 * Theme.space2
        radius: height / 2
        // dark pill with a red edge: readable over bright and dark video alike
        color: Theme.alpha(Theme.surface2, 0.92)
        border.width: 1
        border.color: Theme.danger
        opacity: view.streaming && !view.menuOpen && (bad || networkLinger.running) ? 1.0 : 0.0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.animSlow } }
        onBadChanged: if (!bad) networkLinger.restart()

        // keep the chip a little after the loss went back under the threshold
        Timer {
            id: networkLinger
            interval: 2000
        }

        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: Theme.space2
            Image {
                anchors.verticalCenter: parent.verticalCenter
                source: "qrc:/icons/warning.svg"
                width: Theme.iconM
                height: Theme.iconM
                sourceSize: Qt.size(width, height)
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                // hidden: no text binding on the 1 Hz loss value (no scene change while nothing shows)
                text: networkChip.visible ? qsTr("Unstable network · %1 % loss").arg(networkChip.lossPct.toFixed(1)) : ""
                font.pixelSize: Theme.fontBody
                font.weight: Theme.weightSemibold
                font.features: ({ "tnum": 1 })
                color: Theme.text
            }
        }
    }

    // ---------------- statistics (Vulkan, in the scene) ----------------
    // Only exists while it is shown: a hidden overlay with live 1 Hz bindings would still force a QML
    // sync + render on the video path every second.
    Loader {
        id: statsOverlayLoader
        anchors {
            left: parent.left
            top: parent.top
            margins: Theme.space4
        }
        active: view.statsAllowed && !view.useStatsWidget
        sourceComponent: StatsOverlay {
            // compact while the side panel is open
            level: view.menuOpen ? 1 : view.statsLevel
        }
    }

    // ---------------- hints ----------------
    StreamToast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.space8 + 24 * Theme.s
        visible: opacity > 0 && !view.useSeparateMenuWindow
    }

    Rectangle {
        id: mouseHint
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.space8
        readonly property bool wanted: view.streaming && !view.menuOpen && !view.dialogOpen && !ps5Text.active
                                       && Chiaki.session && Chiaki.session.clickToCapture
        implicitWidth: mouseHintRow.implicitWidth + 2 * Theme.space4
        implicitHeight: mouseHintRow.implicitHeight + 2 * Theme.space2
        radius: height / 2
        color: Theme.alpha(Theme.surface2, 0.92)
        border.width: 1
        border.color: Theme.stroke
        opacity: wanted && mouseHintTimer.running ? 1.0 : 0.0
        visible: opacity > 0 && !view.useSeparateMenuWindow
        Behavior on opacity { NumberAnimation { duration: Theme.animMed * 2 } }
        onWantedChanged: if (wanted) mouseHintTimer.restart()

        Timer {
            id: mouseHintTimer
            interval: 8000
        }
        Row {
            id: mouseHintRow
            anchors.centerIn: parent
            spacing: Theme.space2
            Image {
                anchors.verticalCenter: parent.verticalCenter
                source: "qrc:/icons/mouse.svg"
                width: 18 * Theme.s
                height: 18 * Theme.s
                sourceSize: Qt.size(width, height)
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Click in the picture to steer with the mouse")
                font.pixelSize: Theme.fontBody
                color: Theme.text
            }
        }
    }

    TopHoverBar {
        id: topBar
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        allowed: view.streaming && Chiaki.window.hasVideo && !view.useSeparateMenuWindow && !view.menuOpen
                 && !view.dialogOpen && !ps5Text.active && !overlayHost.anyOpen
                 && !view.connectionOverlayWanted
                 && Chiaki.session && !Chiaki.session.mouseCaptured
        forced: view.connectionStage === "silent"
        onMenuClicked: view.openMenu()
        onStatsClicked: view.cycleStats()
        onFullscreenClicked: Chiaki.window.toggleFullscreen()
        onDisconnectClicked: view.askDisconnect()
    }

    Ps5TextInput {
        id: ps5Text
        anchors.fill: parent
        onGrabRequested: (item) => view.grabInput(item)
        onReleaseRequested: view.releaseInput()
    }

    // ---------------- no data from the console ----------------
    // Always shown, whatever the setting for the network warning says: the picture stands still.
    // The top bar comes down with it (Disconnect); the menu works from the keyboard and the controller.
    // A settings page keeps the input and holds the overlay for a lost connection back: then this says it, over the page.
    readonly property bool silentNoticeWanted: connectionStage === "silent" || (connectionStage !== "" && overlayHost.anyOpen)
    component SilentText: Row {
        spacing: Theme.space2
        Image {
            anchors.verticalCenter: parent.verticalCenter
            source: "qrc:/icons/warning.svg"
            width: Theme.iconM
            height: Theme.iconM
            sourceSize: Qt.size(width, height)
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: view.connectionStage === "reconnecting" ? qsTr("Connection lost. Reconnecting…")
                  : view.connectionStage === "lost" ? qsTr("Connection lost") : qsTr("No data from the console")
            font.pixelSize: Theme.fontBody
            font.weight: Theme.weightSemibold
            color: Theme.text
        }
    }

    Rectangle {
        id: silentNotice
        parent: overlayHost.anyOpen ? overlayHost : view // Main.qml draws overlayHost over this view
        z: overlayHost.anyOpen ? 1 : 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: overlayHost.anyOpen ? Theme.space3 : topBar.y + topBar.height + Theme.space3
        implicitWidth: silentRow.implicitWidth + 2 * Theme.space4
        implicitHeight: silentRow.implicitHeight + 2 * Theme.space2
        radius: height / 2
        color: Theme.alpha(Theme.surface2, 0.92)
        border.width: 1
        border.color: Theme.danger
        opacity: view.silentNoticeWanted ? 1.0 : 0.0
        visible: opacity > 0 && !view.useSeparateMenuWindow
        Behavior on opacity { NumberAnimation { duration: Theme.animMed } }

        Row {
            id: silentRow
            anchors.centerIn: parent
            spacing: Theme.space3
            SilentText { anchors.verticalCenter: parent.verticalCenter }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: !overlayHost.anyOpen
                text: qsTr("Menu: %1").arg(view.menuKeys())
                font.pixelSize: Theme.fontBody
                color: Theme.textSubtle
            }
        }
    }

    // OpenGL: a small window that never takes the focus from the stream
    Window {
        id: silentNoticeWindow
        visible: view.useSeparateMenuWindow && view.silentNoticeWanted && !view.dialogOpen
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
        color: "transparent"
        transientParent: view.hostWindow
        width: Math.round(silentWindowRow.implicitWidth + 2 * Theme.space4)
        height: Math.round(silentWindowRow.implicitHeight + 2 * Theme.space2)
        onVisibleChanged: {
            if (!visible)
                return;
            const top = view.mapToGlobal(0, 0);
            x = Math.round(top.x + (view.width - width) / 2);
            y = Math.round(top.y + Theme.space6);
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusL
            color: Theme.surface3
            border.color: Theme.danger
            border.width: 1
        }

        Row {
            id: silentWindowRow
            anchors.centerIn: parent
            spacing: Theme.space3
            SilentText { anchors.verticalCenter: parent.verticalCenter }
            AppButton {
                anchors.verticalCenter: parent.verticalCenter
                kind: "secondary"
                text: qsTr("Disconnect")
                onClicked: view.leaveLostStream()
            }
        }
    }

    // ---------------- side panel ----------------
    // Click outside the inline panel closes it.
    MouseArea {
        anchors.fill: parent
        visible: !view.useSeparateMenuWindow && menuController.open
        acceptedButtons: Qt.AllButtons
        onClicked: menuController.close()
    }

    // Exactly one panel per stream view: inline on Vulkan, StreamMenuWindow on OpenGL
    // (runtimeRendererBackend is constant). Created when the view is created (before the picture).

    Loader {
        id: inlinePanelLoader
        anchors {
            top: parent.top
            bottom: parent.bottom
            right: parent.right
        }
        width: Math.min(Theme.panelWidth, parent.width)
        clip: true
        active: !view.useSeparateMenuWindow && view.panelWanted
        visible: !view.useSeparateMenuWindow && (menuController.open || menuController.closing)
        enabled: !view.useSeparateMenuWindow && menuController.open
        sourceComponent: StreamPanel {
            open: menuController.open
            streamView: view
            history: netHistory
            onCloseRequested: menuController.close()
            onCloseAnimationFinished: menuController.finishClosing()
        }
        // opened before it existed (F1 right at the start)
        onLoaded: if (menuController.open) view.focusPanelInitial()
    }

    Loader {
        id: menuWindowLoader
        active: view.useSeparateMenuWindow && view.panelWanted
        sourceComponent: StreamMenuWindow {
            property point origin: Qt.point(0, 0)
            function updateOrigin() {
                if (view.hostWindow)
                    origin = view.mapToGlobal(0, 0);
            }
            onOpenChanged: if (open) updateOrigin()
            Component.onCompleted: updateOrigin()
            transientParent: view.hostWindow
            width: Math.round(Math.min(Theme.panelWidth, view.width))
            height: Math.round(view.height)
            x: Math.round(origin.x + view.width - width)
            y: Math.round(origin.y)
            open: menuController.open
            closing: menuController.closing
            streamView: view
            history: netHistory
            onCloseRequested: menuController.close()
            onCloseAnimationFinished: {
                if (view.hostWindow)
                    view.hostWindow.requestActivate();
                menuController.finishClosing();
            }
        }
        // opened before it existed: a window shown at creation gets no visibleChanged, focus it here
        onLoaded: if (menuController.open && item) item.focusInitialItem()
    }

    // mapToGlobal() is no binding dependency: follow window moves / resizes explicitly
    Connections {
        target: view.hostWindow
        enabled: view.useSeparateMenuWindow
        function onXChanged() { view.updateMenuWindowOrigin(); }
        function onYChanged() { view.updateMenuWindowOrigin(); }
        function onWidthChanged() { view.updateMenuWindowOrigin(); }
        function onHeightChanged() { view.updateMenuWindowOrigin(); }
        function onVisibilityChanged() { view.updateMenuWindowOrigin(); }
    }
    function updateMenuWindowOrigin() {
        if (separateMenuWindow)
            separateMenuWindow.updateOrigin();
    }

    // ---------------- lost connection ----------------
    // Over the last picture. Goes away by itself when data comes again.
    component ConnectionContent: ColumnLayout {
        id: connectionContent
        readonly property bool reconnecting: view.connectionStage === "reconnecting"
        property double shownAt: 0
        spacing: Theme.space3

        function show() {
            shownAt = Date.now();
            leaveButton.forceActiveFocus(Qt.TabFocusReason);
        }
        // Without this the button gets the focus back by itself at the next loss, for no reason that counts as keyboard
        // or controller: then it has no ring, and Enter does nothing
        function hide() {
            leaveButton.focus = false;
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: view.psnReconnect === "apply" ? qsTr("Applying your changes") : qsTr("Connection lost")
            font.bold: true
            font.pixelSize: Theme.fontHeadline
            color: Theme.text
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: 460 * Theme.s
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: view.psnReconnect
                  ? (Chiaki.connectProgress.offline
                     ? qsTr("Waiting for the internet. The stream goes on by itself when it is back.")
                     : qsTr("Reconnecting over PlayStation Network. This can take half a minute."))
                  : connectionContent.reconnecting
                  ? qsTr("Reconnecting… The stream goes on by itself when the console answers.")
                  : qsTr("Nothing is coming from the console. The stream goes on by itself if the connection comes back.")
            font.pixelSize: Theme.fontLabel
            color: Theme.textSubtle
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            visible: view.psnReconnect !== "" && !Chiaki.connectProgress.offline
            text: qsTr("Attempt %1 of %2").arg(Chiaki.connectProgress.attempt).arg(Chiaki.connectProgress.maxAttempts)
            font.pixelSize: Theme.fontLabel
            color: Theme.textSubtle
        }
        AppButton {
            id: leaveButton
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Theme.space3
            Layout.preferredWidth: 200 * Theme.s
            kind: "primary"
            glyph: Chiaki.controllers.length ? "confirm" : ""
            text: connectionContent.reconnecting ? qsTr("Cancel") : qsTr("Disconnect")
            onClicked: {
                // The overlay comes by surprise: a press that was meant for the game must not end the stream
                if (Date.now() - connectionContent.shownAt >= 1000)
                    view.leaveLostStream();
            }
            Keys.onEscapePressed: clicked()
        }
    }

    Rectangle {
        id: connectionOverlay
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.55)
        readonly property bool wanted: view.connectionOverlayWanted && !view.useSeparateMenuWindow
        opacity: wanted ? 1.0 : 0.0
        visible: wanted || opacity > 0
        enabled: wanted // see cantDisplayMessage
        Behavior on opacity { NumberAnimation { duration: 250 } }

        Rectangle {
            anchors.centerIn: parent
            width: connectionContentOverlay.implicitWidth + 2 * Theme.space8
            height: connectionContentOverlay.implicitHeight + 2 * Theme.space6
            radius: Theme.radiusL
            color: Theme.panelBg
            border.width: 1
            border.color: Theme.cardBorder

            ConnectionContent {
                id: connectionContentOverlay
                anchors.centerIn: parent
            }
        }
    }

    Window {
        id: connectionWindow
        visible: view.connectionOverlayWanted && view.useSeparateMenuWindow
        flags: Qt.Dialog | Qt.FramelessWindowHint
        color: "transparent"
        transientParent: view.hostWindow
        modality: Qt.ApplicationModal
        x: separateDialogX
        y: separateDialogY
        width: Math.round(connectionContentWindow.implicitWidth + 2 * Theme.space6)
        height: Math.round(connectionContentWindow.implicitHeight + 2 * Theme.space6)
        onVisibleChanged: {
            if (!visible)
                return;
            view.updateSeparateDialogGeometry(width, height);
            requestActivate();
        }
        // Alt+F4 here means leaving; closing the window itself would break the binding of visible
        onClosing: (close) => {
            close.accepted = false;
            view.leaveLostStream();
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusL
            color: Theme.surface3
            border.color: Theme.cardBorder
            border.width: 1
        }

        ConnectionContent {
            id: connectionContentWindow
            anchors.fill: parent
            anchors.margins: Theme.space6
        }
    }

    // ---------------- disconnect dialog ----------------
    // Content shared by the in-scene popup and the OpenGL window. action: 1 rest mode, 2 disconnect.
    component StopDialogContent: ColumnLayout {
        id: stopContent
        // Initial focus: rest mode, as before (Cross / Enter puts the PS5 to rest).
        readonly property Item firstButton: restButton.enabled ? restButton : plainButton
        signal chosen(int action)
        signal canceled()
        spacing: Theme.space3

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Disconnect")
            font.bold: true
            font.pixelSize: Theme.fontHeadline
            color: Theme.text
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: 520 * Theme.s
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: restButton.enabled ? qsTr("Put the PS5 in rest mode as well?")
                                     : qsTr("The console can't be reached right now, so it can't be put in rest mode.")
            font.pixelSize: Theme.fontLabel
            color: Theme.textSubtle
        }
        ColumnLayout {
            Layout.topMargin: Theme.space3
            Layout.fillWidth: true
            spacing: Theme.space2
            Keys.onEscapePressed: stopContent.canceled()

            AppButton {
                id: restButton
                Layout.fillWidth: true
                kind: "danger"
                icon.source: "qrc:/icons/power-rest.svg"
                text: qsTr("Disconnect and put PS5 in rest mode")
                enabled: view.connectionStage === ""
                onEnabledChanged: if (!enabled && focus && visible) plainButton.forceActiveFocus(Qt.TabFocusReason)
                onClicked: stopContent.chosen(1)
            }
            AppButton {
                id: plainButton
                Layout.fillWidth: true
                kind: "secondary"
                text: qsTr("Disconnect, keep PS5 on")
                onClicked: stopContent.chosen(2)
            }
            AppButton {
                Layout.fillWidth: true
                kind: "tertiary"
                glyph: Chiaki.controllers.length ? "back" : ""
                text: qsTr("Cancel")
                onClicked: stopContent.canceled()
            }
        }
    }

    Popup {
        id: sessionStopDialog
        property int closeAction: 0
        // Centre on the stream view: Overlay.overlay can report size 0 while streaming (offscreen scene),
        // which put the dialog half outside the top-left corner.
        parent: view
        anchors.centerIn: parent
        modal: true
        padding: Theme.space6
        background: Rectangle {
            radius: Theme.radiusL
            color: Theme.surface3
            border.width: 1
            border.color: Theme.cardBorder
        }
        onAboutToShow: {
            closeAction = 0;
            sessionStopDialogActive = true;
            view.updateOverlayInteractionActive();
        }
        onOpened: view.grabInput(stopContentPopup.firstButton)
        onClosed: {
            view.releaseInput();
            sessionStopDialogActive = false;
            view.updateOverlayInteractionActive();
            view.focusErrorButtons();
            if (closeAction)
                Chiaki.stopSession(closeAction == 1);
        }

        StopDialogContent {
            id: stopContentPopup
            onChosen: (action) => {
                sessionStopDialog.closeAction = action;
                sessionStopDialog.close();
            }
            onCanceled: sessionStopDialog.close()
        }
    }

    Window {
        id: separateSessionStopWindow
        property int closeAction: 0
        visible: false
        flags: Qt.Dialog | Qt.FramelessWindowHint
        color: "transparent"
        transientParent: view.hostWindow
        modality: Qt.ApplicationModal
        x: separateDialogX
        y: separateDialogY
        width: Math.round(stopContentWindow.implicitWidth + 2 * Theme.space6)
        height: Math.round(stopContentWindow.implicitHeight + 2 * Theme.space6)

        onVisibleChanged: {
            if (visible) {
                closeAction = 0;
                view.updateSeparateDialogGeometry(width, height);
                requestActivate();
                view.grabInput(stopContentWindow.firstButton);
            } else {
                view.releaseInput();
                if (closeAction)
                    Chiaki.stopSession(closeAction === 1);
            }
            view.updateOverlayInteractionActive();
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusL
            color: Theme.surface3
            border.color: Theme.cardBorder
            border.width: 1
        }

        StopDialogContent {
            id: stopContentWindow
            anchors.fill: parent
            anchors.margins: Theme.space6
            onChosen: (action) => {
                separateSessionStopWindow.closeAction = action;
                separateSessionStopWindow.visible = false;
            }
            onCanceled: separateSessionStopWindow.visible = false
        }
    }

    // ---------------- console login PIN ----------------
    component PinDialogContent: ColumnLayout {
        id: pinContent
        property alias field: pinInput
        signal submitted(string pin)
        signal canceled()
        spacing: Theme.space3
        // Esc / Circle also cancels when focus is on Cancel or OK (not only in the text field)
        Keys.onEscapePressed: pinContent.canceled()

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Console login PIN")
            font.bold: true
            font.pixelSize: Theme.fontTitle
            color: Theme.text
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Enter the 4-digit passcode of the PS5 user.")
            font.pixelSize: Theme.fontBody
            color: Theme.textSubtle
        }
        TextField {
            id: pinInput
            Layout.fillWidth: true
            Layout.preferredWidth: 260 * Theme.s
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: Theme.fontHeadline
            font.letterSpacing: 8
            echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
            inputMethodHints: Qt.ImhDigitsOnly
            validator: RegularExpressionValidator { regularExpression: /[0-9]{4}/ }
            Keys.onReturnPressed: if (acceptableInput) pinContent.submitted(text)
            Keys.onEnterPressed: if (acceptableInput) pinContent.submitted(text)
            Keys.onEscapePressed: pinContent.canceled()
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: Theme.space2
            spacing: Theme.space3
            AppButton {
                kind: "secondary"
                text: qsTr("Cancel")
                onClicked: pinContent.canceled()
            }
            AppButton {
                kind: "primary"
                text: qsTr("OK")
                enabled: pinInput.acceptableInput
                onClicked: pinContent.submitted(pinInput.text)
            }
        }
    }

    Popup {
        id: sessionPinDialog
        property bool submitted: false
        // Centre on the stream view: Overlay.overlay can report size 0 while streaming (offscreen scene),
        // which put the dialog half outside the top-left corner.
        parent: view
        anchors.centerIn: parent
        modal: true
        closePolicy: Popup.NoAutoClose
        padding: Theme.space6
        background: Rectangle {
            radius: Theme.radiusL
            color: Theme.surface3
            border.width: 1
            border.color: Theme.cardBorder
        }
        onAboutToShow: {
            submitted = false;
            pinContentPopup.field.text = "";
            sessionPinDialogActive = true;
            view.updateOverlayInteractionActive();
        }
        onOpened: view.grabInput(pinContentPopup.field)
        onClosed: {
            view.releaseInput();
            sessionPinDialogActive = false;
            view.updateOverlayInteractionActive();
            view.focusErrorButtons();
        }

        PinDialogContent {
            id: pinContentPopup
            onSubmitted: (pin) => {
                sessionPinDialog.submitted = true;
                sessionPinDialog.close();
                Chiaki.enterPin(pin);
            }
            onCanceled: {
                sessionPinDialog.close();
                Chiaki.stopSession(false);
            }
        }
    }

    Window {
        id: separateSessionPinWindow
        visible: false
        flags: Qt.Dialog | Qt.FramelessWindowHint
        color: "transparent"
        transientParent: view.hostWindow
        modality: Qt.ApplicationModal
        x: separateDialogX
        y: separateDialogY
        width: Math.round(pinContentWindow.implicitWidth + 2 * Theme.space6)
        height: Math.round(pinContentWindow.implicitHeight + 2 * Theme.space6)

        onVisibleChanged: {
            if (visible) {
                pinContentWindow.field.text = "";
                view.updateSeparateDialogGeometry(width, height);
                requestActivate();
                view.grabInput(pinContentWindow.field);
            } else {
                view.releaseInput();
            }
            view.updateOverlayInteractionActive();
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusL
            color: Theme.surface3
            border.color: Theme.cardBorder
            border.width: 1
        }

        PinDialogContent {
            id: pinContentWindow
            anchors.fill: parent
            anchors.margins: Theme.space6
            onSubmitted: (pin) => {
                separateSessionPinWindow.visible = false;
                Chiaki.enterPin(pin);
            }
            onCanceled: {
                separateSessionPinWindow.visible = false;
                Chiaki.stopSession(false);
            }
        }
    }

    // ---------------- signals ----------------
    Timer {
        id: historyTimer
        interval: 1000
        repeat: true
        running: Chiaki.session !== null && Chiaki.session.connected
        onTriggered: netHistory.sample()
    }

    Connections {
        target: Chiaki

        function onSessionChanged() {
            if (!Chiaki.session) {
                menuController.close();
                if (view.reconnecting) {
                    // keep the stream view (and fullscreen); the new session follows
                    view.sessionLoading = true;
                    return;
                }
                view.hintsShown = false;
                netHistory.clear();
                if (!errorTitleLabel.text)
                    root.showMainView();
            } else {
                sessionError = false;
                errorTitleLabel.text = "";
                errorTextLabel.text = "";
                sessionLoading = !Chiaki.window.loadingTransitionComplete;
            }
        }

        function onReconnectingChanged() {
            if (Chiaki.reconnecting || Chiaki.session)
                return;
            // The reconnect failed (or was cancelled): show why, if there is a reason.
            const p = Chiaki.connectProgress || {};
            if (p.phase === "failed" && !errorTitleLabel.text) {
                sessionError = true;
                sessionLoading = false;
                errorTitleLabel.text = qsTr("Could not reconnect");
                errorTextLabel.text = p.error || "";
            }
        }

        function onSessionError(title, text) {
            sessionError = true;
            sessionLoading = false;
            errorTitleLabel.text = title;
            errorTextLabel.text = text;
        }

        function onSessionPinDialogRequested() {
            if (sessionPinDialog.opened || separateSessionPinWindow.visible)
                return;
            menuController.close();
            if (useSeparateMenuWindow)
                separateSessionPinWindow.visible = true;
            else
                sessionPinDialog.open();
            Chiaki.window.requestOverlayUpdate();
        }

        function onSessionStopDialogRequested() {
            view.askDisconnect();
        }
    }

    Connections {
        target: Chiaki.window

        function onLoadingTransitionCompleteChanged() {
            if (Chiaki.window.loadingTransitionComplete) {
                sessionLoading = false;
                Chiaki.window.noteLoadingTransitionComplete();
                Chiaki.window.requestOverlayUpdate();
                view.showStartHints();
            } else if (Chiaki.session) {
                sessionLoading = true;
            }
        }

        function onMenuRequested() {
            if (view.dialogOpen || ps5Text.active || overlayHost.anyOpen || view.connectionOverlayGrabbed)
                return;
            menuController.toggle();
            Chiaki.window.requestOverlayUpdate();
        }

        function onStatsCycleRequested() {
            if (view.dialogOpen)
                return;
            view.cycleStats();
        }
    }

    Connections {
        target: Chiaki.settings
        function onMatchRefreshChanged() {
            Chiaki.window.refreshDisplayMatch();
        }
    }

    Connections {
        target: Chiaki.session
        ignoreUnknownSignals: true

        function onMouseCapturedChanged() {
            if (Chiaki.session && Chiaki.session.mouseCaptured && !view.menuOpen)
                toast.show(Chiaki.caps.kbmPlay ? qsTr("Mouse captured · left Ctrl + left Alt releases it")
                                               : qsTr("Mouse captured · F1 releases it"), 2500, "qrc:/icons/mouse.svg");
        }

        function onKbmLayerChanged() {
            if (!Chiaki.session || view.menuOpen)
                return;
            toast.show(Chiaki.session.kbmLayer === 1 ? qsTr("Vehicle controls") : qsTr("On-foot controls"), 1500,
                       "qrc:/icons/keyboard.svg");
        }
    }
}
