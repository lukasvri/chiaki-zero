pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"
import "../ui/StreamProfiles.js" as StreamProfiles
import "../ui/SettingText.js" as SettingText
import "../ui/AbrText.js" as AbrText
import "../controls" as C

// In-stream side panel (right drawer): Stream / Picture / Sound / Controls / Session.
// The Stream tab edits only the place (Home / Away) this stream uses; Settings > Stream has both.
// Used inline by StreamView (Vulkan) and inside StreamMenuWindow (OpenGL), identical in both.
//
// Keyboard / controller: L1 / R1 (PageUp / PageDown) switch tabs, D-pad Up / Down move between rows,
// Left / Right change the value, Cross (Return) activates, Circle / Esc / Options close.
// F1 and Ctrl+O close too (handled as window shortcuts by QmlMainWindow, or here in the OpenGL window).
// Settings that only apply when a stream starts show "Next session"; once one of them differs from
// what this stream started with, the footer offers "Reconnect to apply".
FocusScope {
    id: panel

    property bool open: false
    // StreamView: closeMenu(), openPlaceboSettings(), openDisplaySettings(), openKeyBindings(),
    // captureMouseAfterClose(), reconnectToApply(), disconnect(sleep), goHome(), cycleStats()
    property Item streamView: null
    // { mbps: [], rtt: [], loss: [] } kept by StreamView (1 sample per second)
    property var history: ({ mbps: [], rtt: [], loss: [] })
    property int currentTab: 0
    readonly property bool animating: slideAnimation.running
    // Live numbers (1 Hz stats, sparklines) are bound only while the panel is on screen: a closed
    // panel must not dirty the QML scene, which forces a sync + render on the video path.
    readonly property bool live: open || animating
    // Shortcut labels: Ctrl on Windows / Linux, Cmd on macOS
    readonly property string mod: Chiaki.caps.modifierLabel
    readonly property var tabNames: [qsTr("Stream"), qsTr("Picture"), qsTr("Sound"), qsTr("Controls"), qsTr("Session")]
    readonly property var tabIcons: ["qrc:/icons/network.svg", "qrc:/icons/picture.svg", "qrc:/icons/sound.svg",
                                     "qrc:/icons/controller.svg", "qrc:/icons/stream.svg"]

    signal closeRequested()
    signal closeAnimationFinished()

    // ---------------- helpers ----------------
    function valuesEqual(a, b) {
        if (typeof a === "number" && typeof b === "number")
            return Math.abs(a - b) < 1e-6;
        return a == b;
    }
    readonly property var ss: Chiaki.sessionStartSettings || ({})
    // Place this stream uses ("home" | "away") and its adaptive-bitrate key
    readonly property string streamLoc: ss.location === "home" ? "home" : "away"
    readonly property string abrKey: streamLoc === "home" ? "autoBitrateLocal" : "autoBitrateRemote"
    // A setting that applies at stream start and now differs from what this stream started with.
    function isPending(key, startKey) {
        const sk = startKey || key;
        if (!key || !Chiaki.session || ss[sk] === undefined)
            return false;
        const v = Chiaki.settings[key];
        if (v === undefined || Chiaki.isLiveSetting(key))
            return false;
        return !valuesEqual(v, ss[sk]);
    }
    readonly property var pendingNames: {
        const out = [];
        const add = (key, name, startKey) => { if (isPending(key, startKey)) out.push(name); };
        add(ss.bitrateKey, qsTr("bitrate"));
        add(ss.resolutionKey, qsTr("resolution"));
        add(ss.fpsKey, qsTr("frame rate"));
        if (ss.codecKey)
            add(ss.codecKey, qsTr("codec"));
        // Adaptive bitrate: only the place this stream uses counts.
        if (ss.ps5)
            add(abrKey, qsTr("adaptive bitrate"));
        add("iDROnFECFailureEnabled", qsTr("keyframe on repair failure"));
        add("packetLossReportedMax", qsTr("packet loss reporting"));
        // features this system does not have never count as pending (Chiaki.caps)
        if (Chiaki.caps.btHaptics)
            add("btHaptics", qsTr("Bluetooth haptics"));
        add("ps5KeyboardTyping", qsTr("PS5 text typing"));
        add("startMicUnmuted", qsTr("mic at start"));
        add("audioOutDevice", qsTr("audio device"));
        add("audioLowLatency", qsTr("low-latency audio"));
        if (!Chiaki.settings.audioLowLatency)
            add("audioBufferSize", qsTr("audio buffer"));
        if (Chiaki.caps.intelVpp) {
            add("intelVsrMode", qsTr("Intel Super Resolution"));
            add("intelDenoise", qsTr("noise reduction"));
            add("intelSharpen", qsTr("sharpening"));
        }
        if (Chiaki.caps.frameInterpolation)
            add("smoothFrames", qsTr("smooth 30→60"));
        if (Chiaki.caps.framePacer) {
            add("framePacing", qsTr("frame pacing"));
            add("pacerHoldUs", qsTr("pacer hold"));
        }
        add("vulkanDecodeMode", qsTr("decoder"));
        if (Chiaki.caps.d3d11Bridge)
            add("d3d11VkBridge", qsTr("decoder bridge"));
        add("decoder", qsTr("decoder"), "hwDecoder");
        return out.filter((n, i) => out.indexOf(n) === i);
    }
    function reloadInput() {
        if (Chiaki.session && typeof Chiaki.session.reloadInputSettings === "function")
            Chiaki.session.reloadInputSettings();
    }
    function call(name, arg) {
        if (streamView && typeof streamView[name] === "function")
            streamView[name](arg);
    }
    function setVideoPreset(index) {
        Chiaki.settings.videoPreset = index;
        switch (index) {
        case 0: Chiaki.window.videoPreset = ChiakiWindow.VideoPreset.Fast; break;
        case 1: Chiaki.window.videoPreset = ChiakiWindow.VideoPreset.Default; break;
        case 2: Chiaki.window.videoPreset = ChiakiWindow.VideoPreset.HighQuality; break;
        case 3: Chiaki.window.videoPreset = ChiakiWindow.VideoPreset.HighQualitySpatial; break;
        case 4: Chiaki.window.videoPreset = ChiakiWindow.VideoPreset.HighQualityAdvancedSpatial; break;
        case 5: Chiaki.window.videoPreset = ChiakiWindow.VideoPreset.Custom; break;
        }
    }
    function videoModeIndex() {
        switch (Chiaki.window.videoMode) {
        case ChiakiWindow.VideoMode.Zoom: return 1;
        case ChiakiWindow.VideoMode.Stretch: return 2;
        default: return 0;
        }
    }
    function setVideoModeIndex(i) {
        Chiaki.window.videoMode = i === 1 ? ChiakiWindow.VideoMode.Zoom
                                : (i === 2 ? ChiakiWindow.VideoMode.Stretch : ChiakiWindow.VideoMode.Normal);
    }
    function zoomText(v) {
        if (v <= -0.999)
            return qsTr("Fill");
        return qsTr("%1×").arg(Math.pow(2, v).toFixed(2));
    }
    function stepValue(v, dir, step, from, to) {
        const n = Math.round((Math.max(from, Math.min(to, v + dir * step))) / step) * step;
        return Math.round(Math.max(from, Math.min(to, n)) * 1000) / 1000;
    }

    // ---------------- tabs / focus ----------------
    function page(i) {
        return pages.children[i] || null;
    }
    function focusFirstRow() {
        const p = page(currentTab);
        if (p && p.focusFirst && p.focusFirst())
            return;
        panel.forceActiveFocus(Qt.TabFocusReason);
    }
    // Called when the panel opens: always start on the first Stream row (never on Disconnect).
    function focusInitial() {
        currentTab = 0;
        const p = page(0);
        if (p)
            p.contentY = 0;
        focusFirstRow();
        Chiaki.settings.refreshAudioDevices();
        Chiaki.settings.reloadExperimentOverrides();
    }
    function switchTab(dir) {
        currentTab = (currentTab + dir + tabNames.length) % tabNames.length;
        focusFirstRow();
    }
    function selectTab(i) {
        currentTab = i;
        focusFirstRow();
    }
    function isInside(item) {
        let p = item;
        while (p) {
            if (p === panel)
                return true;
            p = p.parent;
        }
        return false;
    }

    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_PageUp:
            panel.switchTab(-1);
            event.accepted = true;
            break;
        case Qt.Key_PageDown:
            panel.switchTab(1);
            event.accepted = true;
            break;
        case Qt.Key_Escape:
        case Qt.Key_Back:
        case Qt.Key_Menu:
            panel.closeRequested();
            event.accepted = true;
            break;
        case Qt.Key_F1:
            // Only reached here in the OpenGL menu window (keyboard F1); the controller's L3 is a
            // synthesized F1 without a scan code and is ignored.
            if (event.nativeScanCode !== 0) {
                panel.closeRequested();
                event.accepted = true;
            }
            break;
        case Qt.Key_O:
            if (event.modifiers & Qt.ControlModifier) {
                panel.closeRequested();
                event.accepted = true;
            }
            break;
        }
    }

    // Keep keyboard / controller focus inside the open panel (popups such as combo box lists are fine).
    Connections {
        target: panel.Window.window
        ignoreUnknownSignals: true
        function onActiveFocusItemChanged() {
            if (!panel.open || !panel.visible)
                return;
            const item = panel.Window.window ? panel.Window.window.activeFocusItem : null;
            if (!item || panel.isInside(item))
                return;
            const overlay = panel.Overlay.overlay;
            let p = item;
            while (p) {
                if (p === overlay)
                    return;
                p = p.parent;
            }
            Qt.callLater(panel.focusFirstRow);
        }
    }

    // ---------------- reusable row ----------------
    // Like ui/SettingRow but sized for the panel: the control sits right of the title, or under it
    // with wide: true. pending: a next-session value that differs from this stream.
    component PanelRow: FocusScope {
        id: row
        property string title: ""
        property string help: ""
        property string applies: ""          // "next" | "restart" | "" (live rows show no badge)
        property bool pending: false
        property var value: undefined
        property var defaultValue: undefined
        property bool modified: value !== undefined && defaultValue !== undefined && !panel.valuesEqual(value, defaultValue)
        property bool stepEnabled: false
        property bool wide: false
        property real controlWidth: 150 * Theme.s
        property string valueText: ""
        property string overrideKey: ""
        readonly property string overrideValue: overrideKey.length > 0
            ? (Chiaki.settings.experimentOverridesRevision, Chiaki.settings.experimentOverride(overrideKey))
            : ""
        default property alias control: holder.data
        signal resetRequested()
        signal stepRequested(int dir)

        function focusControl() {
            const item = row.nextItemInFocusChain(true);
            let p = item;
            while (p) {
                if (p === row) {
                    item.forceActiveFocus(Qt.TabFocusReason);
                    return;
                }
                p = p.parent;
            }
            row.forceActiveFocus(Qt.TabFocusReason);
        }

        Layout.fillWidth: true
        implicitHeight: grid.implicitHeight + 2 * Theme.space2
        opacity: enabled ? 1.0 : 0.55

        Keys.onPressed: (event) => {
            switch (event.key) {
            case Qt.Key_Left:
            case Qt.Key_Right:
                if (row.stepEnabled) {
                    row.stepRequested(event.key === Qt.Key_Left ? -1 : 1);
                    event.accepted = true;
                }
                break;
            case Qt.Key_Delete:
            case Qt.Key_Backspace:
            case Qt.Key_No:
                if (row.modified) {
                    row.resetRequested();
                    event.accepted = true;
                }
                break;
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusS
            color: row.activeFocus ? Theme.accentSubtle : (rowHover.hovered ? Theme.rowHover : "transparent")
            border.width: row.activeFocus ? Theme.focusWidth : 0
            border.color: Theme.accent
            Behavior on color { ColorAnimation { duration: Theme.animFast } }
        }
        HoverHandler { id: rowHover }
        TapHandler {
            onTapped: if (!row.activeFocus) row.focusControl()
        }

        GridLayout {
            id: grid
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: Theme.space3
            anchors.rightMargin: Theme.space3
            columns: 2
            columnSpacing: Theme.space3
            rowSpacing: Theme.space2

            ColumnLayout {
                Layout.row: 0
                Layout.column: 0
                Layout.columnSpan: row.wide ? 2 : 1
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: 2

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    Label {
                        text: row.title
                        font.pixelSize: Theme.fontBody
                        color: Theme.text
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                        Layout.maximumWidth: implicitWidth + 1
                    }
                    ApplyBadge {
                        applies: row.applies
                        Layout.alignment: Qt.AlignVCenter
                    }
                    ToolButton {
                        visible: row.modified
                        focusPolicy: Qt.NoFocus
                        // SVG icon instead of a "↺" glyph (glyphs depend on the system font)
                        icon.source: "qrc:/icons/reset.svg"
                        icon.color: Theme.textSubtle
                        icon.width: Theme.iconS
                        icon.height: Theme.iconS
                        display: AbstractButton.IconOnly
                        padding: 0
                        implicitWidth: 26 * Theme.s
                        implicitHeight: 26 * Theme.s
                        Accessible.name: qsTr("Reset to default")
                        onClicked: row.resetRequested()
                        ToolTip.visible: hovered
                        ToolTip.delay: 400
                        ToolTip.text: qsTr("Reset to default")
                    }
                    Item { Layout.fillWidth: true }
                    Label {
                        visible: row.valueText.length > 0
                        text: row.valueText
                        font.pixelSize: Theme.fontBody
                        font.features: ({ "tnum": 1 })
                        font.weight: Theme.weightMedium
                        color: Theme.text
                    }
                }
                Label {
                    visible: text.length > 0
                    text: row.help
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textSubtle
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                Label {
                    visible: row.pending
                    text: qsTr("Changed: reconnect to apply")
                    font.pixelSize: Theme.fontCaption
                    font.bold: true
                    color: Theme.accent
                    Layout.fillWidth: true
                }
                Label {
                    visible: row.overrideValue.length > 0
                    text: qsTr("Overridden by chiaki_exp.txt: %1").arg(row.overrideValue)
                    font.pixelSize: Theme.fontCaption
                    font.bold: true
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
            }

            Item {
                id: holder
                Layout.row: row.wide ? 1 : 0
                Layout.column: row.wide ? 0 : 1
                Layout.columnSpan: row.wide ? 2 : 1
                Layout.fillWidth: row.wide
                Layout.preferredWidth: row.wide ? -1 : row.controlWidth
                Layout.preferredHeight: childrenRect.height
                Layout.alignment: Qt.AlignVCenter | Qt.AlignRight
            }
        }
    }

    component Toggle: C.CheckBox {
        anchors.right: parent ? parent.right : undefined
        text: checked ? qsTr("On") : qsTr("Off")
    }

    // Combo box whose shown entry always follows the setting (boundIndex), also after a pick.
    component PanelCombo: C.ComboBox {
        id: pc
        property int boundIndex: 0
        signal picked(int index)
        width: parent ? parent.width : implicitWidth
        currentIndex: boundIndex
        onActivated: (i) => {
            pc.picked(i);
            pc.currentIndex = Qt.binding(() => pc.boundIndex);
        }
    }

    component ValueSlider: C.Slider {
        width: parent ? parent.width : implicitWidth
        snapMode: Slider.SnapAlways
    }

    component ActionButton: AppButton {
        Layout.fillWidth: true
        kind: "secondary"
    }

    component InfoLabel: Label {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.space3
        Layout.rightMargin: Theme.space3
        wrapMode: Text.WordWrap
        font.pixelSize: Theme.fontCaption
        color: Theme.textSubtle
    }

    // Folded "More" block at the end of a tab (like ui/ExpertSection, sized for the panel). One focus
    // stop, the header (Cross / Enter toggles, Right unfolds, Left folds); while folded the content is
    // laid out with zero height, disabled and transparent, so nothing in it takes focus or clicks.
    // The header counts the PanelRows inside that are shown on this PC and how many of them are not
    // at their default (or set by chiaki_exp.txt), so a folded block still shows something unusual.
    // expanded is kept while the panel exists (closing and reopening the menu keeps it).
    component PanelFold: ColumnLayout {
        id: fold
        property string label: qsTr("More")
        property bool expanded: false
        property int count: 0
        property int changed: 0
        property var hookedRows: []
        default property alias content: foldInner.data

        Layout.fillWidth: true
        spacing: Theme.space3

        function countRows(item, acc) {
            const kids = item ? item.children : [];
            for (let i = 0; i < kids.length; ++i) {
                const k = kids[i];
                // PanelRow (folding does not touch `visible`, so its own visibility counts here)
                if (k.modified !== undefined && k.overrideValue !== undefined && k.title !== undefined) {
                    if (fold.hookedRows.indexOf(k) < 0) {
                        fold.hookedRows.push(k);
                        k.visibleChanged.connect(fold.scheduleRecount);
                        k.modifiedChanged.connect(fold.scheduleRecount);
                        k.overrideValueChanged.connect(fold.scheduleRecount);
                    }
                    if (!k.visible)
                        continue;
                    ++acc.n;
                    if (k.modified === true || k.overrideValue.length > 0)
                        ++acc.changed;
                } else if (k.visible) {
                    countRows(k, acc);
                }
            }
        }
        function recount() {
            const acc = { n: 0, changed: 0 };
            countRows(foldInner, acc);
            fold.count = acc.n;
            fold.changed = acc.changed;
        }
        function scheduleRecount() {
            Qt.callLater(fold.recount);
        }

        Component.onCompleted: Qt.callLater(fold.recount)
        onVisibleChanged: if (visible) Qt.callLater(fold.recount)
        onExpandedChanged: Qt.callLater(fold.recount)

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.cardBorder
            }
            AppButton {
                kind: "tertiary"
                // chevron as an SVG icon (text glyphs depend on the system font)
                icon.source: fold.expanded ? "qrc:/icons/chevron-down.svg" : "qrc:/icons/chevron-right.svg"
                text: {
                    if (fold.expanded && fold.count <= 0)
                        return fold.label; // nothing to count (e.g. the shortcut list)
                    if (fold.expanded)
                        return fold.changed > 0 ? qsTr("Fewer (%1 changed)").arg(fold.changed) : qsTr("Fewer");
                    if (fold.count <= 0)
                        return fold.label;
                    return fold.changed > 0 ? qsTr("%1 (%2, %3 changed)").arg(fold.label).arg(fold.count).arg(fold.changed)
                                            : qsTr("%1 (%2)").arg(fold.label).arg(fold.count);
                }
                // a changed setting hidden in here is shown in the warning colour
                textColor: fold.changed > 0 ? Theme.warning : "transparent"
                onClicked: fold.expanded = !fold.expanded
                Keys.onRightPressed: (event) => { fold.expanded = true; event.accepted = true; }
                Keys.onLeftPressed: (event) => { fold.expanded = false; event.accepted = true; }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.cardBorder
            }
        }

        ColumnLayout {
            id: foldInner
            Layout.fillWidth: true
            Layout.maximumHeight: fold.expanded ? Number.POSITIVE_INFINITY : 0
            spacing: Theme.space3
            clip: !fold.expanded
            enabled: fold.expanded
            opacity: fold.expanded ? 1.0 : 0.0
        }
    }

    // ---------------- sheet ----------------
    Rectangle {
        id: sheet
        width: parent.width
        height: parent.height
        x: panel.open ? 0 : width + 24
        // Nearly opaque so text stays readable over bright video; no blur, no idle animation.
        color: Theme.alpha(Theme.surface2, 0.97)

        // hairline on the edge towards the video
        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 1
            color: Theme.strokeStrong
            z: 1
        }

        Behavior on x {
            NumberAnimation {
                id: slideAnimation
                duration: 180
                easing.type: Easing.OutCubic
                onRunningChanged: {
                    if (!running && !panel.open)
                        panel.closeAnimationFinished();
                }
            }
        }

        // eat clicks so they never reach anything below the sheet
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onWheel: (wheel) => wheel.accepted = false
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ---- header ----
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.space4
                Layout.rightMargin: Theme.space2
                Layout.topMargin: Theme.space3
                spacing: 2

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: {
                            if (!Chiaki.session)
                                return Chiaki.reconnecting ? qsTr("Reconnecting…") : qsTr("Not connected");
                            const name = Chiaki.settings.streamerMode ? qsTr("PlayStation") : Chiaki.session.host;
                            return Chiaki.session.connected ? name : qsTr("Connecting to %1…").arg(name);
                        }
                        font.pixelSize: Theme.fontTitle
                        font.weight: Theme.weightSemibold
                        color: Theme.text
                        elide: Text.ElideRight
                    }
                    ToolButton {
                        focusPolicy: Qt.NoFocus
                        icon.source: "qrc:/icons/close.svg"
                        icon.color: Theme.textSubtle
                        icon.width: Theme.iconM
                        icon.height: Theme.iconM
                        display: AbstractButton.IconOnly
                        Accessible.name: qsTr("Close")
                        onClicked: panel.closeRequested()
                        ToolTip.visible: hovered
                        ToolTip.delay: 400
                        ToolTip.text: qsTr("Close (Esc / F1)")
                    }
                }
                Label {
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontSmall
                    font.features: ({ "tnum": 1 })
                    color: Theme.textSubtle
                    elide: Text.ElideRight
                    text: {
                        if (!panel.live)
                            return "";
                        const st = Chiaki.streamStats || {};
                        const s = Chiaki.session;
                        if (!s)
                            return "";
                        const parts = [];
                        if (st.fps !== undefined)
                            parts.push(qsTr("%1 fps").arg(Math.round(st.fps)));
                        if (s.rttMs > 0)
                            parts.push(qsTr("%1 ms").arg(Math.round(s.rttMs)));
                        parts.push(qsTr("%1 Mbps").arg(s.measuredBitrate.toFixed(1)));
                        const loss = isFinite(s.averagePacketLoss) ? s.averagePacketLoss * 100 : 0;
                        parts.push(qsTr("%1 % loss").arg(loss.toFixed(1)));
                        return parts.join("  ·  ");
                    }
                }
            }

            // ---- tab strip (mouse; L1 / R1 from the controller) ----
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.space2
                Layout.rightMargin: Theme.space2
                Layout.topMargin: Theme.space3
                spacing: 0

                GlyphHint {
                    action: "l1"
                    glyphSize: 18 * Theme.s
                    visible: Chiaki.lastInputFromController
                    Layout.alignment: Qt.AlignVCenter
                }
                Repeater {
                    model: panel.tabNames.length
                    delegate: AbstractButton {
                        id: tabButton
                        required property int index
                        readonly property bool current: panel.currentTab === index
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        hoverEnabled: true
                        implicitHeight: 52 * Theme.s
                        onClicked: panel.selectTab(index)
                        background: Item {
                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.leftMargin: Theme.space2
                                anchors.rightMargin: Theme.space2
                                height: 3
                                radius: 1.5
                                color: tabButton.current ? Theme.accent : "transparent"
                            }
                            Rectangle {
                                anchors.fill: parent
                                radius: Theme.radiusS
                                color: tabButton.hovered && !tabButton.current ? Theme.cardHover : "transparent"
                            }
                        }
                        contentItem: Column {
                            spacing: 2
                            Image {
                                anchors.horizontalCenter: parent.horizontalCenter
                                source: panel.tabIcons[tabButton.index]
                                width: 20 * Theme.s
                                height: 20 * Theme.s
                                sourceSize: Qt.size(width, height)
                                opacity: tabButton.current ? 1.0 : 0.6
                            }
                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: panel.tabNames[tabButton.index]
                                font.pixelSize: Theme.fontCaption
                                font.bold: tabButton.current
                                color: tabButton.current ? Theme.text : Theme.textSubtle
                            }
                        }
                    }
                }
                GlyphHint {
                    action: "r1"
                    glyphSize: 18 * Theme.s
                    visible: Chiaki.lastInputFromController
                    Layout.alignment: Qt.AlignVCenter
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.cardBorder
            }

            // ---- pages ----
            StackLayout {
                id: pages
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: panel.currentTab

                // ======== Stream ========
                SettingsPage {
                    id: streamTab
                    sideMargin: Theme.space3
                    spacing: Theme.space3

                    readonly property var st: Chiaki.streamStats || ({})
                    readonly property real requestedMbps: st.requestedKbps > 0 ? st.requestedKbps / 1000 : 0
                    readonly property string loc: panel.streamLoc
                    readonly property bool ps5: panel.ss.ps5 === true
                    readonly property string bitrateKey: panel.ss.bitrateKey || ""
                    readonly property string fpsKey: panel.ss.fpsKey || ""
                    readonly property string codecKey: panel.ss.codecKey || ""
                    readonly property int bitrate: bitrateKey.length > 0 && Chiaki.settings[bitrateKey] !== undefined ? Chiaki.settings[bitrateKey] : -1
                    readonly property int fps: fpsKey.length > 0 && Chiaki.settings[fpsKey] !== undefined ? Chiaki.settings[fpsKey] : -1
                    readonly property int codec: codecKey.length > 0 && Chiaki.settings[codecKey] !== undefined ? Chiaki.settings[codecKey] : -1
                    readonly property bool abrOn: Chiaki.settings[panel.abrKey] === true
                    readonly property string profileBase: StreamProfiles.base(Chiaki.settings, loc)
                    readonly property bool custom: ps5 && StreamProfiles.isCustom(Chiaki.settings, loc)
                    // values of the profile this place is based on (reset and defaults follow the chosen profile)
                    readonly property var recommended: StreamProfiles.profileValues(profileBase, loc)
                    property bool idrRequested: false

                    // "Away (PSN, auto)", "Home (forced)" ...
                    function placeText() {
                        const reason = panel.ss.locationReason || "";
                        const place = loc === "home" ? qsTr("Home") : qsTr("Away");
                        if (reason === "forced")
                            return qsTr("%1 (forced)").arg(place);
                        const why = reason === "lan" ? qsTr("LAN")
                            : (reason === "psn" ? "PSN"
                            : (reason === "tailscale" ? "Tailscale"
                            : (reason === "internet" ? qsTr("internet") : "")));
                        return why.length > 0 ? qsTr("%1 (%2, auto)").arg(place).arg(why) : place;
                    }
                    function headerText() {
                        const parts = [qsTr("This stream: %1").arg(placeText())];
                        if (panel.ss.codec !== undefined && panel.ss.codec !== null)
                            parts.push(StreamProfiles.codecName(panel.ss.codec));
                        if (panel.ss.resolution !== undefined)
                            parts.push(StreamProfiles.resolutionName(panel.ss.resolution) + (panel.ss.fps || ""));
                        const asked = requestedMbps > 0 ? requestedMbps : (panel.ss.bitrate > 0 ? panel.ss.bitrate / 1000 : 0);
                        if (asked > 0)
                            parts.push(qsTr("asks for %1 Mbps").arg(asked.toFixed(0)));
                        if (Chiaki.session)
                            parts.push(qsTr("PS5 sends %1 Mbps now").arg(Chiaki.session.measuredBitrate.toFixed(0)));
                        return parts.join(" · ");
                    }
                    function setKey(key, v) {
                        if (key.length > 0)
                            Chiaki.settings[key] = v;
                    }
                    Timer {
                        id: idrTimer
                        interval: 2500
                        onTriggered: streamTab.idrRequested = false
                    }

                    SettingCard {
                        title: qsTr("This stream")
                        location: streamTab.loc

                        InfoLabel {
                            text: panel.live ? streamTab.headerText() : ""
                            color: Theme.text
                            font.pixelSize: Theme.fontSmall
                        }

                        PanelRow {
                            visible: streamTab.ps5
                            title: SettingText.title("streamProfile")
                            wide: true
                            applies: "next"
                            help: streamTab.custom ? StreamProfiles.customText(Chiaki.settings, streamTab.loc)
                                                   : StreamProfiles.description(streamTab.profileBase)
                            pending: panel.isPending(streamTab.fpsKey) || panel.isPending(streamTab.bitrateKey)
                                     || panel.isPending(streamTab.codecKey) || panel.isPending(panel.ss.resolutionKey || "")
                                     || panel.isPending(panel.abrKey)
                            SegmentedControl {
                                width: parent.width
                                model: [StreamProfiles.profileLabel("recommended"), StreamProfiles.profileLabel("fps30"),
                                        StreamProfiles.profileLabel("stable")]
                                currentIndex: streamTab.custom ? -1 : StreamProfiles.names.indexOf(streamTab.profileBase)
                                outlinedIndex: streamTab.custom ? StreamProfiles.names.indexOf(streamTab.profileBase) : -1
                                onActivated: (i) => StreamProfiles.apply(Chiaki.settings, StreamProfiles.names[i], streamTab.loc)
                            }
                        }

                        PanelRow {
                            id: bitrateRow
                            visible: streamTab.ps5 && streamTab.bitrateKey.length > 0
                            title: SettingText.title("bitrate")
                            help: StreamProfiles.bitrateSteps.indexOf(streamTab.bitrate) < 0 && streamTab.bitrate >= 0
                                  ? (streamTab.bitrate > 0 ? qsTr("Currently %1 Mbps").arg(StreamProfiles.mbps(streamTab.bitrate))
                                                           : qsTr("Currently automatic"))
                                  : qsTr("Mbps")
                            wide: true
                            applies: "next"
                            pending: panel.isPending(streamTab.bitrateKey)
                            value: streamTab.bitrate
                            defaultValue: streamTab.recommended.kbps
                            onResetRequested: streamTab.setKey(streamTab.bitrateKey, streamTab.recommended.kbps)
                            SegmentedControl {
                                width: parent.width
                                model: StreamProfiles.bitrateSteps.map((k) => String(StreamProfiles.mbps(k)))
                                currentIndex: StreamProfiles.bitrateSteps.indexOf(streamTab.bitrate)
                                startIndex: StreamProfiles.nearestStep(streamTab.bitrate)
                                onActivated: (i) => streamTab.setKey(streamTab.bitrateKey, StreamProfiles.bitrateSteps[i])
                            }
                        }

                        InfoLabel {
                            visible: !streamTab.ps5
                            text: qsTr("PS4 stream quality is set in Settings > Stream.")
                        }

                        ActionButton {
                            Layout.topMargin: Theme.space2
                            text: streamTab.idrRequested ? qsTr("Requested a fresh picture") : qsTr("Refresh picture (request keyframe)")
                            enabled: Chiaki.session && Chiaki.session.connected
                            onClicked: {
                                if (Chiaki.session && Chiaki.session.RequestIDR()) {
                                    streamTab.idrRequested = true;
                                    idrTimer.restart();
                                }
                            }
                        }
                        InfoLabel {
                            text: qsTr("Helps when the picture shows smeared blocks after packet loss.")
                        }
                    }

                    PanelFold {
                        id: streamMoreFold
                        // live numbers and sparklines below: only while the panel is open and unfolded
                        readonly property bool live: panel.live && streamMoreFold.expanded
                        SettingCard {
                            title: qsTr("More for this stream")
                            location: streamTab.loc

                            InfoLabel {
                                text: qsTr("Wrong place? Settings > Stream > Show advanced settings > Choose Home or Away.")
                                color: Theme.textDisabled
                            }

                            PanelRow {
                                visible: streamTab.ps5 && streamTab.fpsKey.length > 0
                                title: SettingText.title("fps")
                                applies: "next"
                                pending: panel.isPending(streamTab.fpsKey)
                                value: streamTab.fps
                                defaultValue: streamTab.recommended.fps
                                onResetRequested: streamTab.setKey(streamTab.fpsKey, streamTab.recommended.fps)
                                stepEnabled: true
                                onStepRequested: (dir) => streamTab.setKey(streamTab.fpsKey, dir > 0 ? 60 : 30)
                                controlWidth: 150 * Theme.s
                                SegmentedControl {
                                    width: parent.width
                                    model: ["30", "60"]
                                    currentIndex: streamTab.fps >= 60 ? 1 : (streamTab.fps > 0 ? 0 : -1)
                                    startIndex: 1
                                    onActivated: (i) => streamTab.setKey(streamTab.fpsKey, i === 1 ? 60 : 30)
                                }
                            }

                            PanelRow {
                                visible: streamTab.ps5 && streamTab.codecKey.length > 0
                                title: SettingText.title("codec")
                                help: streamTab.codec === 2 ? qsTr("Currently H.265 HDR (set in Settings > Stream)")
                                    : (streamTab.codec === 0 ? qsTr("H.264 needs far more bits; use only for troubleshooting") : "")
                                applies: "next"
                                pending: panel.isPending(streamTab.codecKey)
                                value: streamTab.codec
                                defaultValue: streamTab.recommended.codec
                                onResetRequested: streamTab.setKey(streamTab.codecKey, streamTab.recommended.codec)
                                stepEnabled: true
                                onStepRequested: (dir) => streamTab.setKey(streamTab.codecKey, dir > 0 ? 1 : 0)
                                controlWidth: 170 * Theme.s
                                SegmentedControl {
                                    width: parent.width
                                    model: ["H.264", "H.265"]
                                    currentIndex: streamTab.codec === 0 ? 0 : (streamTab.codec === 1 ? 1 : -1)
                                    startIndex: 1 // H.265 HDR (set in Settings) -> H.265
                                    onActivated: (i) => streamTab.setKey(streamTab.codecKey, i)
                                }
                            }

                            PanelRow {
                                visible: streamTab.ps5
                                title: SettingText.title("autoBitrate")
                                help: AbrText.shortStatus(Chiaki.settings, streamTab.loc)
                                applies: "next"
                                pending: panel.isPending(panel.abrKey)
                                value: streamTab.abrOn
                                defaultValue: streamTab.recommended.abr
                                onResetRequested: streamTab.setKey(panel.abrKey, streamTab.recommended.abr)
                                stepEnabled: true
                                onStepRequested: (dir) => streamTab.setKey(panel.abrKey, dir > 0)
                                Toggle {
                                    checked: streamTab.abrOn
                                    onToggled: streamTab.setKey(panel.abrKey, checked)
                                }
                            }
                            ActionButton {
                                visible: streamTab.ps5 && AbrText.hasStored(Chiaki.settings, streamTab.loc)
                                text: qsTr("Forget the lowered bitrate")
                                onClicked: Chiaki.settings.forgetAdaptiveBitrate(streamTab.loc)
                            }
                        }

                        SettingCard {
                            title: qsTr("Connection")

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.leftMargin: Theme.space3
                                Layout.rightMargin: Theme.space3
                                spacing: Theme.space1

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        text: qsTr("Bitrate")
                                        font.pixelSize: Theme.fontBody
                                        color: Theme.text
                                        Layout.fillWidth: true
                                    }
                                    Label {
                                        font.pixelSize: Theme.fontBody
                                        font.features: ({ "tnum": 1 })
                                        color: Theme.text
                                        text: {
                                            if (!streamMoreFold.live)
                                                return "";
                                            const actual = Chiaki.session ? Chiaki.session.measuredBitrate.toFixed(1) : "–";
                                            return streamTab.requestedMbps > 0
                                                ? qsTr("%1 of %2 Mbps").arg(actual).arg(streamTab.requestedMbps.toFixed(0))
                                                : qsTr("%1 Mbps").arg(actual);
                                        }
                                    }
                                }
                                Sparkline {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 44 * Theme.s
                                    values: streamMoreFold.live ? (panel.history.mbps || []) : []
                                    reference: streamMoreFold.live && streamTab.requestedMbps > 0 ? streamTab.requestedMbps : -1
                                    minimumMax: 10
                                    color: Theme.accent
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.topMargin: Theme.space2
                                    Label {
                                        text: qsTr("Round trip")
                                        font.pixelSize: Theme.fontBody
                                        color: Theme.text
                                        Layout.fillWidth: true
                                    }
                                    Label {
                                        font.pixelSize: Theme.fontBody
                                        font.features: ({ "tnum": 1 })
                                        color: Theme.text
                                        text: streamMoreFold.live && Chiaki.session && Chiaki.session.rttMs > 0 ? qsTr("%1 ms").arg(Chiaki.session.rttMs.toFixed(1)) : "–"
                                    }
                                }
                                Sparkline {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 36 * Theme.s
                                    values: streamMoreFold.live ? (panel.history.rtt || []) : []
                                    minimumMax: 20
                                    color: Theme.warning
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.topMargin: Theme.space2
                                    Label {
                                        text: qsTr("Packet loss")
                                        font.pixelSize: Theme.fontBody
                                        color: Theme.text
                                        Layout.fillWidth: true
                                    }
                                    Label {
                                        readonly property real loss: streamMoreFold.live && Chiaki.session && isFinite(Chiaki.session.averagePacketLoss) ? Chiaki.session.averagePacketLoss * 100 : 0
                                        font.pixelSize: Theme.fontBody
                                        font.features: ({ "tnum": 1 })
                                        color: loss >= 2 ? Theme.danger : (loss >= 0.5 ? Theme.warning : Theme.text)
                                        text: qsTr("%1 %").arg(loss.toFixed(1))
                                    }
                                }
                                Sparkline {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 36 * Theme.s
                                    values: streamMoreFold.live ? (panel.history.loss || []) : []
                                    minimumMax: 2
                                    color: Theme.danger
                                }
                            }
                        }
                    }
                }

                // ======== Picture ========
                SettingsPage {
                    sideMargin: Theme.space3
                    spacing: Theme.space3

                    SettingCard {
                        title: qsTr("Picture")

                        PanelRow {
                            title: qsTr("Filters")
                            wide: true
                            help: Chiaki.window.pictureMode === 1 ? qsTr("No filter: full screen, plain scaling only, no sharpening or deband. %1+R").arg(panel.mod)
                                : Chiaki.window.pictureMode === 2 ? qsTr("Original: the console picture pixel for pixel (1:1), nothing added. %1+R").arg(panel.mod)
                                : qsTr("Normal: upscaling and sharpening below. %1+R switches").arg(panel.mod)
                            value: Chiaki.window.pictureMode
                            defaultValue: 0
                            onResetRequested: Chiaki.window.pictureMode = 0
                            stepEnabled: true
                            onStepRequested: (dir) => Chiaki.window.pictureMode = Math.max(0, Math.min(2, Chiaki.window.pictureMode + dir))
                            SegmentedControl {
                                width: parent.width
                                model: [qsTr("Normal"), qsTr("No filter"), qsTr("Original 1:1")]
                                currentIndex: Chiaki.window.pictureMode
                                onActivated: (i) => Chiaki.window.pictureMode = i
                            }
                        }

                        PanelRow {
                            id: upscalingRow
                            readonly property var presets: [0, 3, 4, 5]
                            readonly property int index: presets.indexOf(Chiaki.settings.videoPreset)
                            title: SettingText.title("upscaling")
                            wide: true
                            opacity: Chiaki.window.pictureMode === 0 ? 1 : 0.5
                            help: {
                                if (Chiaki.window.pictureMode !== 0)
                                    return qsTr("Paused in No filter / Original (%1+R)").arg(panel.mod);
                                switch (Chiaki.settings.videoPreset) {
                                case 0: return qsTr("Fast: least GPU work (bilinear + sharpening)");
                                case 3: return qsTr("Balanced: Spline16 + colour edges + ZeroWave-43, recommended");
                                case 4: return qsTr("Best: lanczos (anti-ringing) + sharp colour edges + sharpening, a little more GPU work");
                                case 5: return qsTr("Custom: your renderer settings");
                                case 1: return qsTr("Currently: Standard (older choice)");
                                case 2: return qsTr("Currently: High quality (older choice)");
                                default: return "";
                                }
                            }
                            value: Chiaki.settings.videoPreset
                            defaultValue: 3
                            onResetRequested: panel.setVideoPreset(3)
                            SegmentedControl {
                                width: parent.width
                                model: [qsTr("Fast"), qsTr("Balanced"), qsTr("Best"), qsTr("Custom")]
                                currentIndex: upscalingRow.index
                                startIndex: Chiaki.settings.videoPreset === 2 ? 2 : 1 // older Standard -> Balanced, High quality -> Best
                                onActivated: (i) => panel.setVideoPreset(upscalingRow.presets[i])
                            }
                        }

                        PanelRow {
                            visible: [0, 3, 4].indexOf(Chiaki.settings.videoPreset) >= 0
                            title: SettingText.title("upscaleSharpness")
                            opacity: Chiaki.window.pictureMode === 0 ? 1 : 0.5
                            help: Chiaki.window.pictureMode !== 0 ? qsTr("Paused in No filter / Original (%1+R)").arg(panel.mod)
                                                                   : qsTr("50 % is a good starting point · 0 % = off")
                            wide: true
                            overrideKey: "CHIAKI_EXP_UPSCALE_SHARPNESS"
                            valueText: Chiaki.settings.upscaleSharpness === 0 ? qsTr("Off") : qsTr("%1 %").arg(Chiaki.settings.upscaleSharpness)
                            value: Chiaki.settings.upscaleSharpness
                            defaultValue: Chiaki.settings.upscaleSharpnessDefault
                            onResetRequested: Chiaki.settings.upscaleSharpness = Chiaki.settings.upscaleSharpnessDefault
                            ValueSlider {
                                from: 0
                                to: 100
                                stepSize: 5
                                value: Chiaki.settings.upscaleSharpness
                                onMoved: Chiaki.settings.upscaleSharpness = Math.round(value)
                            }
                        }

                        PanelRow {
                            title: qsTr("Image fit")
                            wide: true
                            help: qsTr("%1+S stretch · %1+Z zoom").arg(panel.mod)
                            SegmentedControl {
                                width: parent.width
                                model: [qsTr("Fit"), qsTr("Zoom"), qsTr("Stretch")]
                                currentIndex: panel.videoModeIndex()
                                onActivated: (i) => panel.setVideoModeIndex(i)
                            }
                        }

                        PanelRow {
                            visible: Chiaki.window.videoMode === ChiakiWindow.VideoMode.Zoom
                            title: qsTr("Zoom")
                            wide: true
                            valueText: panel.zoomText(zoomSlider.value)
                            value: Chiaki.window.ZoomFactor
                            ValueSlider {
                                id: zoomSlider
                                from: -1
                                to: 4
                                stepSize: 0.05
                                value: Chiaki.window.ZoomFactor
                                onMoved: {
                                    Chiaki.window.ZoomFactor = value;
                                    Chiaki.settings.sZoomFactor = value;
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: Theme.space1
                            spacing: Theme.space2
                            visible: Chiaki.settings.videoPreset === 5 || (Chiaki.streamStats && Chiaki.streamStats.hdr === true)
                            ActionButton {
                                visible: Chiaki.settings.videoPreset === 5
                                text: qsTr("Renderer settings…")
                                onClicked: panel.call("openPlaceboSettings")
                            }
                            ActionButton {
                                visible: Chiaki.streamStats && Chiaki.streamStats.hdr === true
                                text: qsTr("HDR display…")
                                onClicked: panel.call("openDisplaySettings")
                            }
                        }
                    }

                    // Rarely changed: comparison view, Balanced tuning, display sync and the Intel GPU processing
                    // (that one costs GPU, adds delay and forces D3D11 decoding).
                    PanelFold {
                        SettingCard {
                            title: qsTr("More picture settings")

                            PanelRow {
                                visible: [0, 3, 4].indexOf(Chiaki.settings.videoPreset) >= 0 && Chiaki.settings.upscaleSharpness > 0
                                title: qsTr("Sharpening filter")
                                wide: true
                                opacity: Chiaki.window.pictureMode === 0 ? 1 : 0.5
                                help: Chiaki.settings.sharpenMode === "zerowave"
                                    ? qsTr("ZeroWave-43: exact 4:3 back-projection + AA-safe super-resolution")
                                    : (Chiaki.settings.sharpenMode === "clarity"
                                        ? qsTr("Clarity1440: better 1080p to 1440p texture detail")
                                        : (Chiaki.settings.sharpenMode === "ssim"
                                            ? qsTr("SSimSR: 2-pass structural detail recovery")
                                            : (Chiaki.settings.sharpenMode === "edgedir"
                                                ? qsTr("EdgeDir: directional edge sharpening + diagonal smoothing")
                                                : qsTr("RCAS: classic edge sharpening"))))
                                overrideKey: "CHIAKI_EXP_SHARPEN_MODE"
                                value: Chiaki.settings.sharpenMode
                                defaultValue: "zerowave"
                                onResetRequested: Chiaki.settings.sharpenMode = "zerowave"
                                SegmentedControl {
                                    readonly property var modes: ["zerowave", "clarity", "ssim", "edgedir", "rcas"]
                                    width: parent.width
                                    model: ["ZeroWave", "Clarity", "SSimSR", "EdgeDir", "RCAS"]
                                    currentIndex: Math.max(0, modes.indexOf(Chiaki.settings.sharpenMode))
                                    onActivated: (i) => Chiaki.settings.sharpenMode = modes[i]
                                }
                            }

                            PanelRow {
                                visible: Chiaki.settings.videoPreset === 3
                                title: qsTr("Scaling filter")
                                wide: true
                                opacity: Chiaki.window.pictureMode === 0 ? 1 : 0.5
                                help: qsTr("Switch live between Spline16, Lanczos and EWA Sharp")
                                overrideKey: "CHIAKI_EXP_UPSCALER"
                                value: Chiaki.settings.balancedUpscaler
                                defaultValue: "spline16"
                                onResetRequested: Chiaki.settings.balancedUpscaler = "spline16"
                                SegmentedControl {
                                    readonly property var scalers: ["spline16", "lanczos", "ewa_lanczossharp"]
                                    width: parent.width
                                    model: ["Spline16", "Lanczos", "EWA Sharp"]
                                    currentIndex: Math.max(0, scalers.indexOf(Chiaki.settings.balancedUpscaler))
                                    onActivated: (i) => Chiaki.settings.balancedUpscaler = scalers[i]
                                }
                            }

                            PanelRow {
                                visible: Chiaki.settings.videoPreset === 3 || Chiaki.settings.videoPreset === 4
                                title: SettingText.title("deband")
                                opacity: Chiaki.window.pictureMode === 0 ? 1 : 0.5
                                help: Chiaki.window.pictureMode !== 0 ? qsTr("Paused in No filter / Original (%1+R)").arg(panel.mod)
                                                                       : qsTr("Smooths stripes in dark skies")
                                overrideKey: "CHIAKI_EXP_DEBAND"
                                value: Chiaki.settings.balancedDeband
                                defaultValue: true
                                onResetRequested: Chiaki.settings.balancedDeband = true
                                stepEnabled: true
                                onStepRequested: (dir) => Chiaki.settings.balancedDeband = dir > 0
                                Toggle {
                                    checked: Chiaki.settings.balancedDeband
                                    onToggled: Chiaki.settings.balancedDeband = checked
                                }
                            }

                            PanelRow {
                                title: SettingText.title("vsync")
                                help: Chiaki.window.runtimeRendererBackend === 1 ? qsTr("OpenGL: applies after a restart")
                                      : (Chiaki.caps.framePacer ? qsTr("Off is recommended: frame pacing keeps it smooth")
                                                                : qsTr("On avoids tearing; Off gives the lowest delay"))
                                applies: Chiaki.window.runtimeRendererBackend === 1 ? "restart" : ""
                                value: Chiaki.settings.vSyncEnabled
                                defaultValue: false
                                onResetRequested: Chiaki.settings.vSyncEnabled = false
                                stepEnabled: true
                                onStepRequested: (dir) => Chiaki.settings.vSyncEnabled = dir > 0
                                Toggle {
                                    checked: Chiaki.settings.vSyncEnabled
                                    onToggled: Chiaki.settings.vSyncEnabled = checked
                                }
                            }

                            PanelRow {
                                // the display refresh switch exists on Windows only (Chiaki.caps)
                                visible: Chiaki.caps.displayRefreshMatch
                                title: SettingText.title("matchRefresh")
                                help: {
                                    const hz = Chiaki.window.displayRefreshHz;
                                    if (hz <= 0)
                                        return "";
                                    return Chiaki.window.displayRefreshMatched ? qsTr("Display switched to %1 Hz").arg(hz)
                                                                               : qsTr("Display at %1 Hz").arg(hz);
                                }
                                value: Chiaki.settings.matchRefresh
                                defaultValue: true
                                onResetRequested: Chiaki.settings.matchRefresh = true
                                stepEnabled: true
                                onStepRequested: (dir) => Chiaki.settings.matchRefresh = dir > 0
                                Toggle {
                                    checked: Chiaki.settings.matchRefresh
                                    onToggled: Chiaki.settings.matchRefresh = checked
                                }
                            }

                            // Any GPU vendor (Windows); not an Intel-only feature, so not in the Intel card.
                            PanelRow {
                                visible: Chiaki.caps.frameInterpolation
                                title: qsTr("Smooth 30 → 60 fps")
                                help: qsTr("For 30 fps games; adds one frame of delay")
                                applies: "next"
                                pending: panel.isPending("smoothFrames")
                                value: Chiaki.settings.smoothFrames
                                defaultValue: false
                                onResetRequested: Chiaki.settings.smoothFrames = false
                                stepEnabled: true
                                onStepRequested: (dir) => Chiaki.settings.smoothFrames = dir > 0
                                Toggle {
                                    checked: Chiaki.settings.smoothFrames
                                    onToggled: Chiaki.settings.smoothFrames = checked
                                }
                            }
                        }

                        SettingCard {
                            title: qsTr("Intel GPU")
                            visible: Chiaki.caps.intelVpp

                            PanelRow {
                                title: qsTr("Super Resolution")
                                applies: "next"
                                pending: panel.isPending("intelVsrMode")
                                value: Chiaki.settings.intelVsrMode
                                defaultValue: 0
                                onResetRequested: Chiaki.settings.intelVsrMode = 0
                                stepEnabled: true
                                onStepRequested: (dir) => Chiaki.settings.intelVsrMode = Math.max(0, Math.min(2, Chiaki.settings.intelVsrMode + dir))
                                controlWidth: 160 * Theme.s
                                PanelCombo {
                                    model: [qsTr("Off"), qsTr("Auto"), qsTr("Always 2×")]
                                    boundIndex: Chiaki.settings.intelVsrMode
                                    onPicked: (index) => Chiaki.settings.intelVsrMode = index
                                }
                            }
                            PanelRow {
                                title: qsTr("Noise reduction")
                                applies: "next"
                                wide: true
                                pending: panel.isPending("intelDenoise")
                                valueText: Chiaki.settings.intelDenoise > 0 ? qsTr("%1 %").arg(Chiaki.settings.intelDenoise) : qsTr("Off")
                                value: Chiaki.settings.intelDenoise
                                defaultValue: 0
                                onResetRequested: Chiaki.settings.intelDenoise = 0
                                ValueSlider {
                                    from: 0
                                    to: 100
                                    stepSize: 5
                                    value: Chiaki.settings.intelDenoise
                                    onMoved: Chiaki.settings.intelDenoise = Math.round(value)
                                }
                            }
                            PanelRow {
                                title: qsTr("Sharpening")
                                applies: "next"
                                wide: true
                                pending: panel.isPending("intelSharpen")
                                valueText: Chiaki.settings.intelSharpen > 0 ? qsTr("%1 %").arg(Chiaki.settings.intelSharpen) : qsTr("Off")
                                value: Chiaki.settings.intelSharpen
                                defaultValue: 0
                                onResetRequested: Chiaki.settings.intelSharpen = 0
                                ValueSlider {
                                    from: 0
                                    to: 100
                                    stepSize: 5
                                    value: Chiaki.settings.intelSharpen
                                    onMoved: Chiaki.settings.intelSharpen = Math.round(value)
                                }
                            }
                        }
                    }
                }

                // ======== Sound ========
                SettingsPage {
                    sideMargin: Theme.space3
                    spacing: Theme.space3

                    SettingCard {
                        title: qsTr("Sound")

                        PanelRow {
                            title: SettingText.title("volume")
                            wide: true
                            valueText: qsTr("%1 %").arg(Math.round(volumeSlider.value / 128 * 100))
                            value: Chiaki.settings.audioVolume
                            defaultValue: 128
                            onResetRequested: Chiaki.settings.audioVolume = 128
                            ValueSlider {
                                id: volumeSlider
                                from: 0
                                to: 128
                                stepSize: 4
                                value: Chiaki.settings.audioVolume
                                onMoved: Chiaki.settings.audioVolume = Math.round(value)
                            }
                        }

                        PanelRow {
                            readonly property bool micOn: Chiaki.session ? !Chiaki.session.muted : false
                            enabled: Chiaki.session && Chiaki.session.connected
                            title: micOn ? qsTr("Microphone on") : qsTr("Microphone off")
                            help: qsTr("%1+M").arg(panel.mod)
                            stepEnabled: true
                            onStepRequested: (dir) => { if (Chiaki.session) Chiaki.session.muted = dir < 0; }
                            RowLayout {
                                anchors.right: parent.right
                                spacing: Theme.space2
                                Image {
                                    source: Chiaki.session && !Chiaki.session.muted ? "qrc:/icons/mic.svg" : "qrc:/icons/mic-off.svg"
                                    Layout.preferredWidth: 20 * Theme.s
                                    Layout.preferredHeight: 20 * Theme.s
                                    sourceSize: Qt.size(width, height)
                                }
                                C.CheckBox {
                                    checked: Chiaki.session ? !Chiaki.session.muted : false
                                    text: checked ? qsTr("On") : qsTr("Off")
                                    onToggled: if (Chiaki.session) Chiaki.session.muted = !checked
                                }
                            }
                        }

                        PanelRow {
                            title: SettingText.title("outputDevice")
                            applies: "next"
                            wide: true
                            pending: panel.isPending("audioOutDevice")
                            value: Chiaki.settings.audioOutDevice
                            defaultValue: ""
                            onResetRequested: Chiaki.settings.audioOutDevice = ""
                            PanelCombo {
                                id: deviceCombo
                                model: [qsTr("Automatic (%1 default)").arg(Chiaki.caps.osName)].concat(Chiaki.settings.availableAudioOutDevices)
                                boundIndex: Math.max(0, model.indexOf(Chiaki.settings.audioOutDevice))
                                onPicked: (index) => Chiaki.settings.audioOutDevice = index ? deviceCombo.model[index] : ""
                            }
                        }
                    }

                    PanelFold {
                        SettingCard {
                            title: qsTr("More sound settings")

                            PanelRow {
                                title: SettingText.title("lowLatencyAudio")
                                applies: "next"
                                pending: panel.isPending("audioLowLatency")
                                overrideKey: "CHIAKI_EXP_AUDIO_LOWLAT"
                                value: Chiaki.settings.audioLowLatency
                                defaultValue: true
                                onResetRequested: Chiaki.settings.audioLowLatency = true
                                stepEnabled: true
                                onStepRequested: (dir) => Chiaki.settings.audioLowLatency = dir > 0
                                Toggle {
                                    checked: Chiaki.settings.audioLowLatency
                                    onToggled: Chiaki.settings.audioLowLatency = checked
                                }
                            }
                        }
                    }
                }

                // ======== Controls ========
                SettingsPage {
                    id: controlsPage
                    sideMargin: Theme.space3
                    spacing: Theme.space3

                    readonly property var presetIds: ["gaming", "classic", "menu", "custom"]
                    readonly property var presetNames: [qsTr("Gaming"), qsTr("Classic"), qsTr("Menu"), qsTr("Custom")]
                    readonly property bool aimOn: Chiaki.settings.keyboardEnabled && Chiaki.settings.mouseAimEnabled
                                                  && (Chiaki.settings.kbmPreset === "gaming" || Chiaki.settings.kbmPreset === "custom")
                    property string confirmPreset: ""

                    function choosePreset(index) {
                        const id = presetIds[index];
                        const current = Chiaki.settings.kbmPreset;
                        if (id === current)
                            return;
                        if (id === "custom") {
                            // Start the custom list from what is active now.
                            const json = Chiaki.settings.kbmBindingsJson.length > 0
                                       ? Chiaki.settings.kbmBindingsJson
                                       : Chiaki.settings.kbmDefaultBindings(current);
                            Chiaki.settings.kbmPreset = "custom";
                            Chiaki.settings.kbmBindingsJson = json;
                            panel.reloadInput();
                            return;
                        }
                        if (current === "custom" && confirmPreset !== id) {
                            // Replacing custom bindings: the second press confirms.
                            confirmPreset = id;
                            confirmTimer.restart();
                            return;
                        }
                        confirmPreset = "";
                        Chiaki.settings.kbmPreset = id;
                        Chiaki.settings.kbmBindingsJson = "";
                        panel.reloadInput();
                    }
                    Timer {
                        id: confirmTimer
                        interval: 5000
                        onTriggered: controlsPage.confirmPreset = ""
                    }

                    SettingCard {
                        title: qsTr("Rumble & haptics")

                        PanelRow {
                            title: qsTr("Haptics intensity")
                            wide: true
                            valueText: Math.abs(hapticSlider.value - 1.0) < 0.01 ? qsTr("PS5 setting") : qsTr("%1 %").arg(Math.round(hapticSlider.value * 100))
                            value: Chiaki.settings.hapticOverride
                            defaultValue: 1.0
                            onResetRequested: { Chiaki.settings.hapticOverride = 1.0; panel.reloadInput(); }
                            ValueSlider {
                                id: hapticSlider
                                from: 0
                                to: 2
                                stepSize: 0.1
                                value: Chiaki.settings.hapticOverride
                                onMoved: { Chiaki.settings.hapticOverride = Math.round(value * 10) / 10; panel.reloadInput(); }
                            }
                        }
                        PanelRow {
                            title: qsTr("Touchpad: clicks only")
                            help: qsTr("Touching the touchpad sends nothing, only a real click")
                            value: Chiaki.settings.touchpadClicksOnly
                            defaultValue: true
                            onResetRequested: { Chiaki.settings.touchpadClicksOnly = true; panel.reloadInput(); }
                            stepEnabled: true
                            onStepRequested: (dir) => { Chiaki.settings.touchpadClicksOnly = dir > 0; panel.reloadInput(); }
                            Toggle {
                                checked: Chiaki.settings.touchpadClicksOnly
                                onToggled: { Chiaki.settings.touchpadClicksOnly = checked; panel.reloadInput(); }
                            }
                        }
                        PanelRow {
                            title: qsTr("Rumble strength")
                            value: Chiaki.settings.rumbleHapticsIntensity
                            defaultValue: 3
                            onResetRequested: { Chiaki.settings.rumbleHapticsIntensity = 3; panel.reloadInput(); }
                            stepEnabled: true
                            onStepRequested: (dir) => {
                                Chiaki.settings.rumbleHapticsIntensity = Math.max(0, Math.min(5, Chiaki.settings.rumbleHapticsIntensity + dir));
                                panel.reloadInput();
                            }
                            controlWidth: 150 * Theme.s
                            PanelCombo {
                                model: [qsTr("Off"), qsTr("Very weak"), qsTr("Weak"), qsTr("Normal"), qsTr("Strong"), qsTr("Very strong")]
                                boundIndex: Chiaki.settings.rumbleHapticsIntensity
                                onPicked: (index) => { Chiaki.settings.rumbleHapticsIntensity = index; panel.reloadInput(); }
                            }
                        }
                    }

                    SettingCard {
                        title: qsTr("Keyboard & mouse")
                        // key ids are only normalised on some systems; elsewhere the bindings would be wrong
                        visible: Chiaki.caps.kbmPlay

                        PanelRow {
                            title: qsTr("Play with keyboard & mouse")
                            value: Chiaki.settings.keyboardEnabled
                            defaultValue: false
                            onResetRequested: { Chiaki.settings.keyboardEnabled = false; panel.reloadInput(); }
                            stepEnabled: true
                            onStepRequested: (dir) => { Chiaki.settings.keyboardEnabled = dir > 0; panel.reloadInput(); }
                            Toggle {
                                checked: Chiaki.settings.keyboardEnabled
                                onToggled: { Chiaki.settings.keyboardEnabled = checked; panel.reloadInput(); }
                            }
                        }
                        PanelRow {
                            title: qsTr("Key preset")
                            help: controlsPage.confirmPreset.length > 0
                                  ? qsTr("Press again to replace your custom bindings with %1").arg(controlsPage.presetNames[controlsPage.presetIds.indexOf(controlsPage.confirmPreset)])
                                  : ""
                            visible: Chiaki.settings.keyboardEnabled
                            stepEnabled: true
                            onStepRequested: (dir) => {
                                const i = controlsPage.presetIds.indexOf(Chiaki.settings.kbmPreset);
                                const n = Math.max(0, Math.min(controlsPage.presetIds.length - 1, i + dir));
                                if (n !== i)
                                    controlsPage.choosePreset(n);
                            }
                            controlWidth: 150 * Theme.s
                            PanelCombo {
                                model: controlsPage.presetNames
                                boundIndex: Math.max(0, controlsPage.presetIds.indexOf(Chiaki.settings.kbmPreset))
                                onPicked: (index) => controlsPage.choosePreset(index)
                            }
                        }
                        PanelRow {
                            title: qsTr("Mouse aim")
                            help: Chiaki.settings.keyboardEnabled && !controlsPage.aimOn && Chiaki.settings.mouseAimEnabled
                                  ? qsTr("Needs the Gaming or Custom preset") : qsTr("The mouse moves the right stick")
                            visible: Chiaki.settings.keyboardEnabled && Chiaki.caps.mouseAim
                            value: Chiaki.settings.mouseAimEnabled
                            defaultValue: true
                            onResetRequested: { Chiaki.settings.mouseAimEnabled = true; panel.reloadInput(); }
                            stepEnabled: true
                            onStepRequested: (dir) => { Chiaki.settings.mouseAimEnabled = dir > 0; panel.reloadInput(); }
                            Toggle {
                                checked: Chiaki.settings.mouseAimEnabled
                                onToggled: { Chiaki.settings.mouseAimEnabled = checked; panel.reloadInput(); }
                            }
                        }
                        PanelRow {
                            title: qsTr("Sensitivity")
                            wide: true
                            visible: Chiaki.settings.keyboardEnabled && Chiaki.settings.mouseAimEnabled && Chiaki.caps.mouseAim
                            enabled: controlsPage.aimOn
                            valueText: sensSlider.value.toFixed(2)
                            value: Chiaki.settings.mouseSensitivity
                            defaultValue: 1.0
                            onResetRequested: { Chiaki.settings.mouseSensitivity = 1.0; panel.reloadInput(); }
                            ValueSlider {
                                id: sensSlider
                                from: 0.1
                                to: 10.0
                                stepSize: 0.05
                                value: Chiaki.settings.mouseSensitivity
                                onMoved: { Chiaki.settings.mouseSensitivity = Math.round(value * 100) / 100; panel.reloadInput(); }
                            }
                        }
                        PanelRow {
                            title: qsTr("Invert vertical")
                            visible: Chiaki.settings.keyboardEnabled && Chiaki.settings.mouseAimEnabled && Chiaki.caps.mouseAim
                            enabled: controlsPage.aimOn
                            value: Chiaki.settings.mouseInvertY
                            defaultValue: false
                            onResetRequested: { Chiaki.settings.mouseInvertY = false; panel.reloadInput(); }
                            stepEnabled: true
                            onStepRequested: (dir) => { Chiaki.settings.mouseInvertY = dir > 0; panel.reloadInput(); }
                            Toggle {
                                checked: Chiaki.settings.mouseInvertY
                                onToggled: { Chiaki.settings.mouseInvertY = checked; panel.reloadInput(); }
                            }
                        }
                        RowLayout {
                            visible: Chiaki.settings.keyboardEnabled
                            Layout.fillWidth: true
                            Layout.topMargin: Theme.space1
                            spacing: Theme.space2
                            ActionButton {
                                visible: Chiaki.caps.mouseAim
                                text: qsTr("Capture mouse now")
                                enabled: Chiaki.session ? (Chiaki.session.mouseAimAvailable && !Chiaki.session.mouseCaptured) : false
                                onClicked: panel.call("captureMouseAfterClose")
                            }
                            ActionButton {
                                text: qsTr("Key bindings…")
                                onClicked: panel.call("openKeyBindings")
                            }
                        }
                        InfoLabel {
                            visible: Chiaki.settings.keyboardEnabled && Chiaki.caps.mouseAim
                            text: qsTr("Left Ctrl + left Alt releases a captured mouse.")
                        }
                    }

                    PanelFold {
                        // DualSense haptics over Bluetooth exist on Windows only (Chiaki.caps)
                        visible: Chiaki.caps.btHaptics && Chiaki.settings.btHaptics
                        SettingCard {
                            title: qsTr("More controller settings")

                            PanelRow {
                                visible: Chiaki.settings.btHaptics
                                title: qsTr("Bluetooth haptics strength")
                                wide: true
                                overrideKey: "CHIAKI_EXP_BT_HAPTICS_GAIN"
                                valueText: qsTr("%1×").arg(btGainSlider.value.toFixed(1))
                                value: Chiaki.settings.btHapticsGain
                                defaultValue: 1.0
                                onResetRequested: { Chiaki.settings.btHapticsGain = 1.0; panel.reloadInput(); }
                                ValueSlider {
                                    id: btGainSlider
                                    from: 0.1
                                    to: 4.0
                                    stepSize: 0.1
                                    value: Chiaki.settings.btHapticsGain
                                    onMoved: { Chiaki.settings.btHapticsGain = Math.round(value * 10) / 10; panel.reloadInput(); }
                                }
                            }
                        }
                    }
                }

                // ======== Session ========
                SettingsPage {
                    sideMargin: Theme.space3
                    spacing: Theme.space3

                    SettingCard {
                        title: qsTr("Session")

                        ActionButton {
                            text: qsTr("Go to PS5 home screen")
                            enabled: Chiaki.session && Chiaki.session.connected
                            onClicked: panel.call("goHome")
                        }
                        PanelRow {
                            readonly property bool fullscreen: Chiaki.window.visibility === Window.FullScreen
                            title: qsTr("Fullscreen")
                            help: qsTr("F11")
                            stepEnabled: true
                            onStepRequested: (dir) => { if ((dir > 0) !== fullscreen) Chiaki.window.toggleFullscreen(); }
                            Toggle {
                                checked: Chiaki.window.visibility === Window.FullScreen
                                onToggled: Chiaki.window.toggleFullscreen()
                            }
                        }
                        PanelRow {
                            title: qsTr("Statistics")
                            help: qsTr("F2 cycles off / compact / detailed")
                            wide: true
                            value: Chiaki.settings.statsLevel
                            defaultValue: 0
                            onResetRequested: Chiaki.settings.statsLevel = 0
                            SegmentedControl {
                                width: parent.width
                                model: [qsTr("Off"), qsTr("Compact"), qsTr("Detailed")]
                                currentIndex: Chiaki.settings.statsLevel
                                onActivated: (i) => Chiaki.settings.statsLevel = i
                            }
                        }
                        // "Show hints at stream start" lives in Settings > Picture only.
                    }

                    SettingCard {
                        title: qsTr("Disconnect")

                        ActionButton {
                            text: qsTr("Disconnect")
                            onClicked: panel.call("disconnect", false)
                        }
                        ActionButton {
                            kind: "danger"
                            text: qsTr("Disconnect and put PS5 in rest mode")
                            onClicked: panel.call("disconnect", true)
                        }
                    }

                    PanelFold {
                        label: qsTr("Shortcuts")
                        SettingCard {
                            title: ""

                            GridLayout {
                                Layout.fillWidth: true
                                Layout.leftMargin: Theme.space3
                                Layout.rightMargin: Theme.space3
                                columns: 2
                                columnSpacing: Theme.space4
                                rowSpacing: Theme.space1

                                Repeater {
                                    // flat list: key, description, key, description ...
                                    model: {
                                        const m = panel.mod;
                                        const list = [
                                            "F1 / " + m + "+O", qsTr("This menu"),
                                            "F2", qsTr("Statistics"),
                                            "F11", qsTr("Fullscreen"),
                                            m + "+S", qsTr("Stretch"),
                                            m + "+Z", qsTr("Zoom"),
                                            m + "+R", qsTr("Filters: normal / none / 1:1"),
                                            m + "+M", qsTr("Microphone")
                                        ];
                                        // the quit shortcut is not handled on macOS (Cmd+Q is the system's)
                                        if (Chiaki.caps.os !== "osx")
                                            list.push(m + "+Q", qsTr("Quit"));
                                        if (Chiaki.caps.kbmPlay && Chiaki.caps.mouseAim)
                                            list.push(qsTr("Left Ctrl + left Alt"), qsTr("Release the mouse"));
                                        const chord = Chiaki.settings.stringForStreamMenuShortcut();
                                        if (chord)
                                            list.splice(2, 0, chord, qsTr("This menu (controller)"));
                                        return list;
                                    }
                                    delegate: Label {
                                        required property var modelData
                                        required property int index
                                        readonly property bool isKey: index % 2 === 0
                                        Layout.fillWidth: !isKey
                                        text: modelData
                                        font.pixelSize: Theme.fontSmall
                                        font.weight: isKey ? Theme.weightSemibold : Theme.weightRegular
                                        color: isKey ? Theme.text : Theme.textSubtle
                                        wrapMode: isKey ? Text.NoWrap : Text.WordWrap
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ---- footer ----
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.cardBorder
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: Theme.space3
                spacing: Theme.space2

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: panel.pendingNames.length > 0 && Chiaki.session !== null
                    spacing: Theme.space1
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Applies after reconnecting: %1").arg(panel.pendingNames.join(", "))
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textSubtle
                        wrapMode: Text.WordWrap
                    }
                    AppButton {
                        id: reconnectButton
                        Layout.fillWidth: true
                        kind: "primary"
                        text: qsTr("Reconnect to apply")
                        enabled: !Chiaki.reconnecting && Chiaki.session && Chiaki.session.connected
                        onClicked: panel.call("reconnectToApply")
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Theme.space4
                    visible: true // GlyphHint shows keycaps (Esc, Enter, PgUp/PgDn) after keyboard input
                    GlyphHint { action: "back"; label: qsTr("Close") }
                    GlyphHint { action: "confirm"; label: qsTr("Select") }
                    Row {
                        spacing: 2
                        GlyphHint { action: "l1" }
                        GlyphHint { action: "r1"; label: qsTr("Tabs") }
                    }
                }
            }
        }
    }
}
