import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"
import "../ui/StreamProfiles.js" as StreamProfiles
import "../ui/SettingText.js" as SettingText
import "../ui/AbrText.js" as AbrText
import "../ui/SystemAdvice.js" as SystemAdvice
import "../controls" as C

// Settings > Stream: Home and Away each have their own stream profile, frame rate, maximum bitrate,
// codec, resolution and adaptive bitrate. "Settings for" chooses which place the rows edit (kept in
// the dialog as shell.editLocation). Home = the PS5 is found on your own network; Away = internet / PSN.
// Shown by default: Settings for, Stream profile, Frame rate, Maximum bitrate, Adaptive bitrate, Choose Home or Away and When you disconnect.
// Codec, resolution, Copy, the Wi-Fi warning, sleep and PS4
// live in the folded ExpertSection (search unfolds it; rowIds are unchanged).
SettingsPage {
    id: page
    property Item shell: null

    // "home" | "away": the place the rows below edit
    property string localLocation: Chiaki.settings.lastLocation === "home" ? "home" : "away"
    readonly property string loc: shell && shell.editLocation ? shell.editLocation : localLocation
    readonly property bool home: loc === "home"
    readonly property string otherLoc: home ? "away" : "home"
    function setLoc(l) {
        if (shell)
            shell.editLocation = l;
        else
            localLocation = l;
    }

    readonly property var keys: StreamProfiles.keys(loc)
    readonly property var vals: StreamProfiles.values(Chiaki.settings, loc)
    readonly property string profileBase: StreamProfiles.base(Chiaki.settings, loc)
    readonly property bool custom: StreamProfiles.isCustom(Chiaki.settings, loc)
    // Values of the profile this place is based on: the pills, defaults and reset arrows follow the chosen
    // profile, so a place on "30 fps games" or "Weak connection" does not look wrongly set.
    readonly property var recommended: StreamProfiles.profileValues(profileBase, loc)
    readonly property string profileSource: StreamProfiles.profileLabel(profileBase)
    readonly property bool openGl: Chiaki.settings.rendererBackend === 1
    // Per-PC recommendations (GPU, display, Wi-Fi or wired): SystemAdvice.js, Chiaki.systemInfo.
    readonly property var sys: Chiaki.systemInfo
    readonly property var profileAdvice: SystemAdvice.streamProfile(sys, loc)
    readonly property var pcPlan: SystemAdvice.plan(sys, {
        videoPreset: Chiaki.settings.videoPreset,
        rendererBackend: Chiaki.settings.rendererBackend,
        decoder: Chiaki.settings.decoder,
        d3d11VkBridge: Chiaki.caps.d3d11Bridge ? Chiaki.settings.d3d11VkBridge : undefined,
        vulkanDecodeMode: Chiaki.settings.intelGpu ? Chiaki.settings.vulkanDecodeMode : undefined,
        matchRefresh: Chiaki.caps.displayRefreshMatch ? Chiaki.settings.matchRefresh : undefined,
        homeProfile: StreamProfiles.isCustom(Chiaki.settings, "home") ? "custom" : StreamProfiles.base(Chiaki.settings, "home"),
        awayProfile: StreamProfiles.isCustom(Chiaki.settings, "away") ? "custom" : StreamProfiles.base(Chiaki.settings, "away")
    })
    Component.onCompleted: Chiaki.refreshSystemInfo()
    function applyPcPlan() {
        let restart = false;
        for (const c of page.pcPlan) {
            switch (c.key) {
            case "videoPreset":
                Chiaki.settings.videoPreset = c.value;
                Chiaki.window.videoPreset = c.value === 0 ? ChiakiWindow.VideoPreset.Fast
                    : (c.value === 4 ? ChiakiWindow.VideoPreset.HighQualityAdvancedSpatial
                                     : ChiakiWindow.VideoPreset.HighQualitySpatial);
                break;
            case "rendererBackend": Chiaki.settings.rendererBackend = c.value; restart = true; break;
            case "decoder": Chiaki.settings.decoder = c.value; break;
            case "d3d11VkBridge": Chiaki.settings.d3d11VkBridge = c.value; break;
            case "vulkanDecodeMode": Chiaki.settings.vulkanDecodeMode = c.value; break;
            case "matchRefresh": Chiaki.settings.matchRefresh = c.value; break;
            case "homeProfile": StreamProfiles.apply(Chiaki.settings, c.value, "home"); break;
            case "awayProfile": StreamProfiles.apply(Chiaki.settings, c.value, "away"); break;
            }
        }
        if (restart && page.shell)
            page.shell.confirmRestart(qsTr("The app switches to the Vulkan renderer after a restart."));
    }
    readonly property bool hasPs4Host: {
        const hosts = Chiaki.settings.registeredHosts;
        for (let i = 0; i < hosts.length; ++i) {
            if (!hosts[i].ps5)
                return true;
        }
        return false;
    }
    readonly property bool ps4Visible: Chiaki.settings.showPs4Settings || hasPs4Host
    readonly property bool noticeVisible: !Chiaki.settings.homeAwayNoticeShown
        && (StreamProfiles.isCustom(Chiaki.settings, "home") || StreamProfiles.isCustom(Chiaki.settings, "away"))

    function setValue(what, v) {
        Chiaki.settings[keys[what]] = v;
    }
    function placeLong(l) {
        return l === "home" ? qsTr("Home") : qsTr("Away");
    }
    function lastStreamText() {
        const last = Chiaki.settings.lastLocation;
        if (last !== "home" && last !== "away")
            return qsTr("No stream yet.");
        const t = new Date(Chiaki.settings.lastLocationTime);
        const when = isNaN(t.getTime()) ? "" : " " + qsTr("on %1").arg(Qt.formatDateTime(t, "d MMM HH:mm"));
        return last === "home" ? qsTr("Your last stream used Home%1.").arg(when)
                               : qsTr("Your last stream used Away (internet / Tailscale / PSN)%1.").arg(when);
    }
    // Bitrate the PS5 uses when the stored bitrate is 0 ("automatic"), per resolution preset.
    function autoMbps(resolution) {
        switch (resolution) {
        case 1: return 2;
        case 2: return 6;
        case 3: return 10;
        default: return 15;
        }
    }
    function bitrateNote(kbps) {
        if (StreamProfiles.bitrateSteps.indexOf(kbps) >= 0)
            return "";
        if (kbps <= 0)
            return qsTr("Currently Automatic (%1 Mbps at %2); pick a value to set a maximum.")
                .arg(autoMbps(page.vals.resolution)).arg(StreamProfiles.resolutionName(page.vals.resolution));
        if (kbps > 120000)
            return qsTr("Currently %1 Mbps (above the usual range).").arg(StreamProfiles.mbps(kbps));
        return qsTr("Currently %1 Mbps (set outside the app).").arg(StreamProfiles.mbps(kbps));
    }

    // ---- PS4 values for the selected place ----
    readonly property int resolutionPs4: home ? Chiaki.settings.resolutionLocalPS4 : Chiaki.settings.resolutionRemotePS4
    readonly property int fpsPs4: home ? Chiaki.settings.fpsLocalPS4 : Chiaki.settings.fpsRemotePS4
    readonly property int bitratePs4: home ? Chiaki.settings.bitrateLocalPS4 : Chiaki.settings.bitrateRemotePS4
    function setResolutionPs4(v) {
        if (home)
            Chiaki.settings.resolutionLocalPS4 = v;
        else
            Chiaki.settings.resolutionRemotePS4 = v;
    }
    function setFpsPs4(v) {
        if (home)
            Chiaki.settings.fpsLocalPS4 = v;
        else
            Chiaki.settings.fpsRemotePS4 = v;
    }
    function setBitratePs4(kbps) {
        if (home)
            Chiaki.settings.bitrateLocalPS4 = kbps;
        else
            Chiaki.settings.bitrateRemotePS4 = kbps;
    }
    function bitrateText(kbps, res) {
        return kbps > 0 ? qsTr("%1 Mbps").arg(Math.round(kbps / 1000))
                        : qsTr("Automatic (%1 Mbps at %2)").arg(autoMbps(res)).arg(StreamProfiles.resolutionName(res));
    }

    // Slider with its value shown to the right (keyboard / D-pad: Left/Right change it).
    component ValueSlider: RowLayout {
        id: vs
        property real from: 0
        property real to: 100
        property real stepSize: 1
        property real value: 0
        property string valueText: ""
        // false when placed inside another layout (that layout sizes it through Layout.fillWidth)
        property bool fillParent: true
        signal moved(real value)
        width: fillParent && parent ? parent.width : implicitWidth
        spacing: Theme.space3
        C.Slider {
            Layout.fillWidth: true
            from: vs.from
            to: vs.to
            stepSize: vs.stepSize
            snapMode: Slider.SnapAlways
            value: vs.value
            onMoved: vs.moved(value)
        }
        Label {
            Layout.preferredWidth: 96 * Theme.s
            horizontalAlignment: Text.AlignRight
            text: vs.valueText
            color: vs.enabled ? Theme.text : Theme.textDisabled
            font.pixelSize: Theme.fontBody
            elide: Text.ElideRight
        }
    }
    component Toggle: C.CheckBox {
        anchors.right: parent ? parent.right : undefined
        text: checked ? qsTr("On") : qsTr("Off")
    }

    // ---------------- One-time notice after the Home / Away migration ----------------
    SettingCard {
        visible: page.noticeVisible
        title: qsTr("Your earlier settings were kept")

        SettingRow {
            rowId: "homeAwayNotice"
            title: qsTr("Your earlier stream settings were kept. Switch to the ready-made profile they are closest to?")
            help: qsTr("Home: %1").arg(StreamProfiles.customText(Chiaki.settings, "home") || StreamProfiles.summary(Chiaki.settings, "home")) + "\n"
                + qsTr("Away: %1").arg(StreamProfiles.customText(Chiaki.settings, "away") || StreamProfiles.summary(Chiaki.settings, "away"))
            controlWidth: 0
        }
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.bottomMargin: Theme.space2
            spacing: Theme.space2
            AppButton {
                kind: "secondary"
                visible: StreamProfiles.isCustom(Chiaki.settings, "home")
                text: qsTr("Use %1 for Home").arg(StreamProfiles.profileLabel(StreamProfiles.base(Chiaki.settings, "home")))
                onClicked: {
                    StreamProfiles.apply(Chiaki.settings, StreamProfiles.base(Chiaki.settings, "home"), "home");
                    Chiaki.settings.homeAwayNoticeShown = true;
                }
            }
            AppButton {
                kind: "secondary"
                visible: StreamProfiles.isCustom(Chiaki.settings, "away")
                text: qsTr("Use %1 for Away").arg(StreamProfiles.profileLabel(StreamProfiles.base(Chiaki.settings, "away")))
                onClicked: {
                    StreamProfiles.apply(Chiaki.settings, StreamProfiles.base(Chiaki.settings, "away"), "away");
                    Chiaki.settings.homeAwayNoticeShown = true;
                }
            }
            AppButton {
                kind: "tertiary"
                text: qsTr("Keep mine")
                onClicked: Chiaki.settings.homeAwayNoticeShown = true
            }
        }
    }

    // ---------------- This PC: what was detected and one button for its recommendations ----------------
    SettingCard {
        title: qsTr("This PC")

        SettingRow {
            rowId: "thisPc"
            title: SystemAdvice.summary(page.sys) || qsTr("This PC")
            help: page.pcPlan.length > 0
                ? qsTr("Some settings differ from what suits this PC's GPU, display and network:")
                : qsTr("Your settings match what suits this PC's GPU, display and network.")
            note: page.pcPlan.map((c) => "• " + c.label).join("\n")
            noteColor: Theme.textSubtle
            controlWidth: 300 * Theme.s
            AppButton {
                anchors.right: parent.right
                visible: page.pcPlan.length > 0
                kind: "primary"
                text: qsTr("Use recommended for this PC")
                onClicked: page.applyPcPlan()
            }
        }
    }

    // ---------------- Stream (the few rows a player needs) ----------------
    SettingCard {
        title: qsTr("Stream")
        location: page.loc

        SettingRow {
            rowId: "locationMode"
            title: qsTr("Choose Home or Away")
            help: qsTr("Automatic uses Home for local play and Away for internet or Tailscale. Choose Always Away if your VPN is detected as Home.")
            applies: "next"
            value: Chiaki.settings.locationMode
            defaultValue: 0
            defaultText: qsTr("Automatic")
            recommendedValue: 0
            recommendedText: qsTr("Automatic")
            onResetRequested: Chiaki.settings.locationMode = 0
            C.ComboBox {
                width: parent.width
                model: [qsTr("Automatic"), qsTr("Always Home"), qsTr("Always Away")]
                currentIndex: Chiaki.settings.locationMode
                onActivated: (index) => Chiaki.settings.locationMode = index
            }
        }

        SettingRow {
            rowId: "settingsFor"
            title: qsTr("Settings for")
            help: qsTr("Select which settings to edit. Choose Home or Away controls which settings are used when you connect.")
            note: page.lastStreamText()
            controlWidth: 400 * Theme.s
            SegmentedControl {
                width: parent.width
                model: [qsTr("Home network"), qsTr("Away (internet)")]
                currentIndex: page.home ? 0 : 1
                onActivated: (i) => page.setLoc(i === 0 ? "home" : "away")
            }
        }

        SettingRow {
            rowId: "streamProfile"
            title: SettingText.title("streamProfile")
            help: SettingText.help("streamProfile")
            note: StreamProfiles.explain(Chiaki.settings, page.loc)
            noteColor: page.custom ? Theme.warning : Theme.textSubtle
            location: page.loc
            applies: "next"
            value: page.custom ? "custom" : page.profileBase
            recommendedValue: page.profileAdvice.value
            recommendedText: page.profileAdvice.text
            recommendedReason: page.profileAdvice.reason
            controlWidth: 480 * Theme.s
            ColumnLayout {
                width: parent.width
                spacing: Theme.space2
                SegmentedControl {
                    Layout.fillWidth: true
                    model: [StreamProfiles.profileLabel("recommended"), StreamProfiles.profileLabel("fps30"),
                            StreamProfiles.profileLabel("stable")]
                    currentIndex: page.custom ? -1 : StreamProfiles.names.indexOf(page.profileBase)
                    outlinedIndex: page.custom ? StreamProfiles.names.indexOf(page.profileBase) : -1
                    onActivated: (i) => StreamProfiles.apply(Chiaki.settings, StreamProfiles.names[i], page.loc)
                }
                AppButton {
                    Layout.alignment: Qt.AlignRight
                    visible: page.custom
                    kind: "secondary"
                    text: qsTr("Reset to %1").arg(StreamProfiles.profileLabel(page.profileBase))
                    onClicked: StreamProfiles.apply(Chiaki.settings, page.profileBase, page.loc)
                }
            }
        }

        SettingRow {
            rowId: "fps"
            title: SettingText.title("fps")
            help: SettingText.help("fps")
            location: page.loc
            applies: "next"
            value: page.vals.fps
            defaultValue: page.recommended.fps
            defaultText: page.recommended.fps + " fps"
            recommendedValue: page.recommended.fps
            recommendedText: qsTr("%1 fps").arg(page.recommended.fps)
            recommendedSource: page.profileSource
            onResetRequested: page.setValue("fps", page.recommended.fps)
            SegmentedControl {
                width: parent.width
                model: [qsTr("30 fps"), qsTr("60 fps")]
                currentIndex: page.vals.fps >= 60 ? 1 : 0
                onActivated: (i) => page.setValue("fps", i === 1 ? 60 : 30)
            }
        }

        SettingRow {
            rowId: "bitrate"
            title: SettingText.title("bitrate")
            help: SettingText.help("bitrate")
            note: page.bitrateNote(page.vals.kbps)
            location: page.loc
            applies: "next"
            value: page.vals.kbps
            defaultValue: page.recommended.kbps
            defaultText: StreamProfiles.mbpsText(page.recommended.kbps)
            recommendedValue: page.recommended.kbps
            recommendedText: StreamProfiles.mbpsText(page.recommended.kbps)
            recommendedSource: page.profileSource
            controlWidth: 480 * Theme.s
            onResetRequested: page.setValue("kbps", page.recommended.kbps)
            SegmentedControl {
                width: parent.width
                model: StreamProfiles.bitrateSteps.map((k) => String(StreamProfiles.mbps(k)))
                currentIndex: StreamProfiles.bitrateSteps.indexOf(page.vals.kbps)
                startIndex: StreamProfiles.nearestStep(page.vals.kbps)
                onActivated: (i) => page.setValue("kbps", StreamProfiles.bitrateSteps[i])
            }
        }

        SettingRow {
            rowId: "autoBitrate"
            title: SettingText.title("autoBitrate")
            help: SettingText.help("autoBitrate")
            note: AbrText.status(Chiaki.settings, page.loc)
            location: page.loc
            applies: "next"
            value: page.vals.abr
            defaultValue: page.recommended.abr
            defaultText: page.recommended.abr ? qsTr("On") : qsTr("Off")
            recommendedValue: page.recommended.abr
            recommendedText: page.recommended.abr ? qsTr("On") : qsTr("Off")
            recommendedSource: page.profileSource
            controlWidth: 360 * Theme.s
            onResetRequested: page.setValue("abr", page.recommended.abr)
            RowLayout {
                anchors.right: parent.right
                spacing: Theme.space3
                AppButton {
                    visible: AbrText.hasStored(Chiaki.settings, page.loc)
                    kind: "tertiary"
                    text: qsTr("Forget")
                    onClicked: Chiaki.settings.forgetAdaptiveBitrate(page.loc)
                }
                C.CheckBox {
                    text: checked ? qsTr("On") : qsTr("Off")
                    checked: page.vals.abr
                    onToggled: page.setValue("abr", checked)
                }
            }
        }
    }

    // ---------------- General ----------------
    SettingCard {
        title: qsTr("General")

        SettingRow {
            rowId: "disconnectAction"
            title: qsTr("When you disconnect")
            help: qsTr("What happens to the PS5 when you end a stream.")
            value: Chiaki.settings.disconnectAction
            defaultValue: 2
            defaultText: qsTr("Ask every time")
            recommendedValue: 2
            recommendedText: qsTr("Ask")
            onResetRequested: Chiaki.settings.disconnectAction = 2
            C.ComboBox {
                width: parent.width
                model: [qsTr("Leave the PS5 on"), qsTr("Put the PS5 in rest mode"), qsTr("Ask every time")]
                currentIndex: Chiaki.settings.disconnectAction
                onActivated: (index) => Chiaki.settings.disconnectAction = index
            }
        }
    }

    // ---------------- Advanced (folded; search unfolds it) ----------------
    ExpertSection {
        // The rest of a place's setup; the stream profile normally sets these.
        SettingCard {
            title: qsTr("Customize stream")
            location: page.loc

            SettingRow {
                rowId: "codec"
                title: SettingText.title("codec")
                help: SettingText.help("codec")
                    + (page.openGl ? " " + qsTr("HDR is not available with the OpenGL renderer (Advanced).") : "")
                note: page.vals.codec === 0
                    ? (Chiaki.caps.intelVpp
                       ? qsTr("Needs far more bits than H.265 for the same picture and decodes through Direct3D 11 on Intel; use only for troubleshooting.")
                       : qsTr("Needs far more bits than H.265 for the same picture; use only for troubleshooting."))
                    : (page.vals.codec === 2 ? qsTr("H.265 HDR needs an HDR display with HDR turned on in %1.").arg(Chiaki.caps.osName) : "")
                noteColor: page.vals.codec === 0 ? Theme.warning : Theme.textSubtle
                location: page.loc
                applies: "next"
                value: page.vals.codec
                defaultValue: page.recommended.codec
                defaultText: StreamProfiles.codecName(page.recommended.codec)
                recommendedValue: page.recommended.codec
                recommendedText: StreamProfiles.codecName(page.recommended.codec)
                recommendedSource: page.profileSource
                onResetRequested: page.setValue("codec", page.recommended.codec)
                SegmentedControl {
                    width: parent.width
                    model: ["H.264", "H.265", qsTr("H.265 HDR")]
                    disabledIndices: page.openGl ? [2] : []
                    currentIndex: page.vals.codec
                    onActivated: (i) => page.setValue("codec", i)
                }
            }

            SettingRow {
                rowId: "resolution"
                title: qsTr("Resolution")
                help: qsTr("1080p is the highest the PS5 streams; use 720p only on very slow connections.")
                note: page.vals.resolution !== 3 && page.vals.resolution !== 4
                    ? qsTr("Currently %1.").arg(StreamProfiles.resolutionName(page.vals.resolution)) : ""
                location: page.loc
                applies: "next"
                value: page.vals.resolution
                defaultValue: page.recommended.resolution
                defaultText: StreamProfiles.resolutionName(page.recommended.resolution)
                recommendedValue: page.recommended.resolution
                recommendedText: StreamProfiles.resolutionName(page.recommended.resolution)
                recommendedSource: page.profileSource
                onResetRequested: page.setValue("resolution", page.recommended.resolution)
                SegmentedControl {
                    width: parent.width
                    model: ["720p", "1080p"]
                    currentIndex: page.vals.resolution === 4 ? 1 : (page.vals.resolution === 3 ? 0 : -1)
                    startIndex: page.vals.resolution > 4 ? 1 : 0
                    onActivated: (i) => page.setValue("resolution", i === 1 ? 4 : 3)
                }
            }
        }

        // ---- Home and Away ----
        SettingCard {
            title: qsTr("Home and Away")

            SettingRow {
                rowId: "copyLocation"
                title: page.home ? qsTr("Copy to Away") : qsTr("Copy to Home")
                help: page.custom ? qsTr("Copies all five customized stream settings to %1.").arg(page.placeLong(page.otherLoc))
                                  : qsTr("Applies the same profile with the bitrate and adaptive settings for %1.").arg(page.placeLong(page.otherLoc))
                note: StreamProfiles.placeName(page.otherLoc) + ": " + StreamProfiles.summary(Chiaki.settings, page.otherLoc)
                AppButton {
                    anchors.right: parent.right
                    kind: "secondary"
                    text: page.home ? qsTr("Copy these settings to Away") : qsTr("Copy these settings to Home")
                    onClicked: StreamProfiles.copy(Chiaki.settings, page.loc, page.otherLoc)
                }
            }
        }

        // ---- Warnings and sleep ----
        SettingCard {
            title: qsTr("More")

            SettingRow {
                rowId: "wifiDroppedNotif"
                title: qsTr("Weak Wi-Fi warning")
                help: qsTr("Shows a warning when this much of the stream is being lost, a sign of weak Wi-Fi.")
                applies: "next"
                value: Chiaki.settings.wifiDroppedNotif
                defaultValue: 3
                defaultText: "3 %"
                recommendedValue: 3
                recommendedText: "3 %"
                onResetRequested: Chiaki.settings.wifiDroppedNotif = 3
                ValueSlider {
                    from: 0
                    to: 100
                    stepSize: 1
                    value: Chiaki.settings.wifiDroppedNotif
                    valueText: value > 0 ? qsTr("≥ %1 %").arg(Math.round(value)) : qsTr("Off")
                    onMoved: (v) => Chiaki.settings.wifiDroppedNotif = Math.round(v)
                }
            }

            SettingRow {
                rowId: "suspendAction"
                title: qsTr("When %1 goes to sleep").arg(Chiaki.caps.deviceNoun)
                help: qsTr("Whether to put the PS5 in rest mode when %1 sleeps.").arg(Chiaki.caps.deviceNoun)
                value: Chiaki.settings.suspendAction
                defaultValue: 0
                defaultText: qsTr("Leave the PS5 on")
                recommendedValue: 0
                recommendedText: qsTr("Leave on")
                onResetRequested: Chiaki.settings.suspendAction = 0
                C.ComboBox {
                    width: parent.width
                    model: [qsTr("Leave the PS5 on"), qsTr("Put the PS5 in rest mode")]
                    currentIndex: Chiaki.settings.suspendAction
                    onActivated: (index) => Chiaki.settings.suspendAction = index
                }
            }
        }

        // PS4 (only with a PS4 registered or when asked for); follows "Settings for", no profiles.
        SettingCard {
            title: qsTr("PS4")
            location: page.loc
            visible: page.ps4Visible

            SettingRow {
                rowId: "resolutionPs4"
                title: qsTr("PS4 resolution")
                help: qsTr("1080p needs a PS4 Pro.")
                location: page.loc
                applies: "next"
                value: page.resolutionPs4
                defaultValue: 3
                defaultText: "720p"
                onResetRequested: page.setResolutionPs4(3)
                C.ComboBox {
                    width: parent.width
                    model: ["360p", "540p", "720p", qsTr("1080p (PS4 Pro)")]
                    currentIndex: page.resolutionPs4 - 1
                    onActivated: (index) => page.setResolutionPs4(index + 1)
                }
            }

            SettingRow {
                rowId: "fpsPs4"
                title: qsTr("PS4 frame rate")
                location: page.loc
                applies: "next"
                value: page.fpsPs4
                defaultValue: 60
                defaultText: "60 fps"
                onResetRequested: page.setFpsPs4(60)
                SegmentedControl {
                    width: parent.width
                    model: [qsTr("30 fps"), qsTr("60 fps")]
                    currentIndex: page.fpsPs4 >= 60 ? 1 : 0
                    onActivated: (i) => page.setFpsPs4(i === 1 ? 60 : 30)
                }
            }

            SettingRow {
                rowId: "bitratePs4"
                title: qsTr("PS4 bitrate")
                location: page.loc
                applies: "next"
                value: page.bitratePs4
                defaultValue: 0
                defaultText: page.bitrateText(0, page.resolutionPs4)
                controlWidth: 420 * Theme.s
                onResetRequested: page.setBitratePs4(0)
                RowLayout {
                    width: parent.width
                    spacing: Theme.space3
                    C.CheckBox {
                        text: qsTr("Auto")
                        checked: page.bitratePs4 === 0
                        onToggled: page.setBitratePs4(checked ? 0 : page.autoMbps(page.resolutionPs4) * 1000)
                    }
                    ValueSlider {
                        fillParent: false
                        Layout.fillWidth: true
                        enabled: page.bitratePs4 > 0
                        from: 2
                        to: 100
                        stepSize: 1
                        value: page.bitratePs4 > 0 ? page.bitratePs4 / 1000 : page.autoMbps(page.resolutionPs4)
                        valueText: qsTr("%1 Mbps").arg(Math.round(value))
                        onMoved: (v) => page.setBitratePs4(Math.round(v) * 1000)
                    }
                }
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
