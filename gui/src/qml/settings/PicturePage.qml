import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"
import "../ui/SettingText.js" as SettingText
import "../ui/SystemAdvice.js" as SystemAdvice
import "../controls" as C

// Settings > Picture & display: picture filters and their sharpness, window mode, HDR brightness, statistics;
// refresh rate matching and VSync under "advanced".
SettingsPage {
    id: page
    property Item shell: null

    readonly property var refreshAdvice: SystemAdvice.matchRefresh(Chiaki.systemInfo)
    readonly property bool hdrChosen: Chiaki.settings.codecLocalPS5 === 2 || Chiaki.settings.codecRemotePS5 === 2

    function setVSync(on) {
        if (on === Chiaki.settings.vSyncEnabled)
            return;
        Chiaki.settings.vSyncEnabled = on;
        // Vulkan switches the present mode live; OpenGL only picks it up at start.
        if (Chiaki.window.runtimeRendererBackend === 1 && page.shell)
            page.shell.confirmRestart(qsTr("With the OpenGL renderer, VSync changes after a restart."));
    }

    component ValueSlider: RowLayout {
        id: vs
        property real from: 0
        property real to: 100
        property real stepSize: 1
        property real value: 0
        property string valueText: ""
        signal moved(real value)
        width: parent ? parent.width : implicitWidth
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

    // ---------------- Picture & display ----------------
    SettingCard {
        title: qsTr("Picture & display")

        SettingRow {
            rowId: "pictureFilters"
            title: SettingText.title("pictureFilters")
            help: SettingText.help("pictureFilters") + " " + qsTr("%1+R switches during a stream.").arg(Chiaki.caps.modifierLabel)
            applies: "live"
            value: Chiaki.settings.pictureFilters
            defaultValue: true
            defaultText: qsTr("On")
            recommendedValue: true
            recommendedText: SettingText.recommended("pictureFilters")
            onResetRequested: Chiaki.settings.pictureFilters = true
            Toggle {
                checked: Chiaki.settings.pictureFilters
                onToggled: Chiaki.settings.pictureFilters = checked
            }
        }

        SettingRow {
            rowId: "upscaleSharpness"
            enabled: Chiaki.settings.pictureFilters
            title: SettingText.title("upscaleSharpness")
            help: SettingText.help("upscaleSharpness")
            note: Chiaki.settings.pictureFilters ? "" : qsTr("Only used while Picture filters is on.")
            applies: "live"
            overrideKey: "CHIAKI_EXP_UPSCALE_SHARPNESS"
            value: Chiaki.settings.upscaleSharpness
            defaultValue: Chiaki.settings.upscaleSharpnessDefault
            // No "Recommended" pill while the sharpness vote is open: only "Default: N %", built from the
            // single constant (kUpscaleSharpnessDefault in gui/src/settings.cpp).
            defaultText: qsTr("%1 %").arg(Chiaki.settings.upscaleSharpnessDefault)
            onResetRequested: Chiaki.settings.upscaleSharpness = Chiaki.settings.upscaleSharpnessDefault
            ValueSlider {
                from: 0
                to: 100
                stepSize: 5
                value: Chiaki.settings.upscaleSharpness
                valueText: qsTr("%1 %").arg(Math.round(value))
                onMoved: (v) => Chiaki.settings.upscaleSharpness = Math.round(v)
            }
        }

        SettingRow {
            rowId: "windowType"
            title: qsTr("Window mode")
            help: qsTr("Window can be moved and resized, and opens in the same place next time.")
            applies: "next"
            value: Chiaki.settings.windowType
            defaultValue: 1
            defaultText: qsTr("Fullscreen")
            recommendedValue: 1
            recommendedText: qsTr("Fullscreen")
            onResetRequested: Chiaki.settings.windowType = 1
            C.ComboBox {
                width: parent.width
                model: [qsTr("Window"), qsTr("Fullscreen"), qsTr("Fullscreen, zoomed"), qsTr("Fullscreen, stretched")]
                currentIndex: Chiaki.settings.windowType
                onActivated: (index) => Chiaki.settings.windowType = index
            }
        }

        SettingRow {
            rowId: "hdrBrightness"
            visible: page.hdrChosen
            title: SettingText.title("hdrBrightness")
            help: SettingText.help("hdrBrightness")
            applies: "live"
            value: Chiaki.settings.displayTargetPeak
            defaultValue: 0
            defaultText: qsTr("Auto")
            recommendedValue: 0
            recommendedText: SettingText.recommended("hdrBrightness")
            onResetRequested: Chiaki.settings.displayTargetPeak = 0
            HdrBrightnessCombo { }
        }

        SettingRow {
            rowId: "statsLevel"
            title: qsTr("Stream statistics")
            help: qsTr("Shows speed, lag, and connection health on top of the game (F2 cycles it).")
            applies: "live"
            value: Chiaki.settings.statsLevel
            defaultValue: 0
            defaultText: qsTr("Off")
            recommendedValue: 0
            recommendedText: qsTr("Off")
            onResetRequested: Chiaki.settings.statsLevel = 0
            SegmentedControl {
                width: parent.width
                model: [qsTr("Off"), qsTr("Compact"), qsTr("Detailed")]
                currentIndex: Chiaki.settings.statsLevel
                onActivated: (i) => Chiaki.settings.statsLevel = i
            }
        }
    }

    // ---------------- Advanced ----------------
    ExpertSection {
        SettingCard {
            title: qsTr("Display")

            SettingRow {
                rowId: "matchRefresh"
                // the display refresh switch exists on Windows only
                visible: Chiaki.caps.displayRefreshMatch
                title: SettingText.title("matchRefresh")
                help: SettingText.help("matchRefresh")
                applies: "live"
                value: Chiaki.settings.matchRefresh
                defaultValue: true
                defaultText: qsTr("On")
                recommendedValue: true
                recommendedText: SettingText.recommended("matchRefresh")
                recommendedReason: page.refreshAdvice ? page.refreshAdvice.reason : ""
                onResetRequested: Chiaki.settings.matchRefresh = true
                Toggle {
                    checked: Chiaki.settings.matchRefresh
                    onToggled: Chiaki.settings.matchRefresh = checked
                }
            }

            SettingRow {
                rowId: "vSync"
                title: SettingText.title("vsync")
                help: SettingText.help("vsync")
                applies: Chiaki.window.runtimeRendererBackend === 1 ? "restart" : "live"
                value: Chiaki.settings.vSyncEnabled
                defaultValue: false
                defaultText: qsTr("Off")
                recommendedValue: false
                recommendedText: SettingText.recommended("vsync")
                onResetRequested: page.setVSync(false)
                Toggle {
                    checked: Chiaki.settings.vSyncEnabled
                    onToggled: page.setVSync(checked)
                }
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
