import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"
import "../ui/SystemAdvice.js" as SystemAdvice
import "../controls" as C

// Settings > Advanced (not folded): interface size at the top, then port guessing and video decoding
// (renderer, decoder, zero copy).
SettingsPage {
    id: page
    property Item shell: null

    // Per-PC recommendations (SystemAdvice.js); null where a setting does not apply to this PC.
    readonly property var rendererAdvice: SystemAdvice.renderer(Chiaki.systemInfo)
    readonly property var zeroCopyAdvice: SystemAdvice.zeroCopy(Chiaki.systemInfo)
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

    component Toggle: C.CheckBox {
        anchors.right: parent ? parent.right : undefined
        text: checked ? qsTr("On") : qsTr("Off")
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
    }

    // ---------------- Network tuning ----------------
    SettingCard {
        title: qsTr("Network tuning")

        SettingRow {
            rowId: "useTailscale"
            title: qsTr("Use Tailscale when away")
            help: qsTr("For players who have set up Tailscale at home. Play then uses it instead of PlayStation Network, and the menu of your console shows it. At home nothing changes.")
            applies: "next"
            value: Chiaki.settings.useTailscale
            defaultValue: false
            defaultText: qsTr("Off")
            recommendedValue: false
            recommendedText: qsTr("leave at default (%1)").arg(qsTr("Off"))
            onResetRequested: Chiaki.settings.useTailscale = false
            Toggle {
                checked: Chiaki.settings.useTailscale
                onToggled: Chiaki.settings.useTailscale = checked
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
            overrideKey: "CHIAKI_D3D11_VK_BRIDGE"
            value: Chiaki.settings.useZeroCopy
            defaultValue: true
            defaultText: qsTr("On")
            recommendedValue: page.zeroCopyAdvice ? page.zeroCopyAdvice.value : undefined
            recommendedText: page.zeroCopyAdvice ? page.zeroCopyAdvice.text : ""
            recommendedReason: page.zeroCopyAdvice ? page.zeroCopyAdvice.reason : ""
            onResetRequested: Chiaki.settings.useZeroCopy = true
            Toggle {
                checked: Chiaki.settings.useZeroCopy
                onToggled: Chiaki.settings.useZeroCopy = checked
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
