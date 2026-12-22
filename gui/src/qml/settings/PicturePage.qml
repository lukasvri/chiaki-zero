import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"
import "../ui/SettingText.js" as SettingText
import "../ui/SystemAdvice.js" as SystemAdvice
import "../controls" as C

// Settings > Picture & display: upscaling (+ sharpness for Balanced), window mode, statistics;
// upscaler details, refresh rate matching, VSync, frame timing, HDR target, Intel GPU processing and
// window details under "advanced".
SettingsPage {
    id: page
    property Item shell: null

    readonly property bool vulkanRuntime: Chiaki.window.runtimeRendererBackend !== 1
    // Upscaling segments -> stored placebo preset (1 and 2 are older choices without a segment).
    readonly property var upscalingPresets: [0, 3, 4, 5]
    // Per-PC recommendations (SystemAdvice.js): Upscaling follows the display and GPU.
    readonly property var upscaleAdvice: SystemAdvice.upscaling(Chiaki.systemInfo)
    readonly property var refreshAdvice: SystemAdvice.matchRefresh(Chiaki.systemInfo)

    // Picture profile index -> ChiakiWindow.VideoPreset (same numbering).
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
    function percentText(v) {
        return v > 0 ? qsTr("%1 %").arg(Math.round(v)) : qsTr("Off");
    }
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
            rowId: "upscaling"
            title: SettingText.title("upscaling")
            help: {
                switch (Chiaki.settings.videoPreset) {
                case 0: return qsTr("Fast: lightest on your GPU and battery. Keeps laptops cool and quiet with a slightly softer picture.");
                case 3: return qsTr("Balanced: sharp 1440p picture with ZeroWave-43, clean colours, and smooth dark skies while staying cool and quiet.");
                case 4: return qsTr("Best: a sharper base filter under the detail filter, at slightly higher GPU load. With ZeroWave at 50 % sharpness it looks almost the same as Balanced.");
                case 5: return qsTr("Custom: full manual renderer controls for advanced users.");
                default: return SettingText.help("upscaling");
                }
            }
            note: Chiaki.settings.videoPreset === 1 ? qsTr("Currently: Standard (older choice).")
                : (Chiaki.settings.videoPreset === 2 ? qsTr("Currently: High quality (older choice).") : "")
            applies: "live"
            value: Chiaki.settings.videoPreset
            defaultValue: 3
            defaultText: qsTr("Balanced")
            recommendedValue: page.upscaleAdvice.value
            recommendedText: page.upscaleAdvice.text
            recommendedReason: page.upscaleAdvice.reason
            controlWidth: 420 * Theme.s
            onResetRequested: page.setVideoPreset(3)
            SegmentedControl {
                width: parent.width
                model: [qsTr("Fast"), qsTr("Balanced"), qsTr("Best"), qsTr("Custom")]
                currentIndex: page.upscalingPresets.indexOf(Chiaki.settings.videoPreset)
                startIndex: Chiaki.settings.videoPreset === 2 ? 2 : 1 // older Standard -> Balanced, High quality -> Best
                onActivated: (i) => page.setVideoPreset(page.upscalingPresets[i])
            }
        }

        // Shown right under Upscaling, only while Custom is chosen.
        SettingRow {
            rowId: "customRenderer"
            visible: Chiaki.settings.videoPreset === 5
            title: qsTr("Custom picture settings")
            help: qsTr("Fine-tune every advanced scaling and colour option manually.")
            applies: "live"
            AppButton {
                anchors.right: parent.right
                kind: "secondary"
                text: qsTr("Open custom settings…")
                onClicked: root.showPlaceboSettingsDialog()
            }
        }

        // Fast, Balanced and Best use the sharpness, so the row is hidden for the other choices. 0 % = off.
        SettingRow {
            rowId: "upscaleSharpness"
            visible: [0, 3, 4].indexOf(Chiaki.settings.videoPreset) >= 0
            title: SettingText.title("upscaleSharpness")
            help: SettingText.help("upscaleSharpness")
            note: qsTr("Start at the default (%1 %) and adjust by eye.").arg(Chiaki.settings.upscaleSharpnessDefault)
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
                valueText: Math.round(value) === 0 ? qsTr("Off") : qsTr("%1 %").arg(Math.round(value))
                onMoved: (v) => Chiaki.settings.upscaleSharpness = Math.round(v)
            }
        }

        SettingRow {
            rowId: "windowType"
            title: qsTr("Window mode")
            help: qsTr("Fullscreen gives the steadiest frame pacing.")
            applies: "next"
            value: Chiaki.settings.windowType
            defaultValue: 3
            defaultText: qsTr("Fullscreen")
            recommendedValue: 3
            recommendedText: qsTr("Fullscreen")
            onResetRequested: Chiaki.settings.windowType = 3
            C.ComboBox {
                width: parent.width
                model: [qsTr("Window at stream resolution"), qsTr("Window at custom size"), qsTr("Window, resize yourself"),
                        qsTr("Fullscreen"), qsTr("Fullscreen, zoomed"), qsTr("Fullscreen, stretched")]
                currentIndex: Chiaki.settings.windowType
                onActivated: (index) => Chiaki.settings.windowType = index
            }
        }

        // Shown right under Window mode, only while "Window at custom size" is chosen.
        SettingRow {
            rowId: "customResolution"
            visible: Chiaki.settings.windowType === 1
            title: qsTr("Custom window size")
            help: qsTr("Width × height in pixels; select a field and press Enter to type.")
            applies: "next"
            value: Chiaki.settings.customResolutionWidth + "x" + Chiaki.settings.customResolutionHeight
            defaultValue: "1920x1080"
            defaultText: "1920 × 1080"
            onResetRequested: {
                Chiaki.settings.customResolutionWidth = 1920;
                Chiaki.settings.customResolutionHeight = 1080;
            }
            RowLayout {
                width: parent.width
                spacing: Theme.space2
                C.TextField {
                    Layout.fillWidth: true
                    text: Chiaki.settings.customResolutionWidth
                    inputMethodHints: Qt.ImhDigitsOnly
                    validator: IntValidator { bottom: 0; top: 9999 }
                    onEditingFinished: {
                        const v = parseInt(text);
                        Chiaki.settings.customResolutionWidth = isNaN(v) ? 0 : Math.max(0, Math.min(9999, v));
                    }
                }
                Label { text: "×"; color: Theme.textSubtle }
                C.TextField {
                    Layout.fillWidth: true
                    text: Chiaki.settings.customResolutionHeight
                    inputMethodHints: Qt.ImhDigitsOnly
                    validator: IntValidator { bottom: 0; top: 9999 }
                    onEditingFinished: {
                        const v = parseInt(text);
                        Chiaki.settings.customResolutionHeight = isNaN(v) ? 0 : Math.max(0, Math.min(9999, v));
                    }
                }
            }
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
            title: qsTr("Upscaler details")
            visible: [3, 4].indexOf(Chiaki.settings.videoPreset) >= 0

            // Not for Fast: it always uses Classic, which costs the least
            SettingRow {
                rowId: "sharpenMode"
                visible: [3, 4].indexOf(Chiaki.settings.videoPreset) >= 0 && Chiaki.settings.upscaleSharpness > 0
                title: qsTr("Detail filter")
                help: Chiaki.settings.sharpenMode === "zerowave"
                    ? qsTr("ZeroWave: rebuilds the enlarged picture with a filter made from game video. Closer to a real 1440p picture than Classic in our tests (recommended).")
                    : qsTr("Classic: lighter edge sharpening with minimal GPU load.")
                applies: "live"
                overrideKey: "CHIAKI_EXP_SHARPEN_MODE"
                value: Chiaki.settings.sharpenMode
                defaultValue: "zerowave"
                defaultText: qsTr("ZeroWave")
                recommendedValue: "zerowave"
                recommendedText: qsTr("ZeroWave")
                controlWidth: 260 * Theme.s
                onResetRequested: Chiaki.settings.sharpenMode = "zerowave"
                SegmentedControl {
                    readonly property var modes: ["zerowave", "rcas"]
                    width: parent.width
                    model: [qsTr("ZeroWave"), qsTr("Classic")]
                    currentIndex: Math.max(0, modes.indexOf(Chiaki.settings.sharpenMode))
                    onActivated: (i) => Chiaki.settings.sharpenMode = modes[i]
                }
            }

            SettingRow {
                rowId: "balancedUpscaler"
                visible: Chiaki.settings.videoPreset === 3
                title: SettingText.title("scalingFilter")
                help: SettingText.help("scalingFilter")
                applies: "live"
                overrideKey: "CHIAKI_EXP_UPSCALER"
                value: Chiaki.settings.balancedUpscaler
                defaultValue: "spline16"
                defaultText: qsTr("Smooth")
                recommendedValue: "spline16"
                recommendedText: SettingText.recommended("scalingFilter")
                controlWidth: 300 * Theme.s
                onResetRequested: Chiaki.settings.balancedUpscaler = "spline16"
                SegmentedControl {
                    readonly property var scalers: ["spline16", "lanczos", "ewa_lanczossharp"]
                    width: parent.width
                    model: [qsTr("Smooth"), qsTr("Crisp"), qsTr("Soft")]
                    currentIndex: Math.max(0, scalers.indexOf(Chiaki.settings.balancedUpscaler))
                    onActivated: (i) => Chiaki.settings.balancedUpscaler = scalers[i]
                }
            }

            // Balanced and Best use it (Fast never debands), so it is hidden for the other choices.
            SettingRow {
                rowId: "balancedDeband"
                visible: Chiaki.settings.videoPreset === 3 || Chiaki.settings.videoPreset === 4
                title: SettingText.title("deband")
                help: SettingText.help("deband")
                applies: "live"
                overrideKey: "CHIAKI_EXP_DEBAND"
                value: Chiaki.settings.balancedDeband
                defaultValue: true
                defaultText: qsTr("On")
                recommendedValue: true
                recommendedText: qsTr("On")
                onResetRequested: Chiaki.settings.balancedDeband = true
                Toggle {
                    checked: Chiaki.settings.balancedDeband
                    onToggled: Chiaki.settings.balancedDeband = checked
                }
            }
        }

        SettingCard {
            title: qsTr("Intel GPU processing")
            // Windows with an Intel GPU only (Chiaki.caps); hidden rows stay in the tree for search
            visible: Chiaki.caps.intelVpp

            SettingRow {
                rowId: "intelVsrMode"
                title: qsTr("Intel Super Resolution")
                help: qsTr("Intel driver AI upscaling. Uses more GPU power and adds a little input delay.")
                applies: "next"
                value: Chiaki.settings.intelVsrMode
                defaultValue: 0
                defaultText: qsTr("Off")
                controlWidth: 420 * Theme.s
                recommendedValue: 0
                recommendedText: qsTr("Off")
                onResetRequested: Chiaki.settings.intelVsrMode = 0
                C.ComboBox {
                    width: parent.width
                    model: [qsTr("Off"), qsTr("Auto (when the stream is 1.5x smaller than the screen)"), qsTr("Always 2x (heavy)")]
                    currentIndex: Chiaki.settings.intelVsrMode
                    onActivated: (index) => Chiaki.settings.intelVsrMode = index
                }
            }

            SettingRow {
                rowId: "intelDenoise"
                title: qsTr("Intel noise reduction")
                help: qsTr("Smooths out video noise. Uses more GPU power and adds a little input delay.")
                applies: "next"
                value: Chiaki.settings.intelDenoise
                defaultValue: 0
                defaultText: qsTr("Off")
                recommendedValue: 0
                recommendedText: qsTr("Off")
                onResetRequested: Chiaki.settings.intelDenoise = 0
                ValueSlider {
                    from: 0
                    to: 100
                    stepSize: 5
                    value: Chiaki.settings.intelDenoise
                    valueText: page.percentText(value)
                    onMoved: (v) => Chiaki.settings.intelDenoise = Math.round(v)
                }
            }

            SettingRow {
                rowId: "intelSharpen"
                title: qsTr("Intel sharpening")
                help: qsTr("Extra driver sharpening (usually not needed with ZeroWave). Uses more GPU power and adds delay.")
                applies: "next"
                value: Chiaki.settings.intelSharpen
                defaultValue: 0
                defaultText: qsTr("Off")
                recommendedValue: 0
                recommendedText: qsTr("Off")
                onResetRequested: Chiaki.settings.intelSharpen = 0
                ValueSlider {
                    from: 0
                    to: 100
                    stepSize: 5
                    value: Chiaki.settings.intelSharpen
                    valueText: page.percentText(value)
                    onMoved: (v) => Chiaki.settings.intelSharpen = Math.round(v)
                }
            }
        }

        SettingCard {
            title: qsTr("Display, timing and HDR")

            // Frame interpolation works with any GPU vendor (Windows): not part of the Intel card.
            SettingRow {
                rowId: "smoothFrames"
                visible: Chiaki.caps.frameInterpolation
                title: qsTr("Smooth 30 → 60 fps (experimental)")
                help: qsTr("Makes 30 fps games look closer to 60 fps by generating extra frames. Uses more GPU power and adds input delay.")
                applies: "next"
                value: Chiaki.settings.smoothFrames
                defaultValue: false
                defaultText: qsTr("Off")
                recommendedValue: false
                recommendedText: qsTr("Off")
                onResetRequested: Chiaki.settings.smoothFrames = false
                Toggle {
                    checked: Chiaki.settings.smoothFrames
                    onToggled: Chiaki.settings.smoothFrames = checked
                }
            }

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

            SettingRow {
                rowId: "hdrTarget"
                title: qsTr("HDR display target")
                help: qsTr("Brightness and colour range of your HDR display; Auto is right for most screens.")
                applies: "live"
                AppButton {
                    anchors.right: parent.right
                    kind: "secondary"
                    text: qsTr("HDR display target…")
                    onClicked: root.showDisplaySettingsDialog()
                }
            }

            SettingRow {
                rowId: "framePacing"
                visible: Chiaki.caps.framePacer
                title: qsTr("Frame pacing")
                help: qsTr("Displays frames at an even rhythm to remove micro-stutter from network jitter.")
                applies: "next"
                overrideKey: "CHIAKI_EXP_PACING"
                value: Chiaki.settings.framePacing
                defaultValue: true
                defaultText: qsTr("On")
                recommendedValue: true
                recommendedText: qsTr("On")
                onResetRequested: Chiaki.settings.framePacing = true
                Toggle {
                    checked: Chiaki.settings.framePacing
                    onToggled: Chiaki.settings.framePacing = checked
                }
            }

            // Only shown while frame pacing is on (the hold time is a pacer detail).
            SettingRow {
                rowId: "pacerHoldUs"
                visible: Chiaki.caps.framePacer && Chiaki.settings.framePacing
                title: qsTr("Pacer hold time")
                help: qsTr("Maximum time a frame may be held to smooth out jitter. Auto adapts to your connection.")
                applies: "next"
                overrideKey: "CHIAKI_EXP_PACER_HOLD_US"
                value: Chiaki.settings.pacerHoldUs
                defaultValue: 0
                defaultText: qsTr("Auto")
                recommendedValue: 0
                recommendedText: qsTr("Auto")
                onResetRequested: Chiaki.settings.pacerHoldUs = 0
                ValueSlider {
                    from: 0
                    to: 20000
                    stepSize: 500
                    value: Chiaki.settings.pacerHoldUs
                    valueText: value > 0 ? qsTr("%1 ms").arg((value / 1000).toFixed(1)) : qsTr("Auto")
                    onMoved: (v) => Chiaki.settings.pacerHoldUs = Math.round(v)
                }
            }
        }

        SettingCard {
            title: qsTr("Window, pointer and tips")

            SettingRow {
                rowId: "fullscreenDoubleClick"
                title: qsTr("Fullscreen on double click")
                help: qsTr("Double-click the stream to switch between window and fullscreen (F11 always works).")
                applies: "live"
                value: Chiaki.settings.fullscreenDoubleClick
                defaultValue: false
                defaultText: qsTr("Off")
                onResetRequested: Chiaki.settings.fullscreenDoubleClick = false
                Toggle {
                    checked: Chiaki.settings.fullscreenDoubleClick
                    onToggled: Chiaki.settings.fullscreenDoubleClick = checked
                }
            }

            SettingRow {
                rowId: "hideCursor"
                title: qsTr("Hide the mouse pointer during a stream")
                applies: "next"
                value: Chiaki.settings.hideCursor
                defaultValue: true
                defaultText: qsTr("On")
                onResetRequested: Chiaki.settings.hideCursor = true
                Toggle {
                    checked: Chiaki.settings.hideCursor
                    onToggled: Chiaki.settings.hideCursor = checked
                }
            }

            SettingRow {
                rowId: "showStreamHints"
                title: qsTr("Show tips when a stream starts")
                help: qsTr("A short note with the keys for the stream menu, statistics and fullscreen.")
                applies: "next"
                value: Chiaki.settings.showStreamHints
                defaultValue: true
                defaultText: qsTr("On")
                recommendedValue: true
                recommendedText: qsTr("On")
                onResetRequested: Chiaki.settings.showStreamHints = true
                Toggle {
                    checked: Chiaki.settings.showStreamHints
                    onToggled: Chiaki.settings.showStreamHints = checked
                }
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
