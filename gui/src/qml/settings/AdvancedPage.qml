import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"
import "../ui/SystemAdvice.js" as SystemAdvice
import "../controls" as C

// Settings > Advanced (not folded): interface size at the top, then network tuning and video decoding
// (renderer, decoder, Vulkan / D3D11 paths). Sub-options show only when their parent applies (port
// guessing counts, frame mixer). A debug warning appears at the top when audio or video is turned off.
SettingsPage {
    id: page
    property Item shell: null

    readonly property bool intelGpu: Chiaki.settings.intelGpu
    // Per-PC recommendations (SystemAdvice.js); null where a setting does not apply to this PC.
    readonly property var rendererAdvice: SystemAdvice.renderer(Chiaki.systemInfo)
    readonly property var bridgeAdvice: SystemAdvice.bridge(Chiaki.systemInfo)
    readonly property var vkDecodeAdvice: SystemAdvice.vulkanDecode(Chiaki.systemInfo)
    readonly property string lastPipeline: (Chiaki.lastVideoPipeline !== undefined && Chiaki.lastVideoPipeline !== null)
                                           ? String(Chiaki.lastVideoPipeline) : ""

    function decoderName(id) {
        switch (id) {
        case "auto": return qsTr("Automatic (recommended)");
        case "vulkan": return qsTr("Vulkan (zero copy)");
        case "d3d11va": return qsTr("Direct3D 11");
        case "cuda": return qsTr("NVIDIA CUDA");
        case "vaapi": return qsTr("VA-API");
        case "videotoolbox": return qsTr("VideoToolbox");
        case "none":
        case "": return qsTr("Software (no hardware decoding)");
        default: return id;
        }
    }
    function setRenderer(index) {
        if (index === Chiaki.settings.rendererBackend)
            return;
        Chiaki.settings.rendererBackend = index;
        if (page.shell)
            page.shell.confirmRestart(index === 1
                ? qsTr("The app switches to the OpenGL renderer after a restart. HDR and some fork features need Vulkan.")
                : qsTr("The app switches to the Vulkan renderer after a restart."));
    }
    function setDirectFrameMapping(direct) {
        if (direct === Chiaki.settings.directFrameMapping)
            return;
        Chiaki.settings.directFrameMapping = direct;
        if (page.shell)
            page.shell.confirmRestart(qsTr("Frame delivery changes after a restart."));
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
            Layout.preferredWidth: 110 * Theme.s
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

    // ---------------- Debug warning (only while audio or video is turned off) ----------------
    SettingCard {
        visible: Chiaki.settings.audioVideoDisabled !== 0
        border.color: Theme.danger

        SettingRow {
            rowId: "audioVideoDisabled"
            title: qsTr("Debug: audio or video is turned off")
            help: [qsTr("Both are on."), qsTr("Audio is off."), qsTr("Video is off."), qsTr("Audio and video are off.")][Math.max(0, Math.min(3, Chiaki.settings.audioVideoDisabled))]
                + " " + qsTr("This is a testing switch; streams play without it.")
            noteColor: Theme.danger
            note: qsTr("Turn it back on for normal play.")
            applies: "next"
            AppButton {
                anchors.right: parent.right
                kind: "danger"
                text: qsTr("Turn back on")
                onClicked: Chiaki.settings.audioVideoDisabled = 0
            }
        }
    }

    // ---------------- Interface ----------------
    SettingCard {
        title: qsTr("Interface")

        SettingRow {
            rowId: "uiMode"
            title: qsTr("Interface size")
            help: qsTr("TV makes text and controls larger for a couch and a controller.")
            applies: "live"
            value: Chiaki.settings.uiMode
            defaultValue: 0
            defaultText: qsTr("Desktop")
            onResetRequested: Chiaki.settings.uiMode = 0
            SegmentedControl {
                width: parent.width
                model: [qsTr("Desktop"), qsTr("TV")]
                currentIndex: Chiaki.settings.uiMode
                onActivated: (i) => Chiaki.settings.uiMode = i
            }
        }

        SettingRow {
            rowId: "showPs4Settings"
            title: qsTr("Show PS4 settings")
            help: qsTr("PS4 rows on the Stream page are hidden unless you have a PS4 registered or turn this on.")
            applies: "live"
            value: Chiaki.settings.showPs4Settings
            defaultValue: false
            defaultText: qsTr("Off")
            onResetRequested: Chiaki.settings.showPs4Settings = false
            Toggle {
                checked: Chiaki.settings.showPs4Settings
                onToggled: Chiaki.settings.showPs4Settings = checked
            }
        }
    }

    // ---------------- Network tuning ----------------
    SettingCard {
        title: qsTr("Network tuning")

        SettingRow {
            rowId: "packetLossReportedMax"
            title: qsTr("Packet loss reported to the PS5 (max)")
            help: qsTr("The most packet loss the PS5 is told about; higher makes it lower the quality sooner.")
            applies: "next"
            value: Chiaki.settings.packetLossReportedMax
            defaultValue: 5
            defaultText: "5 %"
            recommendedValue: 5
            recommendedText: qsTr("leave at default (%1)").arg("5 %")
            onResetRequested: Chiaki.settings.packetLossReportedMax = 5
            ValueSlider {
                from: 0
                to: 100
                stepSize: 1
                value: Chiaki.settings.packetLossReportedMax
                valueText: qsTr("%1 %").arg(Math.round(value))
                onMoved: (v) => Chiaki.settings.packetLossReportedMax = Math.round(v)
            }
        }

        SettingRow {
            rowId: "iDROnFECFailureEnabled"
            title: qsTr("Request a new keyframe when a frame cannot be repaired")
            help: qsTr("Asks the PS5 for a fresh full picture when a damaged frame cannot be repaired, so smearing clears sooner, but each full picture is a large burst of data that can cause more loss on a weak link; when off, the app still tells the PS5 which frame was damaged so it repairs from the last good one.")
            applies: "next"
            value: Chiaki.settings.iDROnFECFailureEnabled
            defaultValue: false
            defaultText: qsTr("Off")
            recommendedValue: false
            recommendedText: qsTr("leave at default (%1)").arg(qsTr("Off"))
            onResetRequested: Chiaki.settings.iDROnFECFailureEnabled = false
            Toggle {
                checked: Chiaki.settings.iDROnFECFailureEnabled
                onToggled: Chiaki.settings.iDROnFECFailureEnabled = checked
            }
        }

        SettingRow {
            rowId: "portGuessingEnabled"
            title: qsTr("Force STUN port guessing")
            help: qsTr("Tries many ports to get through strict routers; turn on only if playing over the internet fails to connect.")
            applies: "next"
            value: Chiaki.settings.portGuessingEnabled
            defaultValue: false
            defaultText: qsTr("Off")
            recommendedValue: false
            recommendedText: qsTr("leave at default (%1)").arg(qsTr("Off"))
            onResetRequested: Chiaki.settings.portGuessingEnabled = false
            Toggle {
                checked: Chiaki.settings.portGuessingEnabled
                onToggled: Chiaki.settings.portGuessingEnabled = checked
            }
        }

        SettingRow {
            rowId: "portGuessCount"
            visible: Chiaki.settings.portGuessingEnabled
            title: qsTr("Port guess count")
            help: qsTr("How many ports are tried around the guessed one.")
            applies: "next"
            value: Chiaki.settings.portGuessCount
            defaultValue: 75
            defaultText: "75"
            recommendedValue: 75
            recommendedText: qsTr("leave at default (%1)").arg(75)
            onResetRequested: Chiaki.settings.portGuessCount = 75
            ValueSlider {
                from: 0
                to: 75
                stepSize: 1
                value: Chiaki.settings.portGuessCount
                valueText: qsTr("%1 ports").arg(Math.round(value))
                onMoved: (v) => Chiaki.settings.portGuessCount = Math.round(v)
            }
        }

        SettingRow {
            rowId: "portGuessSocketCount"
            visible: Chiaki.settings.portGuessingEnabled
            title: qsTr("Socket count")
            help: qsTr("How many local sockets are opened while guessing.")
            applies: "next"
            value: Chiaki.settings.portGuessSocketCount
            defaultValue: 250
            defaultText: "250"
            recommendedValue: 250
            recommendedText: qsTr("leave at default (%1)").arg(250)
            onResetRequested: Chiaki.settings.portGuessSocketCount = 250
            ValueSlider {
                from: 0
                to: 500
                stepSize: 1
                value: Chiaki.settings.portGuessSocketCount
                valueText: qsTr("%1 sockets").arg(Math.round(value))
                onMoved: (v) => Chiaki.settings.portGuessSocketCount = Math.round(v)
            }
        }
    }

    // ---------------- Video decoding ----------------
    SettingCard {
        title: qsTr("Video decoding")

        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            Layout.bottomMargin: Theme.space1
            text: qsTr("These control how video is decoded. Automatic is the safe choice; changing them can cause a black or broken picture.")
            font.pixelSize: Theme.fontBody
            color: Theme.warning
            wrapMode: Text.WordWrap
        }

        SettingRow {
            rowId: "rendererBackend"
            title: qsTr("Renderer")
            help: qsTr("Vulkan supports HDR and direct GPU frame delivery. Choose OpenGL if Vulkan crashes or shows a blank picture.")
            note: {
                const current = Chiaki.window.runtimeRendererBackend === 1 ? "OpenGL" : "Vulkan";
                const saved = Chiaki.settings.rendererBackend === 1 ? "OpenGL" : "Vulkan";
                const status = current === saved ? qsTr("In use: %1").arg(current)
                    : qsTr("In use: %1. Selected for the next launch: %2.").arg(current).arg(saved);
                return Chiaki.window.rendererFallbackReason
                    ? status + "\n" + Chiaki.window.rendererFallbackReason : status;
            }
            applies: "restart"
            value: Chiaki.settings.rendererBackend
            defaultValue: 0
            defaultText: "Vulkan"
            recommendedValue: page.rendererAdvice ? page.rendererAdvice.value : undefined
            recommendedText: page.rendererAdvice ? page.rendererAdvice.text : ""
            recommendedReason: page.rendererAdvice ? page.rendererAdvice.reason : ""
            onResetRequested: page.setRenderer(0)
            SegmentedControl {
                width: parent.width
                model: ["Vulkan", "OpenGL"]
                currentIndex: Chiaki.settings.rendererBackend
                onActivated: (i) => page.setRenderer(i)
            }
        }

        SettingRow {
            rowId: "directFrameMapping"
            title: qsTr("Frame delivery")
            help: qsTr("Direct hands each decoded frame straight to the renderer (lowest latency). Frame queue buffers frames and allows a frame mixer.")
            applies: "restart"
            value: Chiaki.settings.directFrameMapping
            defaultValue: true
            defaultText: qsTr("Direct")
            onResetRequested: page.setDirectFrameMapping(true)
            SegmentedControl {
                width: parent.width
                model: [qsTr("Direct"), qsTr("Frame queue")]
                currentIndex: Chiaki.settings.directFrameMapping ? 0 : 1
                onActivated: (i) => page.setDirectFrameMapping(i === 0)
            }
        }

        SettingRow {
            rowId: "placeboFrameMixer"
            // Only with frame queue: hidden (not greyed) while frame delivery is Direct
            visible: !Chiaki.settings.directFrameMapping
            title: qsTr("Frame mixer")
            help: qsTr("Blends frames when the stream and display rates differ. None keeps every frame sharp.")
            applies: "live"
            value: Chiaki.settings.placeboFrameMixer
            defaultValue: 0
            defaultText: qsTr("None")
            onResetRequested: Chiaki.settings.placeboFrameMixer = 0
            C.ComboBox {
                width: parent.width
                model: [qsTr("None"), qsTr("Oversample"), qsTr("Hermite"), qsTr("Linear"), qsTr("Cubic")]
                currentIndex: Chiaki.settings.directFrameMapping ? 0 : Chiaki.settings.placeboFrameMixer
                onActivated: (index) => Chiaki.settings.placeboFrameMixer = index
            }
        }

        SettingRow {
            rowId: "decoder"
            title: qsTr("Video decoder")
            help: page.lastPipeline.length > 0
                ? qsTr("Last used: %1").arg(page.lastPipeline)
                : qsTr("Automatic picks the fastest decoder that works on %1.").arg(Chiaki.caps.deviceNoun)
            applies: "next"
            value: Chiaki.settings.decoder
            defaultValue: "auto"
            defaultText: qsTr("Automatic")
            controlWidth: 380 * Theme.s
            onResetRequested: Chiaki.settings.decoder = "auto"
            C.ComboBox {
                id: decoderCombo
                readonly property var ids: Chiaki.settings.availableDecoders
                width: parent.width
                model: Array.from(ids).map((id) => page.decoderName(id))
                currentIndex: Math.max(0, ids.indexOf(Chiaki.settings.decoder === "" ? "none" : Chiaki.settings.decoder))
                // "none" is stored as "" (software), as before.
                onActivated: (index) => Chiaki.settings.decoder = ids[index] === "none" ? "" : ids[index]
            }
        }

        SettingRow {
            rowId: "useZeroCopy"
            title: qsTr("Zero copy")
            help: qsTr("Keeps decoded frames on the GPU instead of copying them through system memory.")
            applies: "next"
            value: Chiaki.settings.useZeroCopy
            defaultValue: true
            defaultText: qsTr("On")
            onResetRequested: Chiaki.settings.useZeroCopy = true
            Toggle {
                checked: Chiaki.settings.useZeroCopy
                onToggled: Chiaki.settings.useZeroCopy = checked
            }
        }

        SettingRow {
            rowId: "d3d11VkBridge"
            visible: Chiaki.caps.d3d11Bridge
            title: qsTr("Direct3D 11 → Vulkan bridge")
            note: Chiaki.window.runtimeRendererBackend === 1 ? qsTr("Inactive while OpenGL is in use.") : ""
            help: qsTr("Hands Direct3D 11 decoded frames to the Vulkan renderer without a copy through system memory.")
            applies: "next"
            overrideKey: "CHIAKI_D3D11_VK_BRIDGE"
            value: Chiaki.settings.d3d11VkBridge
            defaultValue: true
            defaultText: qsTr("On")
            recommendedValue: page.bridgeAdvice ? page.bridgeAdvice.value : undefined
            recommendedText: page.bridgeAdvice ? page.bridgeAdvice.text : ""
            recommendedReason: page.bridgeAdvice ? page.bridgeAdvice.reason : ""
            onResetRequested: Chiaki.settings.d3d11VkBridge = true
            Toggle {
                checked: Chiaki.settings.d3d11VkBridge
                onToggled: Chiaki.settings.d3d11VkBridge = checked
            }
        }

        SettingRow {
            rowId: "vulkanDecodeMode"
            visible: page.intelGpu
            title: qsTr("Vulkan video decoding (Intel)")
            note: Chiaki.window.runtimeRendererBackend === 1 ? qsTr("Inactive while OpenGL is in use.") : ""
            help: qsTr("Automatic decodes with Direct3D 11 and hands frames to Vulkan without a copy (with the Direct3D 11 to Vulkan bridge on). Always uses Vulkan decoding, which made Intel's Windows driver lose the GPU in testing; try it after a driver update.")
            applies: "next"
            overrideKey: "CHIAKI_VK_DECODE"
            value: Chiaki.settings.vulkanDecodeMode
            defaultValue: 0
            defaultText: qsTr("Automatic")
            recommendedValue: page.vkDecodeAdvice ? page.vkDecodeAdvice.value : undefined
            recommendedText: page.vkDecodeAdvice ? page.vkDecodeAdvice.text : ""
            recommendedReason: page.vkDecodeAdvice ? page.vkDecodeAdvice.reason : ""
            onResetRequested: Chiaki.settings.vulkanDecodeMode = 0
            SegmentedControl {
                width: parent.width
                model: [qsTr("Automatic"), qsTr("Always"), qsTr("Never")]
                currentIndex: Chiaki.settings.vulkanDecodeMode
                onActivated: (i) => Chiaki.settings.vulkanDecodeMode = i
            }
        }

        SettingRow {
            rowId: "intelVkDecodeFailed"
            visible: page.intelGpu && Chiaki.settings.intelVkDecodeFailed
            title: qsTr("Vulkan decoding failed earlier")
            help: qsTr("Automatic mode stopped using Vulkan decoding after it failed on %1. Reset to try it again in the next stream (for example after a driver update).").arg(Chiaki.caps.deviceNoun)
            AppButton {
                anchors.right: parent.right
                kind: "secondary"
                text: qsTr("Reset Vulkan decode failure")
                onClicked: Chiaki.settings.intelVkDecodeFailed = false
            }
        }

        SettingRow {
            rowId: "vulkanDeferredSwap"
            // Only shown while on, so it can be turned off again.
            visible: Chiaki.settings.vulkanDeferredSwap
            title: qsTr("Vulkan deferred swap")
            help: qsTr("Presents the frame from a separate step. Can help on drivers that block while presenting; usually adds latency.")
            applies: "next"
            value: Chiaki.settings.vulkanDeferredSwap
            defaultValue: false
            defaultText: qsTr("Off")
            onResetRequested: Chiaki.settings.vulkanDeferredSwap = false
            Toggle {
                checked: Chiaki.settings.vulkanDeferredSwap
                onToggled: Chiaki.settings.vulkanDeferredSwap = checked
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
