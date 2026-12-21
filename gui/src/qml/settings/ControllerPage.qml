import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "../ui"
import "../controls" as C

// Settings > Controller: haptics intensity and the stream menu combo; rumble strength, Bluetooth
// haptics, rumble details, D-pad touchpad emulation, button layout and gamepad (SDL) mapping under
// "advanced". Steam Deck rows exist only on Linux.
SettingsPage {
    id: page
    property Item shell: null
    property bool quitControllerMapping: true
    // Input settings are re-read by a running stream (U5 adds reloadInputSettings).
    function reloadInput() {
        if (Chiaki.session && typeof Chiaki.session.reloadInputSettings === "function")
            Chiaki.session.reloadInputSettings();
    }
    readonly property var buttonNames: [qsTr("Not used"), qsTr("Cross"), qsTr("Circle"), qsTr("Square"), qsTr("Triangle"),
        qsTr("D-pad left"), qsTr("D-pad right"), qsTr("D-pad up"), qsTr("D-pad down"), "L1", "R1", "L3", "R3",
        qsTr("Options"), qsTr("Create"), qsTr("Touchpad"), qsTr("PS")]
    function comboText(values) {
        const parts = [];
        for (const v of values) {
            if (v > 0 && v < buttonNames.length)
                parts.push(buttonNames[v]);
        }
        return parts.length ? parts.join(" + ") : qsTr("none");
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
    // Four combo boxes for a button combination (values index buttonNames).
    component ComboRow: RowLayout {
        id: comboRow
        property var values: [0, 0, 0, 0]
        property var names: []
        signal changed(int slot, int value)
        width: parent ? parent.width : implicitWidth
        spacing: Theme.space2
        Repeater {
            model: 4
            C.ComboBox {
                required property int index
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitContentWidthPolicy: ComboBox.ContentItemImplicitWidth
                model: comboRow.names
                currentIndex: comboRow.values[index]
                onActivated: (i) => comboRow.changed(index, i)
            }
        }
    }

    // ---------------- Rumble & haptics ----------------
    SettingCard {
        title: qsTr("Haptics")

        SettingRow {
            rowId: "hapticOverride"
            title: qsTr("Haptics intensity")
            help: qsTr("Scales the game's DualSense haptics.")
            applies: "live"
            value: Chiaki.settings.hapticOverride
            defaultValue: 1.0
            defaultText: qsTr("PS5 setting (100 %)")
            recommendedValue: 1.0
            recommendedText: "100 %"
            onResetRequested: { Chiaki.settings.hapticOverride = 1.0; page.reloadInput(); }
            ValueSlider {
                from: 0
                to: 2
                stepSize: 0.1
                value: Chiaki.settings.hapticOverride
                valueText: Math.abs(value - 1.0) < 0.01 ? qsTr("PS5 setting") : qsTr("%1 %").arg(Math.round(value * 100))
                onMoved: (v) => { Chiaki.settings.hapticOverride = Math.round(v * 10) / 10; page.reloadInput(); }
            }
        }

        SettingRow {
            rowId: "touchpadClicksOnly"
            title: qsTr("Touchpad: clicks only")
            help: qsTr("Touching or resting a finger on the DualSense touchpad sends nothing; only a real click does. Turn off for games that use swipes.")
            applies: "live"
            value: Chiaki.settings.touchpadClicksOnly
            defaultValue: true
            defaultText: qsTr("On")
            onResetRequested: { Chiaki.settings.touchpadClicksOnly = true; page.reloadInput(); }
            Toggle {
                checked: Chiaki.settings.touchpadClicksOnly
                onToggled: { Chiaki.settings.touchpadClicksOnly = checked; page.reloadInput(); }
            }
        }
    }

    // ---------------- Buttons ----------------
    SettingCard {
        title: qsTr("Stream menu")

        SettingRow {
            rowId: "streamMenuEnabled"
            title: qsTr("Stream menu button combo")
            help: qsTr("Press these buttons together to open the stream menu (keyboard: F1 or %1+O).").arg(Chiaki.caps.modifierLabel)
            applies: "live"
            value: Chiaki.settings.streamMenuEnabled
            defaultValue: true
            defaultText: qsTr("On")
            recommendedValue: true
            recommendedText: qsTr("On")
            onResetRequested: Chiaki.settings.streamMenuEnabled = true
            Toggle {
                checked: Chiaki.settings.streamMenuEnabled
                onToggled: Chiaki.settings.streamMenuEnabled = checked
            }
        }

        SettingRow {
            rowId: "streamMenuShortcut"
            visible: Chiaki.settings.streamMenuEnabled
            title: qsTr("Stream menu combo")
            help: qsTr("Hold these buttons together: %1.").arg(page.comboText(
                [Chiaki.settings.streamMenuShortcut1, Chiaki.settings.streamMenuShortcut2,
                 Chiaki.settings.streamMenuShortcut3, Chiaki.settings.streamMenuShortcut4]))
            applies: "live"
            controlWidth: 560 * Theme.s
            value: [Chiaki.settings.streamMenuShortcut1, Chiaki.settings.streamMenuShortcut2,
                    Chiaki.settings.streamMenuShortcut3, Chiaki.settings.streamMenuShortcut4].join(",")
            defaultValue: "9,10,11,12"
            defaultText: "L1 + R1 + L3 + R3"
            recommendedValue: "9,10,11,12"
            recommendedText: "L1+R1+L3+R3"
            onResetRequested: {
                Chiaki.settings.streamMenuShortcut1 = 9;
                Chiaki.settings.streamMenuShortcut2 = 10;
                Chiaki.settings.streamMenuShortcut3 = 11;
                Chiaki.settings.streamMenuShortcut4 = 12;
            }
            ComboRow {
                names: page.buttonNames
                values: [Chiaki.settings.streamMenuShortcut1, Chiaki.settings.streamMenuShortcut2,
                         Chiaki.settings.streamMenuShortcut3, Chiaki.settings.streamMenuShortcut4]
                onChanged: (slot, v) => {
                    switch (slot) {
                    case 0: Chiaki.settings.streamMenuShortcut1 = v; break;
                    case 1: Chiaki.settings.streamMenuShortcut2 = v; break;
                    case 2: Chiaki.settings.streamMenuShortcut3 = v; break;
                    case 3: Chiaki.settings.streamMenuShortcut4 = v; break;
                    }
                }
            }
        }
    }

    // ---------------- Advanced ----------------
    ExpertSection {
        SettingCard {
            title: qsTr("Rumble and Bluetooth haptics")

            SettingRow {
                rowId: "rumbleHapticsIntensity"
                title: qsTr("Rumble strength")
                help: qsTr("Strength of rumble on controllers without real haptics.")
                applies: "live"
                value: Chiaki.settings.rumbleHapticsIntensity
                defaultValue: 3
                defaultText: qsTr("Normal")
                recommendedValue: 3
                recommendedText: qsTr("Normal")
                onResetRequested: { Chiaki.settings.rumbleHapticsIntensity = 3; page.reloadInput(); }
                C.ComboBox {
                    width: parent.width
                    model: [qsTr("Off"), qsTr("Very weak"), qsTr("Weak"), qsTr("Normal"), qsTr("Strong"), qsTr("Very strong")]
                    currentIndex: Chiaki.settings.rumbleHapticsIntensity
                    onActivated: (index) => { Chiaki.settings.rumbleHapticsIntensity = index; page.reloadInput(); }
                }
            }

            SettingRow {
                rowId: "btHaptics"
                // DualSense haptics over Bluetooth exist on Windows only (Chiaki.caps)
                visible: Chiaki.caps.btHaptics
                title: qsTr("DualSense haptics over Bluetooth")
                help: qsTr("Plays real haptic feedback over Bluetooth instead of plain rumble.")
                applies: "next"
                overrideKey: "CHIAKI_EXP_BT_HAPTICS"
                value: Chiaki.settings.btHaptics
                defaultValue: true
                defaultText: qsTr("On")
                recommendedValue: true
                recommendedText: qsTr("On")
                onResetRequested: Chiaki.settings.btHaptics = true
                Toggle {
                    checked: Chiaki.settings.btHaptics
                    onToggled: Chiaki.settings.btHaptics = checked
                }
            }

            SettingRow {
                rowId: "btHapticsGain"
                visible: Chiaki.caps.btHaptics && Chiaki.settings.btHaptics
                title: qsTr("Bluetooth haptics strength")
                help: qsTr("Raise this if haptics feel weak over Bluetooth.")
                applies: "live"
                overrideKey: "CHIAKI_EXP_BT_HAPTICS_GAIN"
                value: Chiaki.settings.btHapticsGain
                defaultValue: 1.0
                defaultText: "1.0×"
                recommendedValue: 1.0
                recommendedText: "1.0"
                onResetRequested: { Chiaki.settings.btHapticsGain = 1.0; page.reloadInput(); }
                ValueSlider {
                    from: 0.1
                    to: 4.0
                    stepSize: 0.1
                    value: Chiaki.settings.btHapticsGain
                    valueText: qsTr("%1×").arg(value.toFixed(1))
                    onMoved: (v) => { Chiaki.settings.btHapticsGain = Math.round(v * 10) / 10; page.reloadInput(); }
                }
            }

            SettingRow {
                rowId: "rumbleEvents"
                title: qsTr("Game rumble events")
                help: qsTr("Also plays standard controller rumble from the game, not only converted DualSense haptics.")
                applies: "live"
                overrideKey: "CHIAKI_EXP_RUMBLE_EVENTS"
                value: Chiaki.settings.rumbleEvents
                defaultValue: true
                defaultText: qsTr("On")
                onResetRequested: { Chiaki.settings.rumbleEvents = true; page.reloadInput(); }
                Toggle {
                    checked: Chiaki.settings.rumbleEvents
                    onToggled: { Chiaki.settings.rumbleEvents = checked; page.reloadInput(); }
                }
            }

            SettingRow {
                rowId: "hapticGate"
                title: qsTr("Rumble from haptics: threshold")
                help: qsTr("For controllers without haptics: only haptics louder than this become rumble (0 = everything).")
                applies: "live"
                overrideKey: "CHIAKI_EXP_HAPTIC_GATE"
                value: Chiaki.settings.hapticGate
                defaultValue: 3000
                defaultText: "3000"
                onResetRequested: { Chiaki.settings.hapticGate = 3000; page.reloadInput(); }
                ValueSlider {
                    from: 0
                    to: 60000
                    stepSize: 500
                    value: Chiaki.settings.hapticGate
                    valueText: Math.round(value).toString()
                    onMoved: (v) => { Chiaki.settings.hapticGate = Math.round(v); page.reloadInput(); }
                }
            }
        }

        SettingCard {
            title: qsTr("Buttons")

            SettingRow {
                rowId: "dpadTouchEnabled"
                title: qsTr("D-pad touchpad emulation")
                help: qsTr("Only needed for controllers without a built-in touchpad.")
                applies: "next"
                value: Chiaki.settings.dpadTouchEnabled
                defaultValue: true
                defaultText: qsTr("On")
                onResetRequested: Chiaki.settings.dpadTouchEnabled = true
                Toggle {
                    checked: Chiaki.settings.dpadTouchEnabled
                    onToggled: Chiaki.settings.dpadTouchEnabled = checked
                }
            }

            SettingRow {
                rowId: "dpadTouchIncrement"
                visible: Chiaki.settings.dpadTouchEnabled
                title: qsTr("Touch swipe step")
                help: qsTr("How far one D-pad step moves on the touchpad.")
                applies: "next"
                value: Chiaki.settings.dpadTouchIncrement
                defaultValue: 30
                defaultText: "0.3 mm"
                onResetRequested: Chiaki.settings.dpadTouchIncrement = 30
                ValueSlider {
                    from: 1
                    to: 1079
                    stepSize: 1
                    value: Chiaki.settings.dpadTouchIncrement
                    valueText: qsTr("%1 mm").arg((value / 100).toFixed(2))
                    onMoved: (v) => Chiaki.settings.dpadTouchIncrement = Math.round(v)
                }
            }

            SettingRow {
                rowId: "dpadTouchShortcut"
                visible: Chiaki.settings.dpadTouchEnabled
                title: qsTr("D-pad normal / touch combo")
                help: qsTr("Hold these buttons together to switch: %1.").arg(page.comboText(
                    [Chiaki.settings.dpadTouchShortcut1, Chiaki.settings.dpadTouchShortcut2,
                     Chiaki.settings.dpadTouchShortcut3, Chiaki.settings.dpadTouchShortcut4]))
                applies: "next"
                controlWidth: 560 * Theme.s
                value: [Chiaki.settings.dpadTouchShortcut1, Chiaki.settings.dpadTouchShortcut2,
                        Chiaki.settings.dpadTouchShortcut3, Chiaki.settings.dpadTouchShortcut4].join(",")
                defaultValue: "9,10,7,0"
                defaultText: qsTr("L1 + R1 + D-pad up")
                onResetRequested: {
                    Chiaki.settings.dpadTouchShortcut1 = 9;
                    Chiaki.settings.dpadTouchShortcut2 = 10;
                    Chiaki.settings.dpadTouchShortcut3 = 7;
                    Chiaki.settings.dpadTouchShortcut4 = 0;
                }
                ComboRow {
                    names: page.buttonNames
                    values: [Chiaki.settings.dpadTouchShortcut1, Chiaki.settings.dpadTouchShortcut2,
                             Chiaki.settings.dpadTouchShortcut3, Chiaki.settings.dpadTouchShortcut4]
                    onChanged: (slot, v) => {
                        switch (slot) {
                        case 0: Chiaki.settings.dpadTouchShortcut1 = v; break;
                        case 1: Chiaki.settings.dpadTouchShortcut2 = v; break;
                        case 2: Chiaki.settings.dpadTouchShortcut3 = v; break;
                        case 3: Chiaki.settings.dpadTouchShortcut4 = v; break;
                        }
                    }
                }
            }

            SettingRow {
                rowId: "buttonsByPosition"
                title: qsTr("Buttons by position")
                help: qsTr("For Nintendo / Xbox layouts: use the button in the PlayStation position, not the one with the matching label.")
                applies: "next"
                value: Chiaki.settings.buttonsByPosition
                defaultValue: false
                defaultText: qsTr("Off")
                onResetRequested: Chiaki.settings.buttonsByPosition = false
                Toggle {
                    checked: Chiaki.settings.buttonsByPosition
                    onToggled: Chiaki.settings.buttonsByPosition = checked
                }
            }

            SettingRow {
                rowId: "allowJoystickBackgroundEvents"
                title: qsTr("Controller works in the background")
                help: qsTr("Keeps reading the controller when another window is in front.")
                applies: "restart"
                value: Chiaki.settings.allowJoystickBackgroundEvents
                defaultValue: true
                defaultText: qsTr("On")
                onResetRequested: Chiaki.settings.allowJoystickBackgroundEvents = true
                Toggle {
                    checked: Chiaki.settings.allowJoystickBackgroundEvents
                    onToggled: Chiaki.settings.allowJoystickBackgroundEvents = checked
                }
            }
        }

        SettingCard {
            title: qsTr("Gamepad mapping (SDL)")

            SettingRow {
                rowId: "controllerMapping"
                title: qsTr("Gamepad mapping")
                help: qsTr("Remaps the buttons of a non-PlayStation controller; choose it by pressing one of its buttons.")
                controlWidth: 420 * Theme.s
                RowLayout {
                    anchors.right: parent.right
                    spacing: Theme.space2
                    AppButton {
                        kind: "secondary"
                        text: qsTr("Change mapping…")
                        onClicked: mappingCaptureDialog.show(false)
                    }
                    AppButton {
                        kind: "tertiary"
                        text: qsTr("Reset mapping…")
                        onClicked: mappingCaptureDialog.show(true)
                    }
                }
            }
        }

        // Steam Deck (Linux builds with the Steam Deck support only). Always in the tree, hidden elsewhere,
        // so search finds the rows and the selftest can check them (never an inactive Loader).
        SettingCard {
            id: deckCard
            readonly property bool available: Qt.platform.os === "linux" && typeof Chiaki.settings.steamDeckHaptics !== "undefined"
            visible: available
            title: qsTr("Steam Deck")
            SettingRow {
                rowId: "steamDeckHaptics"
                title: qsTr("Steam Deck haptics")
                help: qsTr("True haptics on the Steam Deck: better quality but noisier.")
                value: Chiaki.settings.steamDeckHaptics === true
                defaultValue: false
                defaultText: qsTr("Off")
                onResetRequested: if (deckCard.available) Chiaki.settings.steamDeckHaptics = false
                Toggle {
                    checked: Chiaki.settings.steamDeckHaptics === true
                    onToggled: if (deckCard.available) Chiaki.settings.steamDeckHaptics = checked
                }
            }
            SettingRow {
                rowId: "verticalDeck"
                title: qsTr("Steam Deck vertical")
                help: qsTr("Use the Steam Deck held vertically (motion controls).")
                value: Chiaki.settings.verticalDeck === true
                defaultValue: false
                defaultText: qsTr("Off")
                onResetRequested: if (deckCard.available) Chiaki.settings.verticalDeck = false
                Toggle {
                    checked: Chiaki.settings.verticalDeck === true
                    onToggled: if (deckCard.available) Chiaki.settings.verticalDeck = checked
                }
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }

    // ---------------- controller capture (ported from the old SettingsDialog) ----------------
    Item {
        Layout.preferredHeight: 0
        Layout.preferredWidth: 0

        Timer {
            id: openTimer
            interval: 100
            onTriggered: {
                if (mappingCaptureDialog.resetMapping) {
                    if (!Chiaki.controllerMappingDefaultMapping) {
                        page.quitControllerMapping = false;
                        Chiaki.controllerMappingReset();
                    }
                    mappingCaptureDialog.close();
                } else {
                    root.showControllerMappingDialog();
                    page.quitControllerMapping = false;
                    mappingCaptureDialog.resetFocus = false;
                    mappingCaptureDialog.close();
                }
            }
        }

        Dialog {
            id: mappingCaptureDialog
            property bool resetFocus: true
            property bool resetMapping: false
            property Item restoreFocusItem: null
            parent: Overlay.overlay
            x: Math.round((parent.width - width) / 2)
            y: Math.round((parent.height - height) / 2)
            title: resetMapping ? qsTr("Reset gamepad mapping") : qsTr("Change gamepad mapping")
            modal: true
            standardButtons: Dialog.Close
            closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
            Material.roundedScale: Material.MediumScale

            function show(reset) {
                resetMapping = reset;
                restoreFocusItem = page.Window.window ? page.Window.window.activeFocusItem : null;
                open();
            }
            onOpened: {
                captureLabel.forceActiveFocus(Qt.TabFocusReason);
                Chiaki.beginControllerMapping(resetMapping);
            }
            onClosed: {
                if (resetFocus && restoreFocusItem)
                    restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
                resetFocus = true;
                if (page.quitControllerMapping)
                    Chiaki.controllerMappingQuit();
                else
                    page.quitControllerMapping = true;
            }

            Label {
                id: captureLabel
                text: qsTr("Press any button on the controller you want to map.")
                Keys.onEscapePressed: mappingCaptureDialog.close()
            }
        }

        Dialog {
            id: steamControllerDialog
            property Item restoreFocusItem: null
            parent: Overlay.overlay
            x: Math.round((parent.width - width) / 2)
            y: Math.round((parent.height - height) / 2)
            title: qsTr("Controller managed by Steam")
            modal: true
            standardButtons: Dialog.Close
            closePolicy: Popup.NoAutoClose
            Material.roundedScale: Material.MediumScale
            onOpened: steamLabel.forceActiveFocus(Qt.TabFocusReason)
            onClosed: {
                if (restoreFocusItem)
                    restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
            }
            Label {
                id: steamLabel
                width: Math.min(implicitWidth, 560 * Theme.s)
                wrapMode: Text.WordWrap
                text: qsTr("This controller is managed by Steam. Map it in Steam, or turn off Steam Input for this controller before mapping it here.")
                Keys.onReturnPressed: steamControllerDialog.close()
                Keys.onEscapePressed: steamControllerDialog.close()
            }
        }

        Connections {
            target: Chiaki
            function onControllerMappingInProgressChanged() {
                if (Chiaki.controllerMappingInProgress && mappingCaptureDialog.opened)
                    openTimer.start();
            }
            function onControllerMappingSteamControllerSelected() {
                if (!mappingCaptureDialog.opened)
                    return;
                steamControllerDialog.restoreFocusItem = mappingCaptureDialog.restoreFocusItem;
                mappingCaptureDialog.resetFocus = false;
                page.quitControllerMapping = false;
                mappingCaptureDialog.close();
                steamControllerDialog.open();
            }
        }
    }
}
