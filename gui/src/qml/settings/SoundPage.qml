import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"
import "../ui/SettingText.js" as SettingText
import "../controls" as C

// Settings > Sound: volume, output device and microphone; latency, mic at start and speech processing
// under "advanced".
SettingsPage {
    id: page
    property Item shell: null

    readonly property bool speexAvailable: typeof Chiaki.settings.speechProcessing !== "undefined"

    Component.onCompleted: Chiaki.settings.refreshAudioDevices()
    onVisibleChanged: if (visible) Chiaki.settings.refreshAudioDevices()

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

    // ---------------- Sound ----------------
    SettingCard {
        title: qsTr("Sound")

        SettingRow {
            rowId: "audioVolume"
            title: SettingText.title("volume")
            help: SettingText.help("volume")
            applies: "live"
            value: Chiaki.settings.audioVolume
            defaultValue: 128
            defaultText: "100 %"
            recommendedValue: 128
            recommendedText: SettingText.recommended("volume")
            onResetRequested: Chiaki.settings.audioVolume = 128
            ValueSlider {
                from: 0
                to: 128
                stepSize: 1
                value: Chiaki.settings.audioVolume
                valueText: qsTr("%1 %").arg(Math.round(value / 128 * 100))
                onMoved: (v) => Chiaki.settings.audioVolume = Math.round(v)
            }
        }

        SettingRow {
            rowId: "audioOutDevice"
            title: SettingText.title("outputDevice")
            help: SettingText.help("outputDevice")
            applies: "live"
            value: Chiaki.settings.audioOutDevice
            defaultValue: ""
            defaultText: qsTr("Automatic")
            controlWidth: 420 * Theme.s
            recommendedValue: ""
            recommendedText: SettingText.recommended("outputDevice")
            onResetRequested: Chiaki.settings.audioOutDevice = ""
            C.ComboBox {
                width: parent.width
                model: [qsTr("Automatic")].concat(Chiaki.settings.availableAudioOutDevices)
                currentIndex: Math.max(0, model.indexOf(Chiaki.settings.audioOutDevice))
                onActivated: (index) => Chiaki.settings.audioOutDevice = index ? model[index] : ""
            }
        }

        SettingRow {
            rowId: "audioInDevice"
            title: qsTr("Microphone")
            help: qsTr("Used for PS5 voice chat.")
            applies: "next"
            value: Chiaki.settings.audioInDevice
            defaultValue: ""
            defaultText: qsTr("Automatic")
            controlWidth: 420 * Theme.s
            recommendedValue: ""
            recommendedText: qsTr("Automatic")
            onResetRequested: Chiaki.settings.audioInDevice = ""
            C.ComboBox {
                width: parent.width
                model: [qsTr("Automatic")].concat(Chiaki.settings.availableAudioInDevices)
                currentIndex: Math.max(0, model.indexOf(Chiaki.settings.audioInDevice))
                onActivated: (index) => Chiaki.settings.audioInDevice = index ? model[index] : ""
            }
        }
    }

    // ---------------- Advanced ----------------
    ExpertSection {
        SettingCard {
            title: qsTr("Latency")

            SettingRow {
                rowId: "audioLowLatency"
                title: SettingText.title("lowLatencyAudio")
                help: SettingText.help("lowLatencyAudio")
                applies: "next"
                overrideKey: "CHIAKI_EXP_AUDIO_LOWLAT"
                value: Chiaki.settings.audioLowLatency
                defaultValue: true
                defaultText: qsTr("On")
                recommendedValue: true
                recommendedText: SettingText.recommended("lowLatencyAudio")
                onResetRequested: Chiaki.settings.audioLowLatency = true
                Toggle {
                    checked: Chiaki.settings.audioLowLatency
                    onToggled: Chiaki.settings.audioLowLatency = checked
                }
            }

            // Only shown while low-latency audio is off (low latency sizes the queue itself, ≈ 40 ms).
            SettingRow {
                rowId: "audioBufferSize"
                visible: !Chiaki.settings.audioLowLatency
                title: qsTr("Audio buffer")
                help: qsTr("Only used when low-latency audio is off.")
                applies: "next"
                value: Chiaki.settings.audioBufferSize || 5760
                defaultValue: 5760
                defaultText: "30 ms"
                recommendedValue: 5760
                recommendedText: "30 ms"
                onResetRequested: Chiaki.settings.audioBufferSize = 0
                ValueSlider {
                    from: 1
                    to: 10
                    stepSize: 1
                    value: Chiaki.settings.audioBufferSize ? Chiaki.settings.audioBufferSize / 1920 : 3
                    valueText: qsTr("%1 ms").arg(Math.round(value) * 10)
                    onMoved: (v) => Chiaki.settings.audioBufferSize = Math.round(v) * 1920
                }
            }
        }

        SettingCard {
            title: qsTr("Microphone")

            SettingRow {
                rowId: "startMicUnmuted"
                title: qsTr("Microphone on at start")
                help: qsTr("Starts each stream with the mic open (%1+M toggles it).").arg(Chiaki.caps.modifierLabel)
                applies: "next"
                value: Chiaki.settings.startMicUnmuted
                defaultValue: false
                defaultText: qsTr("Off")
                recommendedValue: false
                recommendedText: qsTr("Off")
                onResetRequested: Chiaki.settings.startMicUnmuted = false
                Toggle {
                    checked: Chiaki.settings.startMicUnmuted
                    onToggled: Chiaki.settings.startMicUnmuted = checked
                }
            }

            // Speech processing exists only in builds with speex; its levels show only while it is on.
            SettingRow {
                rowId: "speechProcessing"
                visible: page.speexAvailable
                title: qsTr("Speech processing")
                help: qsTr("Noise suppression and echo cancellation for the microphone.")
                applies: "next"
                value: page.speexAvailable ? Chiaki.settings.speechProcessing : false
                defaultValue: false
                defaultText: qsTr("Off")
                onResetRequested: Chiaki.settings.speechProcessing = false
                Toggle {
                    checked: page.speexAvailable ? Chiaki.settings.speechProcessing : false
                    onToggled: Chiaki.settings.speechProcessing = checked
                }
            }

            SettingRow {
                rowId: "noiseSuppressLevel"
                visible: page.speexAvailable && Chiaki.settings.speechProcessing
                title: qsTr("Noise to suppress")
                applies: "next"
                value: page.speexAvailable ? Chiaki.settings.noiseSuppressLevel : 6
                defaultValue: 6
                defaultText: "6 dB"
                onResetRequested: Chiaki.settings.noiseSuppressLevel = 6
                ValueSlider {
                    from: 0
                    to: 60
                    stepSize: 1
                    value: page.speexAvailable ? Chiaki.settings.noiseSuppressLevel : 6
                    valueText: qsTr("%1 dB").arg(Math.round(value))
                    onMoved: (v) => Chiaki.settings.noiseSuppressLevel = Math.round(v)
                }
            }

            SettingRow {
                rowId: "echoSuppressLevel"
                visible: page.speexAvailable && Chiaki.settings.speechProcessing
                title: qsTr("Echo to suppress")
                applies: "next"
                value: page.speexAvailable ? Chiaki.settings.echoSuppressLevel : 30
                defaultValue: 30
                defaultText: "30 dB"
                onResetRequested: Chiaki.settings.echoSuppressLevel = 30
                ValueSlider {
                    from: 0
                    to: 60
                    stepSize: 1
                    value: page.speexAvailable ? Chiaki.settings.echoSuppressLevel : 30
                    valueText: qsTr("%1 dB").arg(Math.round(value))
                    onMoved: (v) => Chiaki.settings.echoSuppressLevel = Math.round(v)
                }
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
