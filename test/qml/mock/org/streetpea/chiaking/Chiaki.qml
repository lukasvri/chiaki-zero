pragma Singleton
import QtQuick

// Stands in for QmlBackend: only what StreamView.qml needs to load, and what the tests look at.
QtObject {
    id: chiaki

    property var session: null
    property string sessionName: "PS5-123"
    property bool reconnecting: false
    property var controllers: []
    property bool dualSenseEdgeConnected: false
    property string dualSenseEdgeStatus: ""
    property bool lastInputFromController: false
    property var connectProgress: ({})
    property string tailscaleHostId: ""
    property bool autoConnect: false
    readonly property var caps: ({ modifierLabel: "Ctrl", kbmPlay: true })

    // Calls the tests check
    property var stops: [] // the argument of each stopSession()
    property var pins: []  // the argument of each enterPin()
    property var connects: [] // the arguments of each connectToHostVia(), "retry" for retryLastConnect()
    property int homes: 0  // calls of sessionGoHome()
    property int grabs: 0  // as grab_input in QmlMainWindow

    signal sessionError(string title, string text)
    signal sessionPinDialogRequested()
    signal sessionStopDialogRequested()
    signal error(string title, string text)
    signal notice(string level, string title, string text, string action)

    function stopSession(sleep) { stops = stops.concat([sleep]); }
    function connectToHostVia(id, route) { connects = connects.concat([id + " " + route]); }
    function retryLastConnect() { connects = connects.concat(["retry"]); }
    function sessionGoHome() { homes++; }
    function enterPin(pin) { pins = pins.concat([pin]); }

    readonly property QtObject window: QtObject {
        property int runtimeRendererBackend: 0
        property bool loadingTransitionComplete: true
        property bool hasVideo: true
        property bool keepVideo: false
        property bool pointerNearTop: false
        property int visibility: 2
        property bool overlayActive: false
        property rect mouseRegion
        signal menuRequested()
        signal statsCycleRequested()
        function grabInput() { chiaki.grabs++; }
        function releaseInput() { if (chiaki.grabs) chiaki.grabs--; }
        function setOverlayInteractionActive(active) { overlayActive = active; }
        function setStatsOverlayActive(active) {}
        function requestOverlayUpdate() {}
        function noteLoadingTransitionComplete() {}
        function setQmlMouseRegion(region) { mouseRegion = region; }
    }

    readonly property QtObject settings: QtObject {
        property int uiMode: 0
        property int statsLevel: 0
        property bool streamerMode: false
        property int wifiDroppedNotif: 0
        property bool streamHint: false
        property int edgePaddleRb: 0
        property int edgePaddleLb: 0
        property int edgePaddleFnR: 0
        property int edgePaddleFnL: 0
        property int edgeL2TriggerMax: 100
        property int edgeR2TriggerMax: 100
        property int edgeTriggerDeadzone: 0
        property int edgeLeftStickDeadzone: 0
        property int edgeLeftStickCurve: 0
        property int edgeRightStickDeadzone: 0
        property int edgeRightStickCurve: 0
        property string menuCombo: "L1+R1+L3+R3"
        property string dpadCombo: ""
        function takeStreamHint() { return streamHint; }
        property int experimentOverridesRevision: 0
        signal matchRefreshChanged()
        function experimentOverride(name) { return ""; }
        function stringForStreamMenuShortcut() { return menuCombo; }
        function stringForDpadShortcut() { return dpadCombo; }
    }
}
