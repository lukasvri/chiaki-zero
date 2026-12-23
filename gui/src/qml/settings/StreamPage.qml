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
// A player only needs the profile. What a profile sets, the Wi-Fi warning, sleep and PS4 are in the
// folded ExpertSection (search unfolds it).
SettingsPage {
    id: page
    property Item shell: null

    // "home" | "away": the place the rows below edit
    property string localLocation: Chiaki.settings.lastLocation === "home" ? "home" : "away"
    readonly property string loc: shell && shell.editLocation ? shell.editLocation : localLocation
    readonly property bool home: loc === "home"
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
        useZeroCopy: Chiaki.settings.useZeroCopy,
        matchRefresh: Chiaki.caps.displayRefreshMatch ? Chiaki.settings.matchRefresh : undefined,
        homeProfile: StreamProfiles.isCustom(Chiaki.settings, "home") ? "custom" : StreamProfiles.base(Chiaki.settings, "home"),
        awayProfile: StreamProfiles.isCustom(Chiaki.settings, "away") ? "custom" : StreamProfiles.base(Chiaki.settings, "away")
    })
    Component.onCompleted: Chiaki.refreshSystemInfo()
    function applyPcPlan() {
        for (const c of page.pcPlan) {
            switch (c.key) {
            case "useZeroCopy": Chiaki.settings.useZeroCopy = c.value; break;
            case "matchRefresh": Chiaki.settings.matchRefresh = c.value; break;
            case "homeProfile": StreamProfiles.apply(Chiaki.settings, c.value, "home"); break;
            case "awayProfile": StreamProfiles.apply(Chiaki.settings, c.value, "away"); break;
            }
        }
    }
    readonly property bool hasPs4Host: {
        const hosts = Chiaki.settings.registeredHosts;
        for (let i = 0; i < hosts.length; ++i) {
            if (!hosts[i].ps5)
                return true;
        }
        return false;
    }

    function setValue(what, v) {
        Chiaki.settings[keys[what]] = v;
    }
    function lastStreamText() {
        const last = Chiaki.settings.lastLocation;
        if (last !== "home" && last !== "away")
            return qsTr("No stream yet.");
        const t = new Date(Chiaki.settings.lastLocationTime);
        const when = isNaN(t.getTime()) ? "" : " " + qsTr("on %1").arg(Qt.formatDateTime(t, "d MMM HH:mm"));
        return last === "home" ? qsTr("Your last stream used Home%1.").arg(when)
                               : qsTr("Your last stream used Away (over the internet)%1.").arg(when);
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
    function setResolutionPs4(v) {
        if (home)
            Chiaki.settings.resolutionLocalPS4 = v;
        else
            Chiaki.settings.resolutionRemotePS4 = v;
    }

    component Toggle: C.CheckBox {
        anchors.right: parent ? parent.right : undefined
        text: checked ? qsTr("On") : qsTr("Off")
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

    // ---------------- Stream ----------------
    SettingCard {
        title: qsTr("Stream")
        location: page.loc

        SettingRow {
            rowId: "locationMode"
            title: qsTr("Choose Home or Away")
            help: qsTr("Automatic uses Home on your own network and Away over the internet. Choose Always Away if you play through a VPN that is taken for Home.")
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
            // No PC advice on "30 fps games": that profile is picked for a game, not for the PC.
            recommendedValue: page.profileBase === "fps30" ? undefined : page.profileAdvice.value
            recommendedText: page.profileBase === "fps30" ? "" : page.profileAdvice.text
            recommendedReason: page.profileBase === "fps30" ? "" : page.profileAdvice.reason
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
                        text: AbrText.forgetText(Chiaki.settings, page.loc)
                        onClicked: Chiaki.settings.forgetAdaptiveBitrate(page.loc)
                    }
                    C.CheckBox {
                        text: checked ? qsTr("On") : qsTr("Off")
                        checked: page.vals.abr
                        onToggled: page.setValue("abr", checked)
                    }
                }
            }

            SettingRow {
                rowId: "codec"
                title: SettingText.title("codec")
                help: SettingText.help("codec")
                    + (page.openGl ? " " + qsTr("HDR needs the default Vulkan graphics mode (see Advanced).") : "")
                note: page.vals.codec === 0
                    ? qsTr("Older video format that needs much more internet speed for the same picture. Use only if H.265 has issues.")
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

        // ---- Warnings and sleep ----
        SettingCard {
            title: qsTr("More")

            SettingRow {
                rowId: "wifiDroppedNotif"
                title: qsTr("Weak Wi-Fi warning")
                help: qsTr("Shows a warning over the picture when more than 3 % of the stream is lost.")
                applies: "live"
                value: Chiaki.settings.wifiDroppedNotif > 0
                defaultValue: true
                defaultText: qsTr("On")
                recommendedValue: true
                recommendedText: qsTr("On")
                onResetRequested: Chiaki.settings.wifiDroppedNotif = 3
                Toggle {
                    checked: Chiaki.settings.wifiDroppedNotif > 0
                    onToggled: Chiaki.settings.wifiDroppedNotif = checked ? 3 : 0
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

        // PS4 (only with a PS4 registered); follows "Settings for", no profiles.
        SettingCard {
            title: qsTr("PS4")
            location: page.loc
            visible: page.hasPs4Host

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
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
