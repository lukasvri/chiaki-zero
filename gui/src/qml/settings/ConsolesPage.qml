import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "../ui"
import "../controls" as C

// Settings > Consoles: add a console, automatic search, the linked consoles (wake, login passcode,
// connect at startup, delete) and hidden consoles.
SettingsPage {
    id: page
    property Item shell: null

    readonly property bool streamer: Chiaki.settings.streamerMode
    readonly property var registered: Chiaki.settings.registeredHosts || []
    readonly property var hidden: Chiaki.hiddenHosts || []

    // The best Chiaki.hosts entry for a linked console (by MAC): the LAN / PSN entry 'mac:<MAC>' first,
    // else a saved address linked to it. null when the console is not reachable right now.
    function entryFor(mac) {
        const hosts = Chiaki.hosts;
        let manual = null;
        let hiddenMatch = null;
        for (let i = 0; i < hosts.length; ++i) {
            const h = hosts[i];
            if (h.id === "mac:" + mac) {
                if (h.display)
                    return h;
                hiddenMatch = hiddenMatch || h;
            } else if (h.manual && h.registered && h.mac === mac && !manual) {
                manual = h;
            }
        }
        return hiddenMatch || manual;
    }
    function manualEntriesFor(mac) {
        const out = [];
        const hosts = Chiaki.hosts;
        for (let i = 0; i < hosts.length; ++i) {
            if (hosts[i].manual && hosts[i].mac === mac && hosts[i].id.startsWith("manual:"))
                out.push(hosts[i]);
        }
        return out;
    }
    function formatMac(mac) {
        if (!mac || mac.length !== 12)
            return mac || "";
        return mac.match(/.{2}/g).join(":").toUpperCase();
    }
    function deleteConsole(index, mac, name) {
        let ok = Chiaki.deleteHostId("mac:" + mac);
        if (!ok) {
            // Not reachable right now (no 'mac:' entry): remove saved addresses and the registration.
            for (const e of manualEntriesFor(mac))
                Chiaki.deleteHostId(e.id);
            Chiaki.settings.deleteRegisteredHost(index);
            ok = true;
        }
        if (Chiaki.settings.autoConnectMac === mac)
            Chiaki.settings.autoConnectMac = "";
        root.notify("info", qsTr("Console removed"), qsTr("%1 is no longer linked to %2.").arg(name).arg(Chiaki.caps.deviceNoun), "");
        Qt.callLater(() => addButton.forceActiveFocus(Qt.TabFocusReason));
    }

    function focusFirst() {
        addButton.forceActiveFocus(Qt.TabFocusReason);
        page.contentY = 0;
        return true;
    }

    // Row of buttons: Left/Right move between them (Left on the first one goes back to the sidebar).
    component ButtonRow: RowLayout {
        id: br
        spacing: Theme.space3
        function focusables() {
            const out = [];
            for (let i = 0; i < br.children.length; ++i) {
                const c = br.children[i];
                if (c.visible && c.enabled && c.activeFocusOnTab)
                    out.push(c);
            }
            return out;
        }
        Keys.onPressed: (event) => {
            if (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)
                return;
            const items = focusables();
            let i = -1;
            for (let k = 0; k < items.length; ++k) {
                if (items[k].activeFocus)
                    i = k;
            }
            if (i < 0)
                return;
            const j = i + (event.key === Qt.Key_Right ? 1 : -1);
            if (j < 0 || j >= items.length)
                return;
            items[j].forceActiveFocus(Qt.TabFocusReason);
            event.accepted = true;
        }
    }

    // ---------------- add ----------------
    ButtonRow {
        Layout.fillWidth: true
        AppButton {
            id: addButton
            kind: "primary"
            glyph: "confirm"
            text: qsTr("Add console")
            onClicked: root.showAddConsole({ startStep: "pick" })
        }
        AppButton {
            kind: "tertiary"
            text: qsTr("Link device with code (advanced)")
            onClicked: root.showAddConsole({ startStep: "register", presetAddress: "255.255.255.255" })
        }
        Item { Layout.fillWidth: true }
    }

    SettingCard {
        title: qsTr("Finding consoles")

        SettingRow {
            rowId: "discoveryEnabled"
            title: qsTr("Search the local network automatically")
            help: qsTr("Finds consoles at home automatically; needed for Home to be detected.")
            applies: "live"
            value: Chiaki.discoveryEnabled
            defaultValue: true
            defaultText: qsTr("On")
            recommendedValue: true
            recommendedText: qsTr("On")
            onResetRequested: Chiaki.discoveryEnabled = true
            C.CheckBox {
                anchors.right: parent ? parent.right : undefined
                text: checked ? qsTr("On") : qsTr("Off")
                checked: Chiaki.discoveryEnabled
                onToggled: Chiaki.discoveryEnabled = checked
            }
        }
    }

    // ---------------- linked consoles ----------------
    SettingCard {
        title: qsTr("Linked consoles")

        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            visible: page.registered.length === 0
            text: qsTr("No console is linked to %1 yet. Choose Add console to find one.").arg(Chiaki.caps.deviceNoun)
            font.pixelSize: Theme.fontBody
            color: Theme.textSubtle
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: page.registered
            delegate: Rectangle {
                id: consoleCard
                required property var modelData
                required property int index

                readonly property string mac: modelData.mac
                readonly property var entry: (Chiaki.hosts, page.entryFor(mac))
                readonly property string consoleState: entry ? (entry.psnOnly ? "psn" : entry.state) : "unknown"
                readonly property bool autoConnect: Chiaki.settings.autoConnectMac === mac
                readonly property bool focusInside: {
                    const w = consoleCard.Window.window;
                    let it = w ? w.activeFocusItem : null;
                    while (it) {
                        if (it === consoleCard)
                            return true;
                        it = it.parent;
                    }
                    return false;
                }

                Layout.fillWidth: true
                implicitHeight: cardCol.implicitHeight + 2 * Theme.space4
                radius: Theme.radiusS
                color: focusInside ? Theme.accentSoft : (cardHover.hovered ? Qt.rgba(1, 1, 1, 0.03) : "transparent")
                border.width: focusInside ? 1 : 0
                border.color: Theme.accent
                Behavior on color { ColorAnimation { duration: Theme.animFast } }
                HoverHandler { id: cardHover }

                ColumnLayout {
                    id: cardCol
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                        margins: Theme.space4
                        leftMargin: Theme.space3
                        rightMargin: Theme.space3
                    }
                    spacing: Theme.space3

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space4

                        Image {
                            Layout.preferredWidth: 64 * Theme.s
                            Layout.preferredHeight: 26 * Theme.s
                            fillMode: Image.PreserveAspectFit
                            sourceSize.width: width * 2
                            source: consoleCard.modelData.ps5 ? "qrc:/icons/console-ps5.svg" : "qrc:/icons/console-ps4.svg"
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                spacing: Theme.space2
                                Label {
                                    text: consoleCard.modelData.name
                                    font.pixelSize: Theme.fontLabel
                                    font.bold: true
                                    color: Theme.text
                                    elide: Text.ElideRight
                                    Layout.maximumWidth: 360 * Theme.s

                                    HoverHandler { id: nameHover }
                                    ToolTip.visible: nameHover.hovered
                                    ToolTip.delay: 500
                                    ToolTip.text: page.streamer ? qsTr("MAC address hidden (streamer mode)")
                                                                : qsTr("MAC address: %1").arg(page.formatMac(consoleCard.mac))
                                }
                                Rectangle {
                                    implicitWidth: 8
                                    implicitHeight: 8
                                    radius: 4
                                    color: Theme.statusColor(consoleCard.consoleState)
                                }
                                Label {
                                    text: Theme.statusText(consoleCard.consoleState === "psn" ? "unknown" : consoleCard.consoleState, true,
                                                           consoleCard.consoleState === "psn")
                                    font.pixelSize: Theme.fontSmall
                                    color: Theme.statusColor(consoleCard.consoleState)
                                }
                                Rectangle {
                                    visible: consoleCard.autoConnect
                                    implicitWidth: acLabel.implicitWidth + 2 * Theme.space2
                                    implicitHeight: acLabel.implicitHeight + Theme.space1
                                    radius: height / 2
                                    color: Theme.accentSoft
                                    Label {
                                        id: acLabel
                                        anchors.centerIn: parent
                                        text: qsTr("Connects at startup")
                                        font.pixelSize: Theme.fontCaption
                                        font.bold: true
                                        color: Theme.accent
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: {
                                    const parts = [consoleCard.modelData.ps5 ? qsTr("PS5") : qsTr("PS4")];
                                    const e = consoleCard.entry;
                                    if (e && e.address)
                                        parts.push(page.streamer ? qsTr("address hidden") : e.address);
                                    if (e && e.app)
                                        parts.push(qsTr("playing %1").arg(e.app));
                                    if (e && e.consolePinSet)
                                        parts.push(qsTr("login passcode saved"));
                                    return parts.join("  ·  ");
                                }
                                font.pixelSize: Theme.fontBody
                                color: Theme.textSubtle
                                elide: Text.ElideRight
                            }
                        }
                    }

                    ButtonRow {
                        Layout.fillWidth: true
                        AppButton {
                            kind: "secondary"
                            glyph: ""
                            text: qsTr("Wake")
                            enabled: !!consoleCard.entry && !!consoleCard.entry.canWake
                            onClicked: {
                                if (consoleCard.entry)
                                    Chiaki.wakeUpHostId(consoleCard.entry.id);
                            }
                            ToolTip.visible: hovered && !enabled
                            ToolTip.text: qsTr("Waking works when the console is in rest mode on this network, or has a saved address.")
                        }
                        AppButton {
                            kind: "secondary"
                            text: consoleCard.entry && consoleCard.entry.consolePinSet ? qsTr("Change login passcode")
                                                                                       : qsTr("Login passcode")
                            onClicked: {
                                // The backend resolves 'mac:<MAC>' also for a linked console that is offline (D3).
                                const id = consoleCard.entry ? consoleCard.entry.id : "mac:" + consoleCard.mac;
                                root.showConsolePin(id, consoleCard.modelData.name);
                            }
                        }
                        C.CheckBox {
                            text: qsTr("Connect at startup")
                            checked: consoleCard.autoConnect
                            onToggled: Chiaki.settings.autoConnectMac = checked ? consoleCard.mac : ""
                            ToolTip.visible: hovered
                            ToolTip.delay: 500
                            ToolTip.text: qsTr("Start streaming from this console as soon as the app opens. Only one console can do this.")
                        }
                        Item { Layout.fillWidth: true }
                        AppButton {
                            kind: "danger"
                            text: qsTr("Delete")
                            onClicked: {
                                const index = consoleCard.index;
                                const mac = consoleCard.mac;
                                const name = consoleCard.modelData.name;
                                // destructive: danger styling, Cancel focused (same as the home screen card menu)
                                root.showConfirmDialog(qsTr("Delete %1?").arg(name),
                                                       qsTr("The console is unlinked from %1. To use it again you need to link it again (with PlayStation Network or a code).").arg(Chiaki.caps.deviceNoun),
                                                       () => page.deleteConsole(index, mac, name), null,
                                                       { acceptText: qsTr("Delete"), rejectText: qsTr("Cancel"), danger: true });
                            }
                        }
                    }
                }
            }
        }
    }

    // ---------------- hidden consoles ----------------
    SettingCard {
        visible: page.hidden.length > 0
        title: qsTr("Hidden consoles")

        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            text: qsTr("Consoles found on the network that you chose not to show on the home screen.")
            font.pixelSize: Theme.fontBody
            color: Theme.textSubtle
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: page.hidden
            delegate: RowLayout {
                id: hiddenRow
                required property var modelData
                required property int index
                Layout.fillWidth: true
                Layout.leftMargin: Theme.space3
                Layout.rightMargin: Theme.space3
                spacing: Theme.space4
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: hiddenRow.modelData.name || qsTr("Unnamed console")
                        font.pixelSize: Theme.fontLabel
                        color: Theme.text
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: page.streamer ? qsTr("MAC address hidden") : page.formatMac(hiddenRow.modelData.mac)
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textSubtle
                    }
                }
                AppButton {
                    kind: "secondary"
                    text: qsTr("Unhide")
                    onClicked: {
                        Chiaki.unhideHost(hiddenRow.modelData.mac);
                        Qt.callLater(() => page.focusFirst());
                    }
                }
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
