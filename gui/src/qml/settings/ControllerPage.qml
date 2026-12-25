import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "../ui"
import "../controls" as C

// Settings > Controller: vibration strength, touchpad clicks and the stream menu combo; Bluetooth
// haptics, the D-pad as touchpad, button layout and gamepad (SDL) mapping under "advanced". Steam Deck rows exist only on Linux.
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
    readonly property var edgePaddleActions: [
        qsTr("Controller profile (default)"),
        qsTr("Cross"), qsTr("Circle"), qsTr("Square"), qsTr("Triangle"),
        qsTr("D-pad left"), qsTr("D-pad right"), qsTr("D-pad up"), qsTr("D-pad down"),
        "L1", "R1", "L3", "R3",
        qsTr("Options"), qsTr("Create"), qsTr("Touchpad"), qsTr("PS"),
        "L2", "R2",
        qsTr("Toggle mic mute"), qsTr("Quick settings (F1)"),
        qsTr("Toggle stats (F2)"), qsTr("Toggle picture filters")
    ]
    readonly property var edgeStickCurves: [
        qsTr("Default"), qsTr("Quick"), qsTr("Precise"), qsTr("Steady"), qsTr("Digital"), qsTr("Dynamic")
    ]
    readonly property var edgeTriggerStopValues: [100, 55, 25]
    readonly property var edgeTriggerStopLabels: [qsTr("Full"), qsTr("Medium"), qsTr("Short")]
    function triggerStopIndex(pct) {
        if (pct <= 35) return 2;
        if (pct <= 75) return 1;
        return 0;
    }
    function comboText(values) {
        const parts = [];
        for (const v of values) {
            if (v > 0 && v < buttonNames.length)
                parts.push(buttonNames[v]);
        }
        return parts.join(" + ");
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
        title: qsTr("Vibration and touchpad")

        SettingRow {
            rowId: "vibrationStrength"
            title: qsTr("Vibration strength")
            help: qsTr("How strongly the controller vibrates. 100 % is how the game sends it, 0 % is no vibration.")
            applies: "live"
            value: Chiaki.settings.vibrationStrength
            defaultValue: 100
            defaultText: "100 %"
            recommendedValue: 100
            recommendedText: "100 %"
            onResetRequested: { Chiaki.settings.vibrationStrength = 100; page.reloadInput(); }
            ValueSlider {
                from: 0
                to: 400
                stepSize: 10
                value: Chiaki.settings.vibrationStrength
                valueText: value < 1 ? qsTr("Off") : qsTr("%1 %").arg(Math.round(value))
                onMoved: (v) => { Chiaki.settings.vibrationStrength = Math.round(v); page.reloadInput(); }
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

    // ---------------- DualSense Edge ----------------
    SettingCard {
        title: qsTr("DualSense Edge")

        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
            color: Chiaki.dualSenseEdgeConnected ? Theme.accent : Theme.textSubtle
            font.bold: Chiaki.dualSenseEdgeConnected
            text: Chiaki.dualSenseEdgeConnected
                ? qsTr("Connected: %1. Onboard Fn profiles (Fn + Triangle/Circle/Cross/Square) work automatically; settings below apply live.").arg(Chiaki.dualSenseEdgeStatus)
                : qsTr("Connect a DualSense Edge over USB or Bluetooth. Back paddles, Fn buttons, physical trigger stops and stick curves apply live.")
        }

        SettingRow {
            rowId: "edgePaddleLb"
            title: qsTr("Left back paddle (LB)")
            help: qsTr("Remap the left back paddle inside Chiaki-Zero, or leave on Controller profile to use your PS5 hardware profile.")
            applies: "live"
            controlWidth: 260 * Theme.s
            value: Chiaki.settings.edgePaddleLb
            defaultValue: 0
            defaultText: qsTr("Controller profile (default)")
            onResetRequested: Chiaki.settings.edgePaddleLb = 0
            C.ComboBox {
                width: parent.width
                model: page.edgePaddleActions
                currentIndex: Math.max(0, Math.min(page.edgePaddleActions.length - 1, Chiaki.settings.edgePaddleLb))
                onActivated: (i) => Chiaki.settings.edgePaddleLb = i
            }
        }

        SettingRow {
            rowId: "edgePaddleRb"
            title: qsTr("Right back paddle (RB)")
            help: qsTr("Remap the right back paddle inside Chiaki-Zero, or leave on Controller profile to use your PS5 hardware profile.")
            applies: "live"
            controlWidth: 260 * Theme.s
            value: Chiaki.settings.edgePaddleRb
            defaultValue: 0
            defaultText: qsTr("Controller profile (default)")
            onResetRequested: Chiaki.settings.edgePaddleRb = 0
            C.ComboBox {
                width: parent.width
                model: page.edgePaddleActions
                currentIndex: Math.max(0, Math.min(page.edgePaddleActions.length - 1, Chiaki.settings.edgePaddleRb))
                onActivated: (i) => Chiaki.settings.edgePaddleRb = i
            }
        }

        SettingRow {
            rowId: "edgePaddleFnL"
            title: qsTr("Left Fn button (Fn-L)")
            help: qsTr("Map the left function button to a PlayStation button or a quick action like F1 menu, F2 stats or mic mute.")
            applies: "live"
            controlWidth: 260 * Theme.s
            value: Chiaki.settings.edgePaddleFnL
            defaultValue: 0
            defaultText: qsTr("Controller profile (default)")
            onResetRequested: Chiaki.settings.edgePaddleFnL = 0
            C.ComboBox {
                width: parent.width
                model: page.edgePaddleActions
                currentIndex: Math.max(0, Math.min(page.edgePaddleActions.length - 1, Chiaki.settings.edgePaddleFnL))
                onActivated: (i) => Chiaki.settings.edgePaddleFnL = i
            }
        }

        SettingRow {
            rowId: "edgePaddleFnR"
            title: qsTr("Right Fn button (Fn-R)")
            help: qsTr("Map the right function button to a PlayStation button or a quick action like F1 menu, F2 stats or mic mute.")
            applies: "live"
            controlWidth: 260 * Theme.s
            value: Chiaki.settings.edgePaddleFnR
            defaultValue: 0
            defaultText: qsTr("Controller profile (default)")
            onResetRequested: Chiaki.settings.edgePaddleFnR = 0
            C.ComboBox {
                width: parent.width
                model: page.edgePaddleActions
                currentIndex: Math.max(0, Math.min(page.edgePaddleActions.length - 1, Chiaki.settings.edgePaddleFnR))
                onActivated: (i) => Chiaki.settings.edgePaddleFnR = i
            }
        }

        SettingRow {
            rowId: "edgeL2TriggerMax"
            title: qsTr("L2 physical trigger stop")
            help: qsTr("Match the L2 slider on the back of your DualSense Edge so Medium or Short stop still reaches 100 % in games.")
            applies: "live"
            controlWidth: 300 * Theme.s
            value: Chiaki.settings.edgeL2TriggerMax
            defaultValue: 100
            defaultText: qsTr("Full")
            onResetRequested: Chiaki.settings.edgeL2TriggerMax = 100
            SegmentedControl {
                width: parent.width
                model: page.edgeTriggerStopLabels
                currentIndex: page.triggerStopIndex(Chiaki.settings.edgeL2TriggerMax)
                onActivated: (i) => Chiaki.settings.edgeL2TriggerMax = page.edgeTriggerStopValues[i]
            }
        }

        SettingRow {
            rowId: "edgeR2TriggerMax"
            title: qsTr("R2 physical trigger stop")
            help: qsTr("Match the R2 slider on the back of your DualSense Edge so Medium or Short stop still reaches 100 % in games.")
            applies: "live"
            controlWidth: 300 * Theme.s
            value: Chiaki.settings.edgeR2TriggerMax
            defaultValue: 100
            defaultText: qsTr("Full")
            onResetRequested: Chiaki.settings.edgeR2TriggerMax = 100
            SegmentedControl {
                width: parent.width
                model: page.edgeTriggerStopLabels
                currentIndex: page.triggerStopIndex(Chiaki.settings.edgeR2TriggerMax)
                onActivated: (i) => Chiaki.settings.edgeR2TriggerMax = page.edgeTriggerStopValues[i]
            }
        }
    }

    // ---------------- Buttons ----------------
    SettingCard {
        title: qsTr("Stream menu")

        SettingRow {
            rowId: "streamMenuShortcut"
            title: qsTr("Stream menu combo")
            help: {
                const combo = page.comboText([Chiaki.settings.streamMenuShortcut1, Chiaki.settings.streamMenuShortcut2,
                                              Chiaki.settings.streamMenuShortcut3, Chiaki.settings.streamMenuShortcut4]);
                return (combo.length > 0
                        ? qsTr("Press these buttons together to open the stream menu: %1. \"Not used\" in all four turns it off.").arg(combo)
                        : qsTr("Off. Choose buttons to open the stream menu with the controller."))
                    + " " + qsTr("Keyboard: F1 or %1+O.").arg(Chiaki.caps.modifierLabel);
            }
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
            title: qsTr("Bluetooth")
            visible: Chiaki.caps.btHaptics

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
        }

        SettingCard {
            title: qsTr("DualSense Edge stick & trigger tuning")

            SettingRow {
                rowId: "edgeTriggerDeadzone"
                title: qsTr("Trigger deadzone")
                help: qsTr("Ignore light accidental pressure on L2 and R2 up to this threshold.")
                applies: "live"
                value: Chiaki.settings.edgeTriggerDeadzone
                defaultValue: 0
                defaultText: "0 %"
                onResetRequested: Chiaki.settings.edgeTriggerDeadzone = 0
                ValueSlider {
                    from: 0
                    to: 25
                    stepSize: 1
                    value: Chiaki.settings.edgeTriggerDeadzone
                    valueText: qsTr("%1 %").arg(Math.round(value))
                    onMoved: (v) => Chiaki.settings.edgeTriggerDeadzone = Math.round(v)
                }
            }

            SettingRow {
                rowId: "edgeLeftStickCurve"
                title: qsTr("Left stick curve")
                help: qsTr("Response curve for the left stick, matching PlayStation DualSense Edge profiles.")
                applies: "live"
                controlWidth: 220 * Theme.s
                value: Chiaki.settings.edgeLeftStickCurve
                defaultValue: 0
                defaultText: qsTr("Default")
                onResetRequested: Chiaki.settings.edgeLeftStickCurve = 0
                C.ComboBox {
                    width: parent.width
                    model: page.edgeStickCurves
                    currentIndex: Math.max(0, Math.min(page.edgeStickCurves.length - 1, Chiaki.settings.edgeLeftStickCurve))
                    onActivated: (i) => Chiaki.settings.edgeLeftStickCurve = i
                }
            }

            SettingRow {
                rowId: "edgeLeftStickDeadzone"
                title: qsTr("Left stick deadzone")
                help: qsTr("Circular inner deadzone for the left stick (0 % = none).")
                applies: "live"
                value: Chiaki.settings.edgeLeftStickDeadzone
                defaultValue: 0
                defaultText: "0 %"
                onResetRequested: Chiaki.settings.edgeLeftStickDeadzone = 0
                ValueSlider {
                    from: 0
                    to: 30
                    stepSize: 1
                    value: Chiaki.settings.edgeLeftStickDeadzone
                    valueText: qsTr("%1 %").arg(Math.round(value))
                    onMoved: (v) => Chiaki.settings.edgeLeftStickDeadzone = Math.round(v)
                }
            }

            SettingRow {
                rowId: "edgeRightStickCurve"
                title: qsTr("Right stick curve")
                help: qsTr("Response curve for the right stick (aiming and camera).")
                applies: "live"
                controlWidth: 220 * Theme.s
                value: Chiaki.settings.edgeRightStickCurve
                defaultValue: 0
                defaultText: qsTr("Default")
                onResetRequested: Chiaki.settings.edgeRightStickCurve = 0
                C.ComboBox {
                    width: parent.width
                    model: page.edgeStickCurves
                    currentIndex: Math.max(0, Math.min(page.edgeStickCurves.length - 1, Chiaki.settings.edgeRightStickCurve))
                    onActivated: (i) => Chiaki.settings.edgeRightStickCurve = i
                }
            }

            SettingRow {
                rowId: "edgeRightStickDeadzone"
                title: qsTr("Right stick deadzone")
                help: qsTr("Circular inner deadzone for the right stick (0 % = none).")
                applies: "live"
                value: Chiaki.settings.edgeRightStickDeadzone
                defaultValue: 0
                defaultText: "0 %"
                onResetRequested: Chiaki.settings.edgeRightStickDeadzone = 0
                ValueSlider {
                    from: 0
                    to: 30
                    stepSize: 1
                    value: Chiaki.settings.edgeRightStickDeadzone
                    valueText: qsTr("%1 %").arg(Math.round(value))
                    onMoved: (v) => Chiaki.settings.edgeRightStickDeadzone = Math.round(v)
                }
            }
        }

        SettingCard {
            title: qsTr("Buttons")

            SettingRow {
                rowId: "dpadTouchShortcut"
                title: qsTr("D-pad as touchpad: button combo")
                help: {
                    const combo = page.comboText([Chiaki.settings.dpadTouchShortcut1, Chiaki.settings.dpadTouchShortcut2,
                                                  Chiaki.settings.dpadTouchShortcut3, Chiaki.settings.dpadTouchShortcut4]);
                    return combo.length > 0
                        ? qsTr("For controllers without a touchpad: press these buttons together and the D-pad moves a finger on the touchpad, press them again to go back: %1. \"Not used\" in all four turns it off.").arg(combo)
                        : qsTr("Off. Choose buttons to use the D-pad as a touchpad, for controllers without one.");
                }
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
