pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Window

import org.streetpea.chiaking

import "../ui"
import "../controls" as C

// Settings > Keyboard & mouse: play switch, binding preset, mouse aim tuning with a test area,
// mouse-as-touchpad, PS5 text entry and the key binding editor (diagram + grouped action list).
// Keyboard play is off by default (controller players): then only the switch, PS5 text entry and
// the always-available keys show. With it on, layout, mouse aim, sensitivity and invert show; the
// key binding editor and the fine tuning (aim details, vehicle keys, touchpad) are folded.
//
// Bindings are a JSON array of {input, action, mode, value} in Chiaki.settings.kbmBindingsJson.
// An empty JSON means "the preset in kbmPreset"; choosing a preset clears the JSON, editing a binding
// stores the full list and switches the preset to "custom". A running stream picks every change up
// through Chiaki.session.reloadInputSettings().
//
// Vehicle layer: sparse overrides in Chiaki.settings.kbmVehicleBindingsJson (same format; empty = the
// preset's vehicle defaults, "[]" = none). The binding editor edits either layer (editLayer); editing
// vehicle keys does not touch the on-foot list or the preset.
SettingsPage {
    id: page
    property Item shell: null
    // The in-game menu's "Key bindings…" opens this page in the stream overlay (no settings dialog,
    // so shell stays null): unfold the binding editor and focus it instead of the play switch.
    property bool openBindings: false
    Component.onCompleted: Qt.callLater(() => {
        if ((page.openBindings || !page.shell) && page.keyboardOn) {
            page.prepareRow("kbmBindings");
            Qt.callLater(() => page.focusRow("kbmBindings"));   // after the unfolded fold is laid out
        }
    })

    // ---- model ----------------------------------------------------------------------------------
    readonly property var presetIds: ["gaming", "classic", "menu", "custom"]
    readonly property var presetNames: [qsTr("Gaming"), qsTr("Classic"), qsTr("Menu navigation"), qsTr("Custom")]
    readonly property string preset: Chiaki.settings.kbmPreset
    readonly property int presetIndex: Math.max(0, presetIds.indexOf(preset))
    readonly property string effectiveJson: Chiaki.settings.kbmBindingsJson.length > 0
        ? Chiaki.settings.kbmBindingsJson
        : Chiaki.settings.kbmDefaultBindings(preset)
    readonly property var bindings: parseBindings(effectiveJson)
    readonly property bool keyboardOn: Chiaki.settings.keyboardEnabled
    readonly property bool aimPresetOk: preset === "gaming" || preset === "custom"
    readonly property bool aimOn: keyboardOn && Chiaki.settings.mouseAimEnabled && aimPresetOk

    // vehicle layer
    property string editLayer: "foot"       // "foot" | "vehicle": the layer the binding editor shows
    readonly property bool editingVehicle: editLayer === "vehicle"
    readonly property string vehicleJson: Chiaki.settings.kbmVehicleBindingsJson.length > 0
        ? Chiaki.settings.kbmVehicleBindingsJson
        : Chiaki.settings.kbmDefaultVehicleBindings(preset)
    readonly property var vehicleBindings: parseBindings(vehicleJson)
    readonly property bool vehicleOn: keyboardOn && vehicleBindings.length > 0
    readonly property string vehicleToggle: Chiaki.settings.kbmVehicleToggleInput
    readonly property string vehicleToggleName: vehicleToggle.length > 0 ? Chiaki.settings.kbmInputName(vehicleToggle) : ""
    // the list the editor works on
    readonly property var editBindings: editingVehicle ? vehicleBindings : bindings

    property string hoverAction: ""
    property string focusAction: ""
    property var editingBinding: null

    readonly property var groups: [
        { title: qsTr("Movement"), actions: ["LS_UP", "LS_DOWN", "LS_LEFT", "LS_RIGHT"] },
        { title: qsTr("Camera"), actions: ["RS_UP", "RS_DOWN", "RS_LEFT", "RS_RIGHT"] },
        { title: qsTr("Face buttons"), actions: ["CROSS", "CIRCLE", "SQUARE", "TRIANGLE"] },
        { title: qsTr("Shoulders and triggers"), actions: ["L1", "R1", "L2", "R2", "L3", "R3"] },
        { title: qsTr("D-pad"), actions: ["DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT"] },
        { title: qsTr("System"), actions: ["OPTIONS", "CREATE", "TOUCHPAD", "PS", "MIC"] },
        { title: qsTr("Modifiers"), actions: ["WALK", "TOUCHPAD_DRAG", "CAPTURE_TOGGLE"] }
    ]
    readonly property var actionNames: ({
        LS_UP: qsTr("Move forward"), LS_DOWN: qsTr("Move back"), LS_LEFT: qsTr("Move left"), LS_RIGHT: qsTr("Move right"),
        RS_UP: qsTr("Look up"), RS_DOWN: qsTr("Look down"), RS_LEFT: qsTr("Look left"), RS_RIGHT: qsTr("Look right"),
        CROSS: qsTr("Cross"), CIRCLE: qsTr("Circle"), SQUARE: qsTr("Square"), TRIANGLE: qsTr("Triangle"),
        L1: "L1", R1: "R1", L2: "L2", R2: "R2", L3: qsTr("L3 (left stick press)"), R3: qsTr("R3 (right stick press)"),
        DPAD_UP: qsTr("D-pad up"), DPAD_DOWN: qsTr("D-pad down"), DPAD_LEFT: qsTr("D-pad left"), DPAD_RIGHT: qsTr("D-pad right"),
        OPTIONS: qsTr("Options"), CREATE: qsTr("Create"), TOUCHPAD: qsTr("Touchpad click"), PS: qsTr("PS button"),
        MIC: qsTr("Microphone on / off"),
        WALK: qsTr("Walk (slower movement)"), TOUCHPAD_DRAG: qsTr("Mouse moves the touchpad finger"),
        CAPTURE_TOGGLE: qsTr("Capture / release the mouse"),
        VEHICLE_TOGGLE: qsTr("Toggle vehicle controls")
    })
    readonly property var actionHelp: ({
        RS_UP: qsTr("With mouse aim on, the mouse moves the camera too."),
        L2: qsTr("Triggers can be pulled part of the way (strength)."),
        R2: qsTr("Triggers can be pulled part of the way (strength)."),
        WALK: qsTr("While held, the movement keys push the left stick less (Walk speed below)."),
        TOUCHPAD_DRAG: qsTr("While held, moving the mouse slides a finger on the touchpad."),
        CAPTURE_TOGGLE: qsTr("Left Ctrl + left Alt always releases the mouse as well.")
    })

    function actionName(a) {
        return actionNames[a] !== undefined ? actionNames[a] : a;
    }
    function parseBindings(json) {
        try {
            const list = JSON.parse(json);
            return Array.isArray(list) ? list.filter((b) => b && typeof b.input === "string" && typeof b.action === "string") : [];
        } catch (e) {
            return [];
        }
    }
    function bindingsFor(action) {
        return editBindings.filter((b) => b.action === action);
    }
    function sameBinding(a, b) {
        return a && b && a.input === b.input && a.action === b.action;
    }
    function chipText(b) {
        let t = Chiaki.settings.kbmInputName(b.input);
        const extra = [];
        if (b.mode === "toggle")
            extra.push(qsTr("toggle"));
        else if (b.mode === "turbo")
            extra.push(qsTr("turbo"));
        if (b.value !== undefined && b.value < 0.999)
            extra.push(qsTr("%1 %").arg(Math.round(b.value * 100)));
        return extra.length ? t + " · " + extra.join(", ") : t;
    }
    readonly property var boundText: {
        // vehicle: the overrides plus every on-foot binding whose input has no override (what is active)
        let list = bindings;
        if (editingVehicle) {
            const overridden = vehicleBindings.map((b) => b.input);
            list = vehicleBindings.concat(bindings.filter((b) => overridden.indexOf(b.input) < 0));
        }
        const map = {};
        for (const b of list) {
            const name = Chiaki.settings.kbmInputName(b.input);
            map[b.action] = map[b.action] ? map[b.action] + ", " + name : name;
        }
        return map;
    }

    function reloadInput() {
        if (Chiaki.session && typeof Chiaki.session.reloadInputSettings === "function")
            Chiaki.session.reloadInputSettings();
    }
    function toJson(list) {
        return JSON.stringify(list.map((b) => {
            const o = { input: b.input, action: b.action, mode: b.mode || "hold" };
            if (b.value !== undefined && b.value < 0.999)
                o.value = b.value;
            return o;
        }));
    }
    function saveVehicleBindings(list) {
        // "[]" (not "") when empty: an empty string means "the preset's vehicle defaults"
        Chiaki.settings.kbmVehicleBindingsJson = toJson(list);
        reloadInput();
    }
    function resetVehicleBindings() {
        Chiaki.settings.kbmVehicleBindingsJson = "";
        reloadInput();
    }
    // Save the list the editor shows (on foot or vehicle)
    function saveEdited(list) {
        if (editingVehicle)
            saveVehicleBindings(list);
        else
            saveBindings(list);
    }
    function setVehicleToggle(input, replaceOthers) {
        Chiaki.settings.kbmVehicleToggleInput = input;
        if (replaceOthers && input.length > 0) {
            if (bindings.some((b) => b.input === input))
                saveBindings(bindings.filter((b) => b.input !== input));
            if (vehicleBindings.some((b) => b.input === input))
                saveVehicleBindings(vehicleBindings.filter((b) => b.input !== input));
        }
        reloadInput();
    }
    function openToggleCapture() {
        editingBinding = null;
        capture.restoreFocusItem = page.Window.window ? page.Window.window.activeFocusItem : null;
        const current = vehicleToggle.length > 0 ? [{ input: vehicleToggle, action: "VEHICLE_TOGGLE", mode: "hold" }] : [];
        capture.openFor("VEHICLE_TOGGLE", bindings.concat(vehicleBindings).concat(current));
    }
    function saveBindings(list) {
        Chiaki.settings.kbmPreset = "custom";
        Chiaki.settings.kbmBindingsJson = JSON.stringify(list.map((b) => {
            const o = { input: b.input, action: b.action, mode: b.mode || "hold" };
            if (b.value !== undefined && b.value < 0.999)
                o.value = b.value;
            return o;
        }));
        reloadInput();
    }
    function applyPreset(id) {
        if (id === "custom") {
            // Start the custom list from what is active now
            if (preset !== "custom")
                saveBindings(bindings);
            return;
        }
        Chiaki.settings.kbmPreset = id;
        Chiaki.settings.kbmBindingsJson = "";
        reloadInput();
    }
    function choosePreset(index) {
        const id = presetIds[index];
        if (id === preset)
            return;
        if (preset === "custom" && id !== "custom") {
            confirmPreset.ask(qsTr("Replace your custom bindings?"),
                              qsTr("Your own key bindings are replaced by the %1 preset.").arg(presetNames[index]),
                              [index]);
            return;
        }
        applyPreset(id);
    }
    function removeBinding(b) {
        saveEdited(editBindings.filter((x) => !sameBinding(x, b)));
    }
    function clearAction(action) {
        if (action === "VEHICLE_TOGGLE") {
            setVehicleToggle("", false);
            return;
        }
        saveEdited(editBindings.filter((x) => x.action !== action));
    }
    // The vehicle toggle key as a pseudo binding, so binding that key to a game action shows the
    // conflict (the toggle key is never sent to the game while vehicle controls exist).
    function toggleConflictEntry() {
        return vehicleToggle.length > 0 && (vehicleOn || editingVehicle)
            ? [{ input: vehicleToggle, action: "VEHICLE_TOGGLE", mode: "hold" }] : [];
    }
    function openCapture(action, binding) {
        editingBinding = binding || null;
        capture.restoreFocusItem = page.Window.window ? page.Window.window.activeFocusItem : null;
        capture.openFor(action, editBindings.concat(toggleConflictEntry()));
    }
    function onCaptured(b, replaceOthers) {
        if (b.action === "VEHICLE_TOGGLE") {
            setVehicleToggle(b.input, replaceOthers);
            return;
        }
        // "Replace" on the toggle key: the key becomes the game action and vehicle controls have no
        // toggle key until one is set again (saveEdited below reloads the session's input settings)
        if (replaceOthers && b.input === vehicleToggle)
            Chiaki.settings.kbmVehicleToggleInput = "";
        let list = editBindings.filter((x) => !sameBinding(x, b) && !sameBinding(x, editingBinding));
        if (replaceOthers)
            list = list.filter((x) => x.input !== b.input);
        list.push(b);
        editingBinding = null;
        saveEdited(list);
    }

    // ---- reusable pieces --------------------------------------------------------------------------
    component ValueSlider: RowLayout {
        id: vs
        property real from: 0
        property real to: 1
        property real stepSize: 0.05
        property real value: 0
        property string valueText: ""
        property string leftText: ""
        property string rightText: ""
        signal moved(real value)
        width: parent ? parent.width : implicitWidth
        spacing: Theme.space2
        Label {
            visible: vs.leftText.length > 0
            text: vs.leftText
            color: Theme.textSubtle
            font.pixelSize: Theme.fontCaption
        }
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
            visible: vs.rightText.length > 0
            text: vs.rightText
            color: Theme.textSubtle
            font.pixelSize: Theme.fontCaption
        }
        Label {
            Layout.preferredWidth: 64 * Theme.s
            horizontalAlignment: Text.AlignRight
            text: vs.valueText
            color: vs.enabled ? Theme.text : Theme.textDisabled
            font.pixelSize: Theme.fontBody
        }
    }
    component Toggle: C.CheckBox {
        anchors.right: parent ? parent.right : undefined
        text: checked ? qsTr("On") : qsTr("Off")
    }

    // One action of the binding list: name on the left, chips for the bound inputs and "+" on the right.
    component ActionRow: SettingRow {
        id: actionRow
        property string action: ""
        rowId: "bind_" + action
        title: page.actionName(action)
        help: page.actionHelp[action] || ""
        controlWidth: Math.min(560 * Theme.s, page.width * 0.5)
        onActiveFocusChanged: {
            if (activeFocus)
                page.focusAction = action;
            else if (page.focusAction === action)
                page.focusAction = "";
        }
        HoverHandler {
            onHoveredChanged: {
                if (hovered)
                    page.hoverAction = actionRow.action;
                else if (page.hoverAction === actionRow.action)
                    page.hoverAction = "";
            }
        }

        Flow {
            width: parent.width
            layoutDirection: Qt.RightToLeft
            spacing: Theme.space1

            AppButton {
                kind: "tertiary"
                text: page.bindingsFor(actionRow.action).length > 0 ? "+" : qsTr("+ Bind")
                implicitWidth: Math.max(Theme.controlHeight, implicitContentWidth + leftPadding + rightPadding)
                onClicked: page.openCapture(actionRow.action, null)
                ToolTip.visible: hovered
                ToolTip.delay: 400
                ToolTip.text: qsTr("Add a key, mouse button or wheel direction")
            }
            Repeater {
                model: page.bindingsFor(actionRow.action)
                delegate: Row {
                    id: chip
                    required property var modelData
                    spacing: 0
                    AppButton {
                        kind: "secondary"
                        text: page.chipText(chip.modelData)
                        onClicked: page.openCapture(actionRow.action, chip.modelData)
                        Keys.onPressed: (event) => {
                            if (event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace || event.key === Qt.Key_No) {
                                page.removeBinding(chip.modelData);
                                event.accepted = true;
                            }
                        }
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Change (Enter / Cross). Remove: Delete / Square.")
                    }
                    ToolButton {
                        focusPolicy: Qt.NoFocus
                        text: "×"
                        font.pixelSize: Theme.fontLabel
                        implicitWidth: 26 * Theme.s
                        implicitHeight: Theme.controlHeight
                        onClicked: page.removeBinding(chip.modelData)
                        ToolTip.visible: hovered
                        ToolTip.delay: 400
                        ToolTip.text: qsTr("Remove")
                    }
                }
            }
        }
    }

    // Key ids are matched per system (Chiaki.caps.kbmPlay); where they are not, keyboard play would
    // press the wrong keys, so it is switched off here with a note (the rows stay for search).
    SettingCard {
        visible: !Chiaki.caps.kbmPlay
        title: qsTr("Not available")
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontBody
            color: Theme.warning
            text: qsTr("Playing with keyboard and mouse is not supported on %1 yet. Typing text for the PS5 still works.").arg(Chiaki.caps.osName)
        }
    }

    // ---- play switch & preset -------------------------------------------------------------------
    SettingCard {
        title: qsTr("Keyboard & mouse")
        enabled: Chiaki.caps.kbmPlay

        SettingRow {
            rowId: "keyboardEnabled"
            title: qsTr("Play with keyboard and mouse")
            help: qsTr("Lets you play with keyboard and mouse as if they were a controller. Leave it off when you play with a controller.")
            applies: "live"
            value: Chiaki.settings.keyboardEnabled
            defaultValue: false
            defaultText: qsTr("Off")
            recommendedValue: false
            recommendedText: qsTr("Off")
            onResetRequested: { Chiaki.settings.keyboardEnabled = false; page.reloadInput(); }
            Toggle {
                checked: Chiaki.settings.keyboardEnabled
                onToggled: { Chiaki.settings.keyboardEnabled = checked; page.reloadInput(); }
            }
        }

        SettingRow {
            id: presetRow
            rowId: "kbmPreset"
            visible: page.keyboardOn
            title: qsTr("Key layout")
            help: qsTr("Gaming suits shooters and open-world games; Classic copies older Remote Play; Menu is for navigating.")
            note: [qsTr("WASD to move, mouse to aim, left / right click for R2 / L2."),
                   qsTr("The key map of earlier versions (arrows, letters for buttons, no mouse aim)."),
                   qsTr("Arrows, Enter and Backspace to move around the PS5 menus."),
                   qsTr("Your own bindings, edited below.")][page.presetIndex]
            applies: "live"
            value: page.preset
            defaultValue: "gaming"
            defaultText: qsTr("Gaming")
            recommendedValue: "gaming"
            recommendedText: qsTr("Gaming")
            onResetRequested: page.choosePreset(0)
            controlWidth: Math.min(480 * Theme.s, page.width * 0.5)
            SegmentedControl {
                id: presetControl
                width: parent.width
                model: page.presetNames
                currentIndex: page.presetIndex
                onActivated: (i) => page.choosePreset(i)
            }
        }
    }

    // ---- mouse aim ------------------------------------------------------------------------------
    SettingCard {
        title: qsTr("Mouse aim")
        // mouse aim needs pointer capture (not available on Wayland)
        visible: page.keyboardOn && Chiaki.caps.mouseAim

        SettingRow {
            rowId: "mouseAimEnabled"
            title: qsTr("Mouse moves the camera")
            help: page.aimPresetOk
                ? qsTr("Click in the stream to capture the mouse; it then drives the right stick. Left Ctrl + left Alt releases it.")
                : qsTr("Mouse aim works with the Gaming and Custom layouts.")
            applies: "live"
            value: Chiaki.settings.mouseAimEnabled
            defaultValue: true
            defaultText: qsTr("On")
            recommendedValue: true
            recommendedText: qsTr("On")
            onResetRequested: { Chiaki.settings.mouseAimEnabled = true; page.reloadInput(); }
            Toggle {
                checked: Chiaki.settings.mouseAimEnabled
                onToggled: { Chiaki.settings.mouseAimEnabled = checked; page.reloadInput(); }
            }
        }

        SettingRow {
            rowId: "mouseSensitivity"
            visible: Chiaki.settings.mouseAimEnabled
            enabled: page.aimOn
            title: qsTr("Sensitivity")
            help: qsTr("How far the camera turns per mouse movement.")
            applies: "live"
            value: Chiaki.settings.mouseSensitivity
            defaultValue: 1.0
            defaultText: "1.00"
            recommendedValue: 1.0
            recommendedText: "1.0"
            onResetRequested: { Chiaki.settings.mouseSensitivity = 1.0; page.reloadInput(); }
            stepEnabled: true
            onStepRequested: (dir) => {
                Chiaki.settings.mouseSensitivity = Math.round(Math.max(0.1, Math.min(10.0, Chiaki.settings.mouseSensitivity + dir * 0.05)) * 100) / 100;
                page.reloadInput();
            }
            ValueSlider {
                from: 0.1
                to: 10.0
                stepSize: 0.05
                value: Chiaki.settings.mouseSensitivity
                valueText: value.toFixed(2)
                onMoved: (v) => { Chiaki.settings.mouseSensitivity = Math.round(v * 100) / 100; page.reloadInput(); }
            }
        }

        SettingRow {
            rowId: "mouseInvertY"
            visible: Chiaki.settings.mouseAimEnabled
            enabled: page.aimOn
            title: qsTr("Invert vertical")
            help: qsTr("Moving the mouse up looks down.")
            applies: "live"
            value: Chiaki.settings.mouseInvertY
            defaultValue: false
            defaultText: qsTr("Off")
            recommendedValue: false
            recommendedText: qsTr("Off")
            onResetRequested: { Chiaki.settings.mouseInvertY = false; page.reloadInput(); }
            Toggle {
                checked: Chiaki.settings.mouseInvertY
                onToggled: { Chiaki.settings.mouseInvertY = checked; page.reloadInput(); }
            }
        }
    }

    // ---- text ---------------------------------------------------------------------------------------
    SettingCard {
        title: qsTr("Typing")

        SettingRow {
            rowId: "ps5KeyboardTyping"
            title: qsTr("Type into PS5 text fields")
            help: qsTr("Your keyboard types straight into PS5 text boxes.")
            applies: "next"
            value: Chiaki.settings.ps5KeyboardTyping
            defaultValue: false
            defaultText: qsTr("Off")
            recommendedValue: false
            recommendedText: qsTr("Off")
            onResetRequested: Chiaki.settings.ps5KeyboardTyping = false
            Toggle {
                checked: Chiaki.settings.ps5KeyboardTyping
                onToggled: Chiaki.settings.ps5KeyboardTyping = checked
            }
        }
    }

    // ---- cheat sheet ------------------------------------------------------------------------------
    SettingCard {
        title: qsTr("Always available")
        GridLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            Layout.bottomMargin: Theme.space2
            columns: 2
            columnSpacing: Theme.space6
            rowSpacing: Theme.space1
            Repeater {
                model: [
                    ["F1", qsTr("Stream menu")],
                    ["F2", qsTr("Statistics")],
                    ["F11", qsTr("Full screen")]
                ].concat(page.keyboardOn ? [[qsTr("Left Ctrl + left Alt"), qsTr("Release the mouse")]] : [])
                 .concat(page.vehicleOn && page.vehicleToggleName.length > 0
                         ? [[page.vehicleToggleName, qsTr("On foot / vehicle controls")]] : [])
                delegate: RowLayout {
                    id: tip
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    Rectangle {
                        radius: Theme.radiusS / 2
                        color: Theme.card
                        border.width: 1
                        border.color: Theme.cardBorder
                        Layout.preferredWidth: keyLabel.implicitWidth + 2 * Theme.space2
                        Layout.preferredHeight: keyLabel.implicitHeight + 6
                        Label {
                            id: keyLabel
                            anchors.centerIn: parent
                            text: tip.modelData[0]
                            font.pixelSize: Theme.fontCaption
                            font.bold: true
                            color: Theme.text
                        }
                    }
                    Label {
                        text: tip.modelData[1]
                        font.pixelSize: Theme.fontBody
                        color: Theme.textSubtle
                        Layout.fillWidth: true
                    }
                }
            }
        }
        Label {
            text: page.keyboardOn
                  ? qsTr("F1, F2, F11 and the release combo can't be bound. While the mouse is captured, Ctrl shortcuts go to the game.")
                  : qsTr("These keys work even with keyboard play off.")
            font.pixelSize: Theme.fontCaption
            color: Theme.textDisabled
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
        }
    }

    // ---- bindings -------------------------------------------------------------------------------
    SettingCard {
        title: qsTr("Key bindings")
        visible: page.keyboardOn

        // The whole editor (layer, diagram, about 33 action rows) is folded; the layout above
        // covers most players.
        ExpertSection {
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.space1

                SettingRow {
                    rowId: "kbmBindingLayer"
                    title: qsTr("Edit the keys for")
                    help: page.editingVehicle
                        ? qsTr("Vehicle keys replace the on-foot keys while vehicle controls are on; keys without a vehicle binding work as on foot.")
                        : qsTr("The normal keys. Switch to Vehicle to change what keys do while driving.")
                    controlWidth: Math.min(360 * Theme.s, page.width * 0.4)
                    SegmentedControl {
                        width: parent.width
                        model: [qsTr("On foot"), qsTr("Vehicle")]
                        currentIndex: page.editingVehicle ? 1 : 0
                        onActivated: (i) => page.editLayer = i === 1 ? "vehicle" : "foot"
                    }
                }

                SettingRow {
                    rowId: "kbmBindings"
                    title: page.editingVehicle ? qsTr("Vehicle keys")
                        : page.preset === "custom" ? qsTr("Custom bindings") : qsTr("%1 layout").arg(page.presetNames[page.presetIndex])
                    help: page.editingVehicle
                        ? qsTr("Click a button on the controller or an action below, then press the key for it while driving. The diagram shows what is active in a vehicle.")
                        : qsTr("Click a button on the controller or an action below, then press the key, mouse button or wheel direction for it. Editing switches the layout to Custom.")
                    AppButton {
                        anchors.right: parent.right
                        kind: "secondary"
                        text: page.editingVehicle ? qsTr("Restore default vehicle keys…") : qsTr("Reset to preset…")
                        enabled: page.editingVehicle ? Chiaki.settings.kbmVehicleBindingsJson.length > 0 : page.preset === "custom"
                        onClicked: {
                            if (page.editingVehicle)
                                confirmPreset.ask(qsTr("Restore the vehicle keys?"),
                                                  qsTr("Your vehicle keys are replaced by the defaults of the current layout."),
                                                  [-1]);
                            else
                                confirmPreset.ask(qsTr("Reset key bindings?"),
                                                  qsTr("Your custom bindings are replaced. Choose the layout to start from."),
                                                  [0, 1, 2]);
                        }
                    }
                }

                DualSenseDiagram {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: Math.min(parent ? parent.width : 520, 560 * Theme.s)
                    Layout.preferredHeight: Layout.preferredWidth * 216 / 320
                    highlightedAction: page.hoverAction || page.focusAction
                    boundText: page.boundText
                    actionLabel: (a) => page.actionName(a)
                    onActionClicked: (action) => {
                        page.focusRow("bind_" + action);
                        page.openCapture(action, null);
                    }
                }

                Repeater {
                    model: page.groups
                    delegate: ColumnLayout {
                        id: group
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: Theme.space1
                        Label {
                            text: group.modelData.title
                            font.pixelSize: Theme.fontLabel
                            font.bold: true
                            color: Theme.text
                            Layout.leftMargin: Theme.space3
                            Layout.topMargin: Theme.space3
                        }
                        Repeater {
                            model: group.modelData.actions
                            delegate: ActionRow {
                                required property var modelData
                                action: modelData
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- advanced ---------------------------------------------------------------------------------
    // Always shown: Mouse as touchpad works without keyboard play, so with keyboard play off the fold
    // holds only the Touchpad card (the aim and vehicle cards hide themselves).
    ExpertSection {
        SettingCard {
            title: qsTr("Mouse aim details")
            visible: page.keyboardOn

            SettingRow {
                rowId: "mouseYRatio"
                enabled: page.aimOn
                title: qsTr("Vertical speed")
                help: qsTr("Makes up/down slower or faster than left/right.")
                applies: "live"
                value: Chiaki.settings.mouseYRatio
                defaultValue: 1.0
                defaultText: "1.00×"
                recommendedValue: 1.0
                recommendedText: "1.0"
                onResetRequested: { Chiaki.settings.mouseYRatio = 1.0; page.reloadInput(); }
                ValueSlider {
                    from: 0.25
                    to: 4.0
                    stepSize: 0.05
                    value: Chiaki.settings.mouseYRatio
                    valueText: qsTr("%1×").arg(value.toFixed(2))
                    onMoved: (v) => { Chiaki.settings.mouseYRatio = Math.round(v * 100) / 100; page.reloadInput(); }
                }
            }

            SettingRow {
                rowId: "mouseSmoothing"
                enabled: page.aimOn
                title: qsTr("Mouse smoothing")
                help: qsTr("Evens out small mouse jitter; higher feels smoother but slightly delayed.")
                applies: "live"
                value: Chiaki.settings.mouseSmoothing
                defaultValue: 8.0
                defaultText: qsTr("%1 ms").arg(8)
                recommendedValue: 8.0
                recommendedText: qsTr("%1 ms").arg(8)
                onResetRequested: { Chiaki.settings.mouseSmoothing = 8.0; page.reloadInput(); }
                ValueSlider {
                    from: 0
                    to: 20
                    stepSize: 1
                    value: Chiaki.settings.mouseSmoothing
                    valueText: value < 0.5 ? qsTr("Off") : qsTr("%1 ms").arg(Math.round(value))
                    onMoved: (v) => { Chiaki.settings.mouseSmoothing = Math.round(v); page.reloadInput(); }
                }
            }

            SettingRow {
                rowId: "mouseTestArea"
                enabled: page.aimOn
                title: qsTr("Test area")
                help: qsTr("Move the mouse over the box. The dot shows where the right stick would be with the settings above.")
                controlWidth: Math.min(480 * Theme.s, page.width * 0.5)

                Item {
                    id: testArea
                    width: parent.width
                    height: 150 * Theme.s

                    // Same shaping as KbmInput::ShapeAim: full deflection at 2400 counts/s × sensitivity,
                    // flick boost, radial curve, then anti-deadzone. Window pixels stand in for mouse counts.
                    property real stickX: 0
                    property real stickY: 0
                    property real accX: 0
                    property real accY: 0
                    property real lastX: NaN
                    property real lastY: NaN
                    property double lastTick: 0
                    property double lastMotion: 0

                    function shape(rateX, rateY) {
                        const s = Chiaki.settings.mouseSensitivity;
                        const vx = rateX / 2400 * s;
                        const vy = rateY / 2400 * s * Chiaki.settings.mouseYRatio * (Chiaki.settings.mouseInvertY ? -1 : 1);
                        const mag = Math.hypot(vx, vy);
                        if (mag < 1e-9) {
                            stickX = 0;
                            stickY = 0;
                            return;
                        }
                        let m = mag;
                        const boost = Math.max(0, Math.min(2, Chiaki.settings.mouseBoost));
                        if (boost > 0 && m > 0.5)
                            m *= 1 + boost * (m - 0.5) * 2;
                        m = Math.min(m, 1);
                        const adz = Math.max(0, Math.min(0.5, Chiaki.settings.mouseAntiDeadzone));
                        const out = adz + (1 - adz) * Math.pow(m, Chiaki.settings.mouseCurve);
                        stickX = vx / mag * out;
                        stickY = vy / mag * out;
                    }

                    Rectangle {
                        id: zone
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.right: stick.left
                        anchors.rightMargin: Theme.space3
                        radius: Theme.radiusS
                        color: zoneMouse.containsMouse ? Theme.accentSoft : Theme.card
                        border.width: 1
                        border.color: zoneMouse.containsMouse ? Theme.accent : Theme.cardBorder
                        Label {
                            anchors.centerIn: parent
                            width: parent.width - 2 * Theme.space2
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: zoneMouse.containsMouse ? qsTr("Move the mouse…") : qsTr("Point here")
                            color: Theme.textSubtle
                            font.pixelSize: Theme.fontCaption
                        }
                        MouseArea {
                            id: zoneMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.CrossCursor
                            onPositionChanged: (mouse) => {
                                const dpr = Screen.devicePixelRatio || 1;
                                if (!isNaN(testArea.lastX)) {
                                    testArea.accX += (mouse.x - testArea.lastX) * dpr;
                                    testArea.accY += (mouse.y - testArea.lastY) * dpr;
                                    testArea.lastMotion = Date.now();
                                }
                                testArea.lastX = mouse.x;
                                testArea.lastY = mouse.y;
                            }
                            onExited: {
                                testArea.lastX = NaN;
                                testArea.lastY = NaN;
                            }
                        }
                    }

                    Timer {
                        interval: 16
                        repeat: true
                        running: zoneMouse.containsMouse || testArea.stickX !== 0 || testArea.stickY !== 0
                        onTriggered: {
                            const now = Date.now();
                            const span = Math.max(1, testArea.lastTick > 0 ? now - testArea.lastTick : interval);
                            testArea.lastTick = now;
                            if (testArea.accX !== 0 || testArea.accY !== 0) {
                                testArea.shape(testArea.accX * 1000 / span, testArea.accY * 1000 / span);
                                testArea.accX = 0;
                                testArea.accY = 0;
                            } else if (now - testArea.lastMotion > 40) {
                                testArea.shape(0, 0);
                            }
                        }
                        onRunningChanged: if (!running) testArea.lastTick = 0
                    }

                    Rectangle {
                        id: stick
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.height
                        height: width
                        radius: width / 2
                        color: "transparent"
                        border.width: 2
                        border.color: Theme.cardBorder
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width * Math.max(0, Math.min(0.5, Chiaki.settings.mouseAntiDeadzone)) * 2
                            height: width
                            radius: width / 2
                            color: "transparent"
                            border.width: 1
                            border.color: Qt.rgba(1, 1, 1, 0.15)
                        }
                        Rectangle {
                            width: 14 * Theme.s
                            height: width
                            radius: width / 2
                            color: Theme.accent
                            x: (stick.width - width) / 2 + testArea.stickX * (stick.width - width) / 2
                            y: (stick.height - height) / 2 + testArea.stickY * (stick.height - height) / 2
                        }
                    }
                }
            }

            SettingRow {
                rowId: "mouseCurve"
                enabled: page.aimOn
                title: qsTr("Response curve")
                help: qsTr("Linear: the stick follows the mouse speed directly. Accelerated: slow movements stay fine, fast flicks turn much further.")
                applies: "live"
                value: Chiaki.settings.mouseCurve
                defaultValue: 1.0
                defaultText: qsTr("Linear")
                onResetRequested: { Chiaki.settings.mouseCurve = 1.0; page.reloadInput(); }
                ValueSlider {
                    from: 0.5
                    to: 2.0
                    stepSize: 0.05
                    value: Chiaki.settings.mouseCurve
                    leftText: qsTr("Linear")
                    rightText: qsTr("Accelerated")
                    valueText: Math.abs(value - 1.0) < 0.001 ? qsTr("Linear") : value.toFixed(2)
                    onMoved: (v) => { Chiaki.settings.mouseCurve = Math.round(v * 100) / 100; page.reloadInput(); }
                }
            }

            SettingRow {
                rowId: "mouseBoost"
                enabled: page.aimOn
                title: qsTr("Flick boost")
                help: qsTr("Above half speed the stick is pushed further, so fast flicks reach a full turn sooner. Slow, precise movements are not changed. At 1.0 the full turn comes at 70 % of the speed it needs without boost.")
                applies: "live"
                value: Chiaki.settings.mouseBoost
                defaultValue: 0.0
                defaultText: qsTr("Off")
                onResetRequested: { Chiaki.settings.mouseBoost = 0.0; page.reloadInput(); }
                ValueSlider {
                    from: 0.0
                    to: 2.0
                    stepSize: 0.05
                    value: Chiaki.settings.mouseBoost
                    valueText: value < 0.001 ? qsTr("Off") : value.toFixed(2)
                    onMoved: (v) => { Chiaki.settings.mouseBoost = Math.round(v * 100) / 100; page.reloadInput(); }
                }
            }

            SettingRow {
                rowId: "mouseAntiDeadzone"
                enabled: page.aimOn
                title: qsTr("Anti-deadzone")
                help: qsTr("Helps small movements get past the game's own deadzone. Raise it if slow mouse moves do not turn the camera at all; lower it if the camera drifts or jumps.")
                applies: "live"
                value: Chiaki.settings.mouseAntiDeadzone
                defaultValue: 0.15
                defaultText: "15 %"
                onResetRequested: { Chiaki.settings.mouseAntiDeadzone = 0.15; page.reloadInput(); }
                ValueSlider {
                    from: 0.0
                    to: 0.5
                    stepSize: 0.01
                    value: Chiaki.settings.mouseAntiDeadzone
                    valueText: qsTr("%1 %").arg(Math.round(value * 100))
                    onMoved: (v) => { Chiaki.settings.mouseAntiDeadzone = Math.round(v * 100) / 100; page.reloadInput(); }
                }
            }

            SettingRow {
                rowId: "mouseAutoCapture"
                enabled: page.aimOn
                title: qsTr("Capture mouse on click")
                help: qsTr("A click in the picture captures the mouse once you have used a bound key (or when no controller is connected). That first click is not sent to the game.")
                applies: "live"
                value: Chiaki.settings.mouseAutoCapture
                defaultValue: true
                defaultText: qsTr("On")
                onResetRequested: { Chiaki.settings.mouseAutoCapture = true; page.reloadInput(); }
                Toggle {
                    checked: Chiaki.settings.mouseAutoCapture
                    onToggled: { Chiaki.settings.mouseAutoCapture = checked; page.reloadInput(); }
                }
            }

            SettingRow {
                rowId: "kbmWalkScale"
                enabled: page.keyboardOn
                title: qsTr("Walk speed")
                help: qsTr("How far the left stick is pushed while the Walk key is held.")
                applies: "live"
                value: Chiaki.settings.kbmWalkScale
                defaultValue: 0.5
                defaultText: "50 %"
                onResetRequested: { Chiaki.settings.kbmWalkScale = 0.5; page.reloadInput(); }
                ValueSlider {
                    from: 0.1
                    to: 1.0
                    stepSize: 0.05
                    value: Chiaki.settings.kbmWalkScale
                    valueText: qsTr("%1 %").arg(Math.round(value * 100))
                    onMoved: (v) => { Chiaki.settings.kbmWalkScale = Math.round(v * 100) / 100; page.reloadInput(); }
                }
            }
        }

        SettingCard {
            title: qsTr("Vehicle controls")
            visible: page.keyboardOn

            SettingRow {
                rowId: "kbmVehicleToggle"
                title: qsTr("Toggle vehicle controls")
                help: page.vehicleBindings.length > 0
                    ? qsTr("This key switches to the driving layout (W / S accelerate and brake, A / D steer, Space handbrake); each stream starts on foot.")
                    : qsTr("This layout has no vehicle keys. Add some under Key bindings (Vehicle) to use them.")
                applies: "live"
                value: page.vehicleToggle
                defaultValue: "key:58"
                defaultText: Chiaki.settings.kbmInputName("key:58")
                recommendedValue: "key:58"
                recommendedText: Chiaki.settings.kbmInputName("key:58")
                onResetRequested: page.setVehicleToggle("key:58", false)
                controlWidth: Math.min(480 * Theme.s, page.width * 0.5)
                Row {
                    anchors.right: parent.right
                    spacing: 0
                    AppButton {
                        kind: "secondary"
                        text: page.vehicleToggleName.length > 0 ? page.vehicleToggleName : qsTr("Not set")
                        enabled: page.vehicleOn
                        onClicked: page.openToggleCapture()
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Change the key or mouse button that switches on foot / vehicle")
                    }
                    ToolButton {
                        focusPolicy: Qt.NoFocus
                        visible: page.vehicleToggle.length > 0
                        enabled: page.vehicleOn
                        text: "×"
                        font.pixelSize: Theme.fontLabel
                        implicitWidth: 26 * Theme.s
                        implicitHeight: Theme.controlHeight
                        onClicked: page.setVehicleToggle("", false)
                        ToolTip.visible: hovered
                        ToolTip.delay: 400
                        ToolTip.text: qsTr("No toggle key")
                    }
                }
            }

            SettingRow {
                rowId: "kbmVehicleAutoSwitch"
                enabled: page.vehicleOn
                title: qsTr("Switch automatically when entering / exiting a vehicle")
                help: page.vehicleToggleName.length > 0
                    ? qsTr("The key bound to Triangle (getting in and out in most games) also switches. This can get out of sync, for example after Triangle in a menu or a failed exit; press %1 to put it right.").arg(page.vehicleToggleName)
                    : qsTr("The key bound to Triangle (getting in and out in most games) also switches. This can get out of sync, for example after Triangle in a menu or a failed exit.")
                applies: "live"
                value: Chiaki.settings.kbmVehicleAutoSwitch
                defaultValue: false
                defaultText: qsTr("Off")
                onResetRequested: { Chiaki.settings.kbmVehicleAutoSwitch = false; page.reloadInput(); }
                Toggle {
                    checked: Chiaki.settings.kbmVehicleAutoSwitch
                    onToggled: { Chiaki.settings.kbmVehicleAutoSwitch = checked; page.reloadInput(); }
                }
            }
        }

        SettingCard {
            title: qsTr("Touchpad")

            SettingRow {
                rowId: "mouseTouchEnabled"
                title: qsTr("Mouse as touchpad")
                help: qsTr("When the mouse is not captured, clicking and dragging in the picture touches the DualSense touchpad. Works even with keyboard play off.")
                applies: "live"
                value: Chiaki.settings.mouseTouchEnabled
                defaultValue: false
                defaultText: qsTr("Off")
                onResetRequested: { Chiaki.settings.mouseTouchEnabled = false; page.reloadInput(); }
                Toggle {
                    checked: Chiaki.settings.mouseTouchEnabled
                    onToggled: { Chiaki.settings.mouseTouchEnabled = checked; page.reloadInput(); }
                }
            }
        }
    }

    // ---- dialogs (parented to the overlay; not laid out in the page) ----------------------------
    KeyCaptureDialog {
        id: capture
        property Item restoreFocusItem: null
        actionLabel: (a) => page.actionName(a)
        onAccepted: (binding, replaceOthers) => page.onCaptured(binding, replaceOthers)
        onClearRequested: (action) => page.clearAction(action)
        onClosed: {
            page.editingBinding = null;
            if (restoreFocusItem && restoreFocusItem.visible)
                restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
            else
                page.focusRow("bind_" + capture.action);
            restoreFocusItem = null;
        }
    }

    Popup {
        id: confirmPreset
        property string heading: ""
        property string message: ""
        property var choices: []
        property Item restoreFocusItem: null

        function ask(h, m, presetIndices) {
            heading = h;
            message = m;
            choices = presetIndices;
            restoreFocusItem = page.Window.window ? page.Window.window.activeFocusItem : null;
            open();
        }

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(520 * Theme.s, (parent ? parent.width : 800) - 48)
        modal: true
        dim: true
        focus: true
        padding: Theme.space6
        closePolicy: Popup.CloseOnPressOutside
        onOpened: Qt.callLater(() => {
            const first = confirmButtons.itemAt(0);
            if (first)
                first.forceActiveFocus(Qt.TabFocusReason);
        })
        onClosed: {
            // A cancelled preset change: put the segmented control back on the active preset
            presetControl.currentIndex = Qt.binding(() => page.presetIndex);
            if (restoreFocusItem && restoreFocusItem.visible)
                restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
            restoreFocusItem = null;
        }

        background: Rectangle {
            radius: Theme.radiusL
            color: Theme.bgTop
            border.width: 1
            border.color: Theme.cardBorder
        }

        contentItem: ColumnLayout {
            spacing: Theme.space4
            Keys.onPressed: (event) => {
                if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back) {
                    confirmPreset.close();
                    event.accepted = true;
                }
            }
            Label {
                text: confirmPreset.heading
                font.pixelSize: Theme.fontTitle
                font.bold: true
                color: Theme.text
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            Label {
                text: confirmPreset.message
                font.pixelSize: Theme.fontBody
                color: Theme.textSubtle
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            Flow {
                Layout.fillWidth: true
                spacing: Theme.space2
                Repeater {
                    id: confirmButtons
                    model: confirmPreset.choices
                    delegate: AppButton {
                        required property var modelData
                        kind: "primary"
                        text: modelData < 0 ? qsTr("Restore")
                            : confirmPreset.choices.length > 1 ? page.presetNames[modelData] : qsTr("Replace")
                        onClicked: {
                            confirmPreset.close();
                            if (modelData < 0) {
                                page.resetVehicleBindings();
                                return;
                            }
                            page.applyPreset(page.presetIds[modelData]);
                        }
                    }
                }
                AppButton {
                    kind: "tertiary"
                    glyph: "back"
                    text: qsTr("Cancel")
                    lastInFocusChain: true
                    onClicked: confirmPreset.close()
                }
            }
        }
    }
}
