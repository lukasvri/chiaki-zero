import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"
import "../ui/StreamProfiles.js" as StreamProfiles
import "../controls" as C

// Settings > About: version and licence, log folder and restore defaults; verbose logging, user
// settings sets and export / import are in the "advanced" fold.
SettingsPage {
    id: page
    property Item shell: null

    readonly property string profileName: Chiaki.settings.currentProfile ? Chiaki.settings.currentProfile : qsTr("default")

    // Defaults written by "Restore all defaults" (through the Q_PROPERTY setters). Not touched:
    // PSN sign-in, registered / hidden consoles, auto-connect console, user profiles, keyboard and
    // controller mappings and the welcome-screen state.
    readonly property var defaults: ({
        // Stream (Home = Local, Away = Remote; both on the Recommended profile)
        locationMode: 0,
        resolutionLocalPS4: 3, resolutionRemotePS4: 3,
        disconnectAction: 2, suspendAction: 0,
        // Picture
        pictureFilters: true, upscaleSharpness: Chiaki.settings.upscaleSharpnessDefault, // constant in gui/src/settings.cpp
        windowType: 1, sZoomFactor: -1, vSyncEnabled: false, matchRefresh: true, statsLevel: 0, displayTargetPeak: 0,
        // Sound
        audioOutDevice: "", audioInDevice: "", audioVolume: 128, audioLowLatency: true,
        startMicUnmuted: false, speechProcessing: false,
        // Controller
        vibrationStrength: 100, touchpadClicksOnly: true, btHaptics: true,
        edgePaddleRb: 0, edgePaddleLb: 0, edgePaddleFnR: 0, edgePaddleFnL: 0,
        edgeL2TriggerMax: 100, edgeR2TriggerMax: 100, edgeTriggerDeadzone: 0,
        edgeLeftStickDeadzone: 0, edgeLeftStickCurve: 0,
        edgeRightStickDeadzone: 0, edgeRightStickCurve: 0,
        streamMenuShortcut1: 9, streamMenuShortcut2: 10, streamMenuShortcut3: 11, streamMenuShortcut4: 12,
        dpadTouchShortcut1: 9, dpadTouchShortcut2: 10, dpadTouchShortcut3: 7, dpadTouchShortcut4: 0,
        buttonsByPosition: false, steamDeckHaptics: false, verticalDeck: false,
        // Keyboard & mouse (the key bindings themselves are kept)
        // Keyboard play and mouse-as-touchpad are off by default (controller players); aim
        // only matters once keyboard play is turned on.
        keyboardEnabled: false, mouseTouchEnabled: false, mouseAimEnabled: true, mouseSensitivity: 1.0,
        mouseInvertY: false, mouseAntiDeadzone: 0.15, mouseBoost: 0.0, ps5KeyboardTyping: false,
        // Network
        wifiDroppedNotif: 3, portGuessingEnabled: false, streamerMode: false,
        useTailscale: false,
        // Advanced
        rendererBackend: 0, decoder: "auto", useZeroCopy: true, uiMode: 0,
        // About
        logVerbose: false, updateCheckOnStart: true
    })

    function exportSettings(includePrivate) {
        const result = Chiaki.settings.exportSettings(includePrivate);
        if (result.file && !result.ok)
            root.showInfoDialog(qsTr("Export failed"),
                qsTr("The settings could not be written to\n%1.\nTry another folder.").arg(result.file));
    }

    function importSettings() {
        const pick = Chiaki.settings.chooseSettingsImport();
        if (!pick.file)
            return;
        if (!pick.valid) {
            root.showInfoDialog(qsTr("Can't import this file"),
                qsTr("%1 is not a settings file exported from this app.\nNothing was changed.").arg(pick.name));
            return;
        }
        root.showConfirmDialog(qsTr("Replace your settings?"),
            (pick.keepsSignIn
                ? qsTr("All settings in the settings set \"%1\" are replaced with the ones from\n%2.\nYour consoles and sign-in are kept. The current settings are saved to a backup file first.")
                : qsTr("All settings, consoles and the sign-in in the settings set \"%1\" are replaced with the ones from\n%2.\nThe current ones are saved to a backup file first."))
                .arg(pick.set).arg(pick.name),
            () => {
                const result = Chiaki.settings.importSettings(pick.file);
                if (!result.ok)
                    root.showInfoDialog(qsTr("Import failed"),
                        result.backup ? qsTr("The settings could not be written completely. The ones from before are saved here:\n%1").arg(result.backup)
                                      : qsTr("Your current settings could not be backed up, so nothing was changed."));
                else
                    root.showInfoDialog(qsTr("Settings imported"), result.backup
                        ? qsTr("The settings from before are saved here, in case you want them back:\n%1\nKeep this file private, it contains your sign-in.").arg(result.backup)
                        : qsTr("The settings from the file are now in use."));
            }, null, { acceptText: qsTr("Replace"), rejectText: qsTr("Cancel"), danger: true });
    }

    function restoreDefaults() {
        const s = Chiaki.settings;
        const rendererBefore = s.rendererBackend;
        const vsyncBefore = s.vSyncEnabled;
        let count = 0;
        for (const key in defaults) {
            if (typeof s[key] === "undefined")
                continue;
            if (s[key] !== defaults[key]) {
                s[key] = defaults[key];
                ++count;
            }
        }
        StreamProfiles.apply(s, "recommended", "home");
        StreamProfiles.apply(s, "recommended", "away");
        // Stored adaptive-bitrate values belong to the old maximum: start both places fresh.
        s.forgetAdaptiveBitrate("home");
        s.forgetAdaptiveBitrate("away");
        if (Chiaki.session && typeof Chiaki.session.reloadInputSettings === "function")
            Chiaki.session.reloadInputSettings();
        console.log("Settings: restored defaults,", count, "values changed");
        const openGlVsync = Chiaki.window.runtimeRendererBackend === 1 && vsyncBefore !== s.vSyncEnabled;
        if ((rendererBefore !== s.rendererBackend || openGlVsync) && page.shell)
            page.shell.confirmRestart(qsTr("Some of the restored settings (renderer or VSync) take effect after a restart."));
        restoredLabel.visible = true;
    }
    function openLogFolder() {
        let path = String(Chiaki.settings.logDirectory).replace(/\\/g, "/");
        Qt.openUrlExternally(path.startsWith("/") ? "file://" + path : "file:///" + path);
    }

    component Toggle: C.CheckBox {
        anchors.right: parent ? parent.right : undefined
        text: checked ? qsTr("On") : qsTr("Off")
    }

    // ---------------- About ----------------
    SettingCard {
        title: qsTr("About")

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            spacing: Theme.space6

            Image {
                Layout.preferredWidth: 96 * Theme.s
                Layout.preferredHeight: 96 * Theme.s
                Layout.alignment: Qt.AlignTop
                fillMode: Image.PreserveAspectFit
                sourceSize: Qt.size(192 * Theme.s, 192 * Theme.s)
                source: "qrc:/icons/chiaking-logo.svg"
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.space2
                Label {
                    Layout.fillWidth: true
                    text: Chiaki.caps.appName
                    font.pixelSize: Theme.fontHeadline
                    font.weight: Theme.weightBold
                    font.letterSpacing: Theme.trackingHeadline
                    elide: Text.ElideRight
                }
                Label {
                    text: qsTr("Version %1").arg(Chiaki.caps.version)
                    color: Theme.textSubtle
                    font.pixelSize: Theme.fontBody
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontBody
                    text: qsTr("PlayStation Remote Play client for PS5 and PS4. %1 %2 is an unofficial, modified fork of chiaki-ng (Street Pea), itself based on Chiaki (Florian Märkl). Based on %3.")
                          .arg(Chiaki.caps.appName).arg(Chiaki.caps.version).arg(Chiaki.caps.upstreamBase)
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontBody
                    color: Theme.textSubtle
                    text: qsTr("Not affiliated with or endorsed by Sony Interactive Entertainment. PlayStation, PS4, PS5 and DualSense are trademarks of Sony Interactive Entertainment Inc.")
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textMuted
                    text: qsTr("This program is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License version 3 as published by the Free Software Foundation (AGPL-3.0-only, with the OpenSSL exception).\n\nThis program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.")
                }
                RowLayout {
                    Layout.topMargin: Theme.space1
                    spacing: Theme.space3
                    visible: Chiaki.caps.sourceUrl.length > 0
                    AppButton {
                        kind: "secondary"
                        text: qsTr("Source code")
                        onClicked: Qt.openUrlExternally(Chiaki.caps.sourceUrl)
                    }
                    Label {
                        Layout.fillWidth: true
                        text: Chiaki.caps.sourceUrl
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textMuted
                        elide: Text.ElideMiddle
                    }
                }
            }
        }

        // Third-party credits (full list and licence texts: THIRD-PARTY.md and LICENSES/, also in the package)
        AppButton {
            id: creditsButton
            property bool expanded: false
            Layout.leftMargin: Theme.space1
            kind: "tertiary"
            icon.source: expanded ? "qrc:/icons/chevron-down.svg" : "qrc:/icons/chevron-right.svg"
            text: qsTr("Third-party credits")
            onClicked: expanded = !expanded
        }
        ColumnLayout {
            Layout.fillWidth: true
            visible: creditsButton.expanded
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.space3
                Layout.rightMargin: Theme.space3
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontSmall
                color: Theme.textSubtle
                text: qsTr("Material Icons by Google, Apache License 2.0.\nRCAS sharpening based on AMD FidelityFX FSR 1.0 (RCAS), MIT licence.\nChroma from luma (CfL) based on work by Artoriuz (João Chrisóstomo), MIT licence.\nSAxense by Sdore, Mozilla Public License 2.0: used only as a protocol reference for DualSense Bluetooth haptics; no SAxense code is included.\nQt, FFmpeg, libplacebo, SDL, OpenSSL, Opus and the other libraries keep their own licences.\nFull list and licence texts: THIRD-PARTY.md and the LICENSES folder, next to the app.")
            }
        }
    }

    // ---------------- Updates ----------------
    SettingCard {
        title: qsTr("Updates")

        SettingRow {
            rowId: "checkForUpdates"
            title: qsTr("App updates")
            help: Chiaki.updater.statusText.length > 0
                ? Chiaki.updater.statusText
                : (Chiaki.updater.repo.length > 0
                    ? qsTr("Current version: %1. Checks GitHub Releases (%2).").arg(Chiaki.caps.version).arg(Chiaki.updater.repo)
                    : qsTr("Current version: %1. This is a local build without update checks.").arg(Chiaki.caps.version))

            Row {
                anchors.right: parent.right
                spacing: Theme.space2

                AppButton {
                    visible: Chiaki.updater.state === "available"
                    kind: "primary"
                    text: Chiaki.updater.canInstallInPlace ? qsTr("Install & restart") : qsTr("Open download")
                    onClicked: Chiaki.updater.downloadAndInstall()
                }
                AppButton {
                    visible: Chiaki.updater.state === "downloading"
                    kind: "secondary"
                    text: qsTr("Cancel")
                    onClicked: Chiaki.updater.cancel()
                }
                AppButton {
                    visible: Chiaki.updater.state !== "downloading" && Chiaki.updater.state !== "installing"
                    kind: Chiaki.updater.state === "available" ? "secondary" : "primary"
                    enabled: Chiaki.updater.state !== "checking"
                    text: Chiaki.updater.state === "checking" ? qsTr("Checking…") : qsTr("Check for updates")
                    onClicked: Chiaki.updater.checkForUpdates()
                }
            }
        }

        ProgressBar {
            visible: Chiaki.updater.state === "downloading"
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            from: 0
            to: 100
            value: Chiaki.updater.downloadProgress
        }

        Label {
            visible: Chiaki.updater.state === "available" && Chiaki.updater.releaseNotes.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontSmall
            color: Theme.textSubtle
            text: Chiaki.updater.releaseNotes
        }

        SettingRow {
            rowId: "updateCheckOnStart"
            title: qsTr("Check for updates at start")
            help: qsTr("Asks GitHub at most once a day whether a new version exists, and tells you if there is one. GitHub sees your IP address. Nothing is downloaded until you choose it.")
            value: Chiaki.settings.updateCheckOnStart
            defaultValue: true
            defaultText: qsTr("On")
            onResetRequested: Chiaki.settings.updateCheckOnStart = true
            Toggle {
                checked: Chiaki.settings.updateCheckOnStart
                onToggled: Chiaki.settings.updateCheckOnStart = checked
            }
        }
    }

    // ---------------- Logs ----------------
    SettingCard {
        title: qsTr("Logs")

        SettingRow {
            rowId: "logDirectory"
            title: qsTr("Log folder")
            help: Chiaki.settings.streamerMode ? qsTr("(hidden in streamer mode)") : Chiaki.settings.logDirectory
            AppButton {
                anchors.right: parent.right
                kind: "secondary"
                text: qsTr("Open folder")
                onClicked: page.openLogFolder()
            }
        }
    }

    // ---------------- Start over ----------------
    SettingCard {
        title: qsTr("Start over")

        SettingRow {
            rowId: "restoreDefaults"
            title: qsTr("Restore all defaults")
            help: qsTr("Resets all settings back to default. Your PlayStation sign-in, consoles, profiles, and button mappings are kept.")
            AppButton {
                anchors.right: parent.right
                kind: "danger"
                text: qsTr("Restore defaults…")
                // destructive: danger styling, Cancel focused (same as deleting a console on the home screen)
                onClicked: root.showConfirmDialog(qsTr("Restore all defaults?"),
                    qsTr("All settings go back to their defaults.\nKept: PlayStation sign-in, your consoles, profiles,\nand keyboard and controller mappings."),
                    () => page.restoreDefaults(), null,
                    { acceptText: qsTr("Restore defaults"), rejectText: qsTr("Cancel"), danger: true })
            }
        }

        Label {
            id: restoredLabel
            visible: false
            Layout.leftMargin: Theme.space3
            text: qsTr("Defaults restored.")
            color: Theme.success
            font.pixelSize: Theme.fontBody
        }
    }

    // ---------------- Advanced: logging, user settings sets, backup ----------------
    ExpertSection {
        SettingCard {
            title: qsTr("Logging")

            SettingRow {
                rowId: "logVerbose"
                title: qsTr("Verbose logging")
                help: qsTr("Writes extra technical details to the log for troubleshooting. Leave off for normal play.")
                applies: "next"
                value: Chiaki.settings.logVerbose
                defaultValue: false
                defaultText: qsTr("Off")
                onResetRequested: Chiaki.settings.logVerbose = false
                Toggle {
                    checked: Chiaki.settings.logVerbose
                    onToggled: Chiaki.settings.logVerbose = checked
                }
            }
        }

        SettingCard {
            title: qsTr("User settings sets and backup")

            SettingRow {
                rowId: "userProfiles"
                title: qsTr("User settings sets")
                help: qsTr("A complete copy of all settings per person (current set: %1). Not the Home / Away stream profile: that is chosen under Stream.").arg(page.profileName)
                AppButton {
                    anchors.right: parent.right
                    kind: "secondary"
                    text: qsTr("Manage settings sets…")
                    onClicked: root.showProfileDialog()
                }
            }

            SettingRow {
                rowId: "exportSettings"
                title: qsTr("Export settings")
                help: qsTr("Saves the settings of this set to a file you can share. Your consoles, sign-in and audio devices are left out. Export with sign-in includes them, for moving to another PC of your own. Don't share that file.")
                controlWidth: 400 * Theme.s
                Row {
                    anchors.right: parent.right
                    spacing: Theme.space2
                    AppButton {
                        kind: "secondary"
                        text: qsTr("Export…")
                        onClicked: page.exportSettings(false)
                    }
                    AppButton {
                        kind: "secondary"
                        text: qsTr("Export with sign-in…")
                        onClicked: root.showConfirmDialog(qsTr("Export with sign-in and consoles?"),
                            qsTr("Anyone with this file can connect to your consoles and use your PlayStation sign-in.\nOnly use it to move to another PC of your own, and delete it afterwards."),
                            () => page.exportSettings(true), null,
                            { acceptText: qsTr("Export everything"), rejectText: qsTr("Cancel"), danger: true })
                    }
                }
            }

            SettingRow {
                rowId: "importSettings"
                title: qsTr("Import settings")
                help: qsTr("Loads settings from a file exported earlier. Your current settings are saved to a backup file first.")
                AppButton {
                    anchors.right: parent.right
                    kind: "secondary"
                    text: qsTr("Import…")
                    onClicked: page.importSettings()
                }
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
