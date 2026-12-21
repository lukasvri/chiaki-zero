import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "ui"
import "controls" as C

// Add a console: Find console -> Link -> Done.
//
//   root.showAddConsole({ startStep: "pick" | "register", presetHostId, presetAddress, presetDuid, presetPs5 })
//
// PICK lists consoles found on the network, unlinked PS5s on the PlayStation account and an address
// field (probe). LINK links through PlayStation Network (no code, the stream starts by itself and the
// connect screen takes over, decision A11) or with the 8-digit code shown on the console. DONE offers
// Play now.
//
// Keyboard / controller: Up/Down move between items, Return/Cross chooses, Esc/Circle goes back one
// step (or cancels a running link). In the code boxes digits can be typed or pasted (Ctrl+V, Cmd+V on macOS), Up/Down
// change the digit, Left/Right move, Backspace goes back, Return/Cross links when all digits are set.
DialogView {
    id: wizard

    // ---- public API (root.showAddConsole) ----
    property string presetHostId: ""
    property string presetAddress: ""
    property string presetDuid: ""
    property bool presetPs5: true
    property string startStep: "pick"       // "pick" | "register"
    property string initialFocus: ""        // "ip": start in the address field (manual address entry)

    title: qsTr("Add console")
    buttonVisible: false

    // ---- state ----
    property string step: "pick"            // pick | link | done
    // The console being linked: { hostId, address, name, ps5, ps5Known, duid, mac }
    property var target: null
    property string linkMode: "pin"         // "psn" | "pin"
    property bool playAfter: true
    property int ps4Target: 1000            // PS4 firmware choice (ChiakiTarget), only for PS4
    property bool linking: false            // a PIN registration started here is running
    property bool psnLinking: false         // autoRegisterDuid started here
    property string errorReason: ""
    property string errorText: ""
    property string infoText: ""
    property var logLines: []
    property string linkedHostId: ""
    property string linkedName: ""
    property bool linkedPs5: true
    property bool linkedPlayAfter: false
    property bool started: false

    // probe (address field)
    property string probeAddress: ""
    property bool probing: false
    property var probeResult: null          // { address, found, ps5, name, state, mac, registered }
    property bool ipTouched: false

    // card lists (only replaced when the content changes, so focus survives discovery updates)
    property var discoveredList: []
    property var psnList: []
    property string restoreKey: ""

    readonly property bool signedIn: Chiaki.psnSignedIn
    readonly property bool hasAccountId: (Chiaki.settings.psnAccountId || "").length > 0
    readonly property bool streamer: Chiaki.settings.streamerMode
    readonly property var progress: Chiaki.connectProgress || ({})
    readonly property bool broadcastTarget: !!target && target.address === "255.255.255.255"

    // ------------------------------------------------------------------ helpers
    function consoleLabel(ps5) {
        return ps5 ? qsTr("PS5") : qsTr("PS4");
    }
    function maskedAddress(address) {
        if (!address)
            return "";
        if (address === "255.255.255.255")
            return qsTr("any console on this network");
        return streamer ? qsTr("address hidden") : address;
    }
    // For a console that has no name yet
    function nameForAddress(address) {
        return streamer ? qsTr("Console (address hidden)") : address;
    }
    function findHost(id) {
        if (!id)
            return null;
        const hosts = Chiaki.hosts;
        let fallback = null;
        for (let i = 0; i < hosts.length; ++i) {
            if (hosts[i].id === id) {
                if (hosts[i].display)
                    return hosts[i];
                if (!fallback)
                    fallback = hosts[i];
            }
        }
        return fallback;
    }
    function findHostByAddress(address) {
        if (!address)
            return null;
        const hosts = Chiaki.hosts;
        for (let i = 0; i < hosts.length; ++i) {
            if (hosts[i].address && hosts[i].address.toLowerCase() === address.toLowerCase())
                return hosts[i];
        }
        return null;
    }
    // { name, ps5 } of a linked console by host id (hosts list first, then the registrations)
    function registeredInfo(id) {
        const h = findHost(id);
        if (h && h.name)
            return { name: h.name, ps5: h.ps5 };
        if (id && id.startsWith("mac:")) {
            const regs = Chiaki.settings.registeredHosts;
            for (let i = 0; i < regs.length; ++i) {
                if ("mac:" + regs[i].mac === id)
                    return { name: regs[i].name, ps5: regs[i].ps5 };
            }
        }
        return null;
    }

    function refreshLists() {
        const hosts = Chiaki.hosts;
        const found = [];
        const foundIds = {};
        for (let i = 0; i < hosts.length; ++i) {
            const h = hosts[i];
            if (!h.discovered || h.registered || !h.display)
                continue;
            foundIds[h.id] = true;
            found.push({ key: h.id, id: h.id, name: h.name, address: h.address, ps5: h.ps5, state: h.state,
                         duid: h.duid || "", mac: h.mac || "" });
        }
        const devs = Chiaki.psnDevices || [];
        const psn = [];
        for (let i = 0; i < devs.length; ++i) {
            const d = devs[i];
            if (d.registered)
                continue;
            // Already listed as found on the network (that card links through PSN too)
            if (d.onLan && d.hostId && foundIds[d.hostId])
                continue;
            psn.push({ key: "psn:" + d.duid, duid: d.duid, name: d.name, ps5: d.ps5 !== false,
                       remotePlayEnabled: d.remotePlayEnabled !== false, hostId: d.hostId || "", onLan: !!d.onLan });
        }
        if (JSON.stringify(found) !== JSON.stringify(discoveredList))
            discoveredList = found;
        if (JSON.stringify(psn) !== JSON.stringify(psnList))
            psnList = psn;
    }

    // A focused card was rebuilt: give the focus to the card with the same key (D4).
    function restoreCardFocus() {
        if (!restoreKey)
            return;
        const key = restoreKey;
        restoreKey = "";
        const w = wizard.Window.window;
        const current = w ? w.activeFocusItem : null;
        if (current && current.visible && current.cardKey !== undefined && current.cardKey === key)
            return;
        for (const rep of [foundRepeater, psnRepeater]) {
            for (let i = 0; i < rep.count; ++i) {
                const item = rep.itemAt(i);
                if (item && item.cardKey === key) {
                    item.forceActiveFocus(Qt.TabFocusReason);
                    return;
                }
            }
        }
        if (step === "pick" && (!current || !current.visible))
            pickPage.focusFirst();
    }

    function chooseLinkMode() {
        linkMode = (target && target.duid && signedIn) ? "psn" : "pin";
    }

    function resetLinkState() {
        errorReason = "";
        errorText = "";
        infoText = "";
        logLines = [];
        linking = false;
        psnLinking = false;
        pinBoxes.clear();
        passcodeBoxes.clear();
        detailsExpander.expanded = false;
    }

    function goLink(t) {
        target = t;
        ps4Target = 1000;
        resetLinkState();
        chooseLinkMode();
        step = "link";
        Qt.callLater(focusStep);
    }

    function goPick() {
        target = null;
        resetLinkState();
        step = "pick";
        Qt.callLater(focusStep);
    }

    function linkFromHost(h) {
        goLink({ hostId: h.id, address: h.address || "", name: h.name, ps5: h.ps5, ps5Known: true,
                 duid: h.duid || "", mac: h.mac || "" });
    }

    function linkFromPsn(d) {
        const h = d.hostId ? findHost(d.hostId) : null;
        goLink({ hostId: d.hostId || "", address: h ? h.address : "", name: d.name, ps5: d.ps5, ps5Known: true,
                 duid: d.duid, mac: h ? h.mac : "" });
    }

    // "this PC" -> "This PC" (deviceNoun starts a sentence)
    function capitalised(text) {
        return text.length ? text.charAt(0).toUpperCase() + text.slice(1) : text;
    }

    function focusStep() {
        if (step === "pick") {
            if (initialFocus === "ip") {
                initialFocus = "";
                ipField.forceActiveFocus(Qt.TabFocusReason);
                ipField.readOnly = false;
                return;
            }
            pickPage.contentY = 0;
            pickPage.focusFirst();
        } else if (step === "link") {
            linkPage.contentY = 0;
            if (psnLinking || linking) {
                cancelLinkButton.forceActiveFocus(Qt.TabFocusReason);
            } else if (linkMode === "psn") {
                psnLinkButton.forceActiveFocus(Qt.TabFocusReason);
            } else if (!hasAccountId) {
                signInForLinkButton.forceActiveFocus(Qt.TabFocusReason);
            } else {
                pinBoxes.focusFirstEmpty();
            }
        } else if (step === "done") {
            if (linkedPlayAfter)
                doneBackButton.forceActiveFocus(Qt.TabFocusReason);
            else
                playNowButton.forceActiveFocus(Qt.TabFocusReason);
        }
    }

    // ---- address / probe ----
    function addressProblem(text, final) {
        const t = (text || "").trim();
        if (!t.length)
            return final ? qsTr("Enter the console's IP address, for example 192.168.1.20.") : "";
        if (/^[0-9.]+$/.test(t)) {
            const parts = t.split(".");
            for (const p of parts) {
                if (p.length > 3 || (p.length && parseInt(p, 10) > 255))
                    return qsTr("Not a valid IP address: each part is a number from 0 to 255, like 192.168.1.20.");
            }
            if (parts.length > 4)
                return qsTr("Not a valid IP address: it has four parts, like 192.168.1.20.");
            if (final && (parts.length !== 4 || parts.some((p) => !p.length)))
                return qsTr("Not a valid IP address: it has four parts, like 192.168.1.20.");
            return "";
        }
        if (t.indexOf(":") >= 0) {
            if (!/^[0-9a-fA-F:.]+$/.test(t) || (final && (t.match(/:/g) || []).length < 2))
                return qsTr("Not a valid IPv6 address.");
            return "";
        }
        if (!/^[A-Za-z0-9.-]+$/.test(t))
            return qsTr("Use an IP address, or a host name with only letters, digits, dots and dashes.");
        if (final && !/^[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?(\.[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?)*$/.test(t))
            return qsTr("Not a valid host name.");
        return "";
    }
    readonly property string ipProblem: addressProblem(ipField.text, ipTouched)

    function startProbe() {
        if (probing)
            return;
        ipTouched = true;
        const address = ipField.text.trim();
        if (addressProblem(address, true).length) {
            ipField.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        ipField.readOnly = true;
        probeResult = null;
        probeAddress = address;
        probing = true;
        probeTimeout.restart();
        Chiaki.probeConsole(address);
    }

    function saveAddress(address, mac) {
        const id = Chiaki.addManualHostAddress(address, mac || "");
        return id;
    }

    // ---- link ----
    readonly property string pinAddress: {
        if (!target)
            return "";
        return target.address ? target.address : "255.255.255.255";
    }

    function startPsnLink() {
        if (!target || !target.duid || psnLinking)
            return;
        resetLinkState();
        psnLinking = true;
        Chiaki.autoRegisterDuid(target.duid, true);
        Qt.callLater(focusStep);
    }

    function startPinLink() {
        if (!target || !pinBoxes.complete || linking)
            return;
        if (passcodeBoxes.value.length && !passcodeBoxes.complete) {
            moreOptions.expanded = true;
            errorReason = "passcode";
            errorText = qsTr("The console login passcode has 4 digits. Fill in all four or clear it.");
            Qt.callLater(() => passcodeBoxes.focusFirstEmpty());
            return;
        }
        errorReason = "";
        errorText = "";
        infoText = "";
        logLines = [];
        linking = true;
        const ps5 = target.ps5;
        Chiaki.registerWithPin(pinAddress, pinBoxes.value, passcodeBoxes.value, ps5, playAfter, ps5 ? 0 : ps4Target);
        Qt.callLater(focusStep);
    }

    function reasonText(reason, message) {
        switch (reason) {
        case "wrongPin":
            return (target && target.ps5 === false)
                   ? qsTr("Wrong code - check the PS4 screen. The code changes every few minutes.")
                   : qsTr("Wrong code - check the PS5 screen. The code changes every few minutes.");
        case "notInLinkMode":
            return qsTr("The PS5 is not showing the Link device screen. Open Settings → System → Remote Play → Link Device on the console and keep it open.");
        case "unreachable":
            return broadcastTarget ? qsTr("No console answered on this network. Check that the console is on and on the same network as %1.").arg(Chiaki.caps.deviceNoun)
                                   : qsTr("Could not reach the console at this address. Check the address and that the console is on.");
        case "psnFailed":
            return message && message.length ? message
                                             : qsTr("The console did not accept your PlayStation account. Sign in again and retry.");
        case "noAccountId":
            return qsTr("Sign in to PlayStation Network first: the console is linked to your account.");
        case "canceled":
            return "";
        default:
            return message && message.length ? message : qsTr("Linking failed.");
        }
    }

    function close() {
        if (linking) {
            Chiaki.cancelRegistration();
            return;
        }
        if (psnLinking) {
            Chiaki.cancelRegistration();
            psnLinking = false;
            Qt.callLater(focusStep);
            return;
        }
        if (step === "link") {
            goPick();
            return;
        }
        root.closeDialog();
    }

    function finishClose() {
        root.closeDialog();
    }

    // ------------------------------------------------------------------ lifecycle
    Component.onCompleted: {
        Chiaki.holdDiscovery("wizard", true);
        refreshLists();
        let t = null;
        if (presetHostId) {
            const h = findHost(presetHostId);
            if (h && !h.registered)
                t = { hostId: h.id, address: h.address || "", name: h.name, ps5: h.ps5, ps5Known: true,
                      duid: h.duid || presetDuid, mac: h.mac || "" };
        }
        if (!t && presetAddress && presetAddress !== "255.255.255.255" && (startStep === "register" || presetDuid)) {
            // A console at a known address (legacy registDialogRequested passes address + duid)
            const h = findHostByAddress(presetAddress);
            if (h && !h.registered)
                t = { hostId: h.id, address: h.address, name: h.name, ps5: h.ps5, ps5Known: true,
                      duid: h.duid || presetDuid, mac: h.mac || "" };
        }
        if (!t && presetDuid) {
            const devs = Chiaki.psnDevices || [];
            for (const d of devs) {
                if (d.duid === presetDuid) {
                    const h = d.hostId ? findHost(d.hostId) : null;
                    t = { hostId: d.hostId || "", address: h ? h.address : presetAddress, name: d.name,
                          ps5: d.ps5 !== false, ps5Known: true, duid: d.duid, mac: h ? h.mac : "" };
                    break;
                }
            }
            if (!t)
                t = { hostId: "", address: presetAddress, name: qsTr("Console on your account"), ps5: presetPs5,
                      ps5Known: true, duid: presetDuid, mac: "" };
        }
        if (!t && startStep === "register") {
            const address = presetAddress || "255.255.255.255";
            const h = findHostByAddress(address);
            t = { hostId: h ? h.id : "", address: address,
                  name: h ? h.name : (address === "255.255.255.255" ? qsTr("Console on this network") : nameForAddress(address)),
                  ps5: h ? h.ps5 : presetPs5, ps5Known: !!h || address !== "255.255.255.255",
                  duid: h ? (h.duid || "") : "", mac: h ? (h.mac || "") : "" };
        }
        if (t) {
            target = t;
            chooseLinkMode();
            step = "link";
        } else if (presetAddress && presetAddress !== "255.255.255.255") {
            ipField.text = presetAddress;
        }
        started = true;
    }
    Component.onDestruction: {
        if (linking && Chiaki.registrationActive)
            Chiaki.cancelRegistration();
        Chiaki.holdDiscovery("wizard", false);
    }
    StackView.onActivated: Qt.callLater(focusStep)

    onSignedInChanged: {
        // Back from the sign-in page: PSN cards / no-code linking become available.
        refreshLists();
        if (step === "link" && !linking && !psnLinking)
            chooseLinkMode();
    }

    // ------------------------------------------------------------------ inline components

    // Row of single-digit boxes (link code, console passcode).
    component DigitBoxes: Row {
        id: db
        property int count: 8
        property var digits: []
        property bool masked: false
        property bool error: false
        property real boxWidth: 46 * Theme.s
        readonly property string value: {
            let s = "";
            for (let i = 0; i < count; ++i)
                s += digits[i] ? digits[i] : "";
            return s;
        }
        readonly property bool complete: {
            for (let i = 0; i < count; ++i) {
                if (!digits[i])
                    return false;
            }
            return true;
        }
        readonly property bool empty: value.length === 0
        signal submitted()
        signal edited()

        spacing: Theme.space2

        function setDigit(i, d) {
            const a = digits.slice();
            while (a.length < count)
                a.push("");
            a[i] = d;
            digits = a;
            edited();
        }
        function clear() {
            digits = [];
            edited();
        }
        function focusBox(i) {
            const b = boxRepeater.itemAt(Math.max(0, Math.min(count - 1, i)));
            if (b)
                b.forceActiveFocus(Qt.TabFocusReason);
        }
        function focusFirstEmpty() {
            for (let i = 0; i < count; ++i) {
                if (!digits[i]) {
                    focusBox(i);
                    return;
                }
            }
            focusBox(count - 1);
        }
        function setValue(text) {
            const s = String(text || "").replace(/\D/g, "").slice(0, count);
            const a = [];
            for (let i = 0; i < count; ++i)
                a.push(i < s.length ? s[i] : "");
            digits = a;
            edited();
        }
        function pasteAt(i) {
            clip.text = "";
            clip.paste();
            const s = clip.text.replace(/\D/g, "");
            clip.text = "";
            if (!s.length)
                return;
            if (s.length >= count) {
                setValue(s);
                focusBox(count - 1);
                return;
            }
            const a = digits.slice();
            while (a.length < count)
                a.push("");
            let n = i;
            for (let k = 0; k < s.length && n < count; ++k, ++n)
                a[n] = s[k];
            digits = a;
            edited();
            focusBox(Math.min(n, count - 1));
        }

        TextInput {
            id: clip
            visible: false
            width: 0
            height: 0
        }

        Repeater {
            id: boxRepeater
            model: db.count
            delegate: Rectangle {
                id: box
                required property int index
                readonly property string digit: db.digits[index] || ""
                width: db.boxWidth
                height: Math.round(db.boxWidth * 1.25)
                radius: Theme.radiusS
                activeFocusOnTab: true
                color: activeFocus ? Theme.accentSoft : (boxHover.hovered ? Theme.cardHover : Theme.card)
                border.width: activeFocus || db.error ? Theme.focusWidth : 1
                border.color: db.error ? Theme.danger : (activeFocus ? Theme.accent : Theme.cardBorder)
                Behavior on color { ColorAnimation { duration: Theme.animFast } }

                Accessible.role: Accessible.EditableText
                Accessible.name: qsTr("Digit %1 of %2").arg(index + 1).arg(db.count)

                Label {
                    anchors.centerIn: parent
                    text: box.digit ? (db.masked ? "•" : box.digit) : ""
                    font.pixelSize: Theme.fontHeadline
                    font.bold: true
                    color: Theme.text
                }
                Rectangle {
                    visible: !box.digit
                    anchors {
                        horizontalCenter: parent.horizontalCenter
                        bottom: parent.bottom
                        bottomMargin: parent.height * 0.24
                    }
                    width: parent.width * 0.4
                    height: 2
                    radius: 1
                    color: box.activeFocus ? Theme.accent : Theme.textDisabled
                }
                HoverHandler {
                    id: boxHover
                    cursorShape: Qt.IBeamCursor
                }
                TapHandler {
                    onTapped: box.forceActiveFocus(Qt.MouseFocusReason)
                }

                Keys.onPressed: (event) => {
                    const ctrl = (event.modifiers & Qt.ControlModifier) !== 0;
                    // StandardKey.Paste covers Cmd+V on macOS and the platform paste keys elsewhere
                    if (event.matches(StandardKey.Paste) || (ctrl && event.key === Qt.Key_V) || event.key === Qt.Key_Paste
                            || ((event.modifiers & Qt.ShiftModifier) && event.key === Qt.Key_Insert)) {
                        db.pasteAt(index);
                        event.accepted = true;
                        return;
                    }
                    if (!ctrl && !(event.modifiers & Qt.AltModifier) && event.text.length === 1
                            && event.text >= "0" && event.text <= "9") {
                        db.setDigit(index, event.text);
                        if (index < db.count - 1)
                            db.focusBox(index + 1);
                        event.accepted = true;
                        return;
                    }
                    switch (event.key) {
                    case Qt.Key_Backspace:
                        if (box.digit) {
                            db.setDigit(index, "");
                        } else if (index > 0) {
                            db.setDigit(index - 1, "");
                            db.focusBox(index - 1);
                        }
                        event.accepted = true;
                        break;
                    case Qt.Key_Delete:
                        db.setDigit(index, "");
                        event.accepted = true;
                        break;
                    case Qt.Key_Left:
                        if (index > 0) {
                            db.focusBox(index - 1);
                        } else {
                            const prev = box.nextItemInFocusChain(false);
                            if (prev)
                                prev.forceActiveFocus(Qt.BacktabFocusReason);
                        }
                        event.accepted = true;
                        break;
                    case Qt.Key_Right:
                        if (index < db.count - 1) {
                            db.focusBox(index + 1);
                        } else {
                            const next = box.nextItemInFocusChain(true);
                            if (next)
                                next.forceActiveFocus(Qt.TabFocusReason);
                        }
                        event.accepted = true;
                        break;
                    case Qt.Key_Up:
                        db.setDigit(index, box.digit ? String((parseInt(box.digit, 10) + 1) % 10) : "0");
                        event.accepted = true;
                        break;
                    case Qt.Key_Down:
                        db.setDigit(index, box.digit ? String((parseInt(box.digit, 10) + 9) % 10) : "9");
                        event.accepted = true;
                        break;
                    case Qt.Key_Home:
                        db.focusBox(0);
                        event.accepted = true;
                        break;
                    case Qt.Key_End:
                        db.focusBox(db.count - 1);
                        event.accepted = true;
                        break;
                    case Qt.Key_Return:
                    case Qt.Key_Enter:
                        if (db.complete)
                            db.submitted();
                        else if (box.digit && index < db.count - 1)
                            db.focusBox(index + 1);
                        else
                            db.focusFirstEmpty();
                        event.accepted = true;
                        break;
                    }
                }
            }
        }
    }

    // Focusable card that acts like a button (console to choose, sign-in prompt).
    component ChoiceCard: Rectangle {
        id: card
        property string cardKey: ""
        property string title: ""
        property string subtitle: ""
        property string note: ""
        property color noteColor: Theme.warning
        property string badge: ""
        property color badgeColor: Theme.accent
        property string iconSource: ""
        property bool cardEnabled: true
        property bool showChevron: true
        signal activated()

        Layout.fillWidth: true
        implicitHeight: cardRow.implicitHeight + 2 * Theme.space3
        radius: Theme.radiusM
        activeFocusOnTab: true
        color: activeFocus ? Theme.accentSoft : (cardHover.hovered && cardEnabled ? Theme.cardHover : Theme.card)
        border.width: activeFocus ? Theme.focusWidth : 1
        border.color: activeFocus ? Theme.accent : Theme.cardBorder
        Behavior on color { ColorAnimation { duration: Theme.animFast } }

        Accessible.role: Accessible.Button
        Accessible.name: title

        Keys.onPressed: (event) => {
            switch (event.key) {
            case Qt.Key_Up:
            case Qt.Key_Down: {
                const item = card.nextItemInFocusChain(event.key === Qt.Key_Down);
                if (item)
                    item.forceActiveFocus(event.key === Qt.Key_Down ? Qt.TabFocusReason : Qt.BacktabFocusReason);
                event.accepted = true;
                break;
            }
            case Qt.Key_Return:
            case Qt.Key_Enter:
            case Qt.Key_Space:
                if (card.cardEnabled)
                    card.activated();
                event.accepted = true;
                break;
            }
        }

        HoverHandler {
            id: cardHover
            cursorShape: card.cardEnabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        }
        TapHandler {
            onTapped: {
                card.forceActiveFocus(Qt.MouseFocusReason);
                if (card.cardEnabled)
                    card.activated();
            }
        }

        RowLayout {
            id: cardRow
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: Theme.space4
                rightMargin: Theme.space4
            }
            spacing: Theme.space4

            Item {
                visible: card.iconSource.length > 0
                Layout.preferredWidth: 64 * Theme.s
                Layout.preferredHeight: 28 * Theme.s
                Image {
                    anchors.centerIn: parent
                    width: parent.width
                    height: parent.height
                    fillMode: Image.PreserveAspectFit
                    sourceSize.width: width * 2
                    source: card.iconSource
                    opacity: card.cardEnabled ? 0.95 : 0.45
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    Layout.fillWidth: true
                    text: card.title
                    font.pixelSize: Theme.fontLabel
                    font.bold: true
                    color: card.cardEnabled ? Theme.text : Theme.textSubtle
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: card.subtitle
                    font.pixelSize: Theme.fontBody
                    color: Theme.textSubtle
                    wrapMode: Text.WordWrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: card.note
                    font.pixelSize: Theme.fontSmall
                    color: card.noteColor
                    wrapMode: Text.WordWrap
                }
            }
            Rectangle {
                visible: card.badge.length > 0
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: badgeLabel.implicitWidth + 2 * Theme.space2
                implicitHeight: badgeLabel.implicitHeight + Theme.space1
                radius: height / 2
                color: Qt.rgba(card.badgeColor.r, card.badgeColor.g, card.badgeColor.b, 0.16)
                border.width: 1
                border.color: Qt.rgba(card.badgeColor.r, card.badgeColor.g, card.badgeColor.b, 0.5)
                Label {
                    id: badgeLabel
                    anchors.centerIn: parent
                    text: card.badge
                    font.pixelSize: Theme.fontCaption
                    font.bold: true
                    color: card.badgeColor
                }
            }
            Label {
                visible: card.showChevron && card.cardEnabled
                text: "›"
                font.pixelSize: Theme.fontHeadline
                color: card.activeFocus ? Theme.accent : Theme.textSubtle
            }
        }
    }

    // Collapsible section with a tertiary header button.
    component Expander: ColumnLayout {
        id: ex
        property string title: ""
        property bool expanded: false
        default property alias body: exBody.data
        Layout.fillWidth: true
        spacing: Theme.space2

        AppButton {
            kind: "tertiary"
            text: (ex.expanded ? "▾  " : "▸  ") + ex.title
            onClicked: ex.expanded = !ex.expanded
        }
        ColumnLayout {
            id: exBody
            visible: ex.expanded
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space4
            spacing: Theme.space3
        }
    }

    // C.TextField that reports Return/Enter while editing (C.TextField makes itself read-only on
    // Return before the field sees the key, so its own accepted() never fires).
    component EntryField: C.TextField {
        id: ef
        signal submitted()
        function handleReturn(event) {
            if (ef.readOnly) {
                ef.readOnly = false;
                Qt.inputMethod.show();
            } else {
                ef.readOnly = true;
                ef.submitted();
            }
            event.accepted = true;
        }
        Keys.onReturnPressed: (event) => ef.handleReturn(event)
        Keys.onEnterPressed: (event) => ef.handleReturn(event)
    }

    component SectionLabel: Label {
        Layout.fillWidth: true
        Layout.topMargin: Theme.space3
        font.pixelSize: Theme.fontCaption
        font.letterSpacing: 2
        font.bold: true
        color: Theme.accent
    }

    component BodyText: Label {
        Layout.fillWidth: true
        font.pixelSize: Theme.fontBody
        color: Theme.textSubtle
        wrapMode: Text.WordWrap
    }

    component Spinner: BusyIndicator {
        implicitWidth: 28 * Theme.s
        implicitHeight: 28 * Theme.s
        padding: 0
        Material.accent: Theme.accent
    }

    // ------------------------------------------------------------------ content
    Item {
        id: content

        Timer {
            id: probeTimeout
            interval: 5000
            onTriggered: {
                if (!wizard.probing)
                    return;
                wizard.probing = false;
                wizard.probeResult = { address: wizard.probeAddress, found: false, ps5: true, name: "", state: "",
                                       mac: "", registered: false };
            }
        }

        Connections {
            target: Chiaki
            function onHostsChanged() {
                wizard.refreshLists();
            }
            function onPsnDevicesChanged() {
                wizard.refreshLists();
            }
            function onProbeFinished(address, found, ps5, name, state, mac, registered) {
                if (!wizard.probing || address.trim().toLowerCase() !== wizard.probeAddress.toLowerCase())
                    return;
                probeTimeout.stop();
                wizard.probing = false;
                wizard.probeResult = { address: wizard.probeAddress, found: found, ps5: ps5, name: name, state: state,
                                       mac: mac, registered: registered };
                Qt.callLater(() => probePrimary.forceActiveFocus(Qt.TabFocusReason));
            }
            function onRegistrationLog(line) {
                if (!wizard.linking && !wizard.psnLinking)
                    return;
                const lines = wizard.logLines.slice();
                lines.push(line);
                if (lines.length > 200)
                    lines.shift();
                wizard.logLines = lines;
            }
            function onRegistrationFinished(ok, reason, message, hostId) {
                if (!wizard.linking && !wizard.psnLinking)
                    return;
                const wasPsn = wizard.psnLinking;
                wizard.linking = false;
                wizard.psnLinking = false;
                if (ok) {
                    wizard.linkedHostId = hostId;
                    const info = wizard.registeredInfo(hostId);
                    wizard.linkedName = info ? info.name
                                             : (wizard.target && !wizard.broadcastTarget ? wizard.target.name : qsTr("Your console"));
                    wizard.linkedPs5 = info ? info.ps5 !== false : (wizard.target ? wizard.target.ps5 !== false : true);
                    wizard.linkedPlayAfter = wasPsn || wizard.playAfter;
                    wizard.step = "done";
                    Qt.callLater(wizard.focusStep);
                    return;
                }
                wizard.errorReason = reason;
                wizard.errorText = wizard.reasonText(reason, message);
                if (reason === "canceled")
                    wizard.infoText = qsTr("Linking was cancelled. Nothing was saved.");
                if (reason === "wrongPin") {
                    pinBoxes.clear();
                    Qt.callLater(() => pinBoxes.focusBox(0));
                } else {
                    Qt.callLater(wizard.focusStep);
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.bgTop }
                GradientStop { position: 1.0; color: Theme.bgBottom }
            }
            DitheredBackground {}
        }

        // ---- step indicator ----
        Row {
            id: stepIndicator
            anchors {
                top: parent.top
                topMargin: Theme.space4
                horizontalCenter: parent.horizontalCenter
            }
            spacing: Theme.space2

            Repeater {
                model: [
                    { id: "pick", label: qsTr("Find console") },
                    { id: "link", label: qsTr("Link") },
                    { id: "done", label: qsTr("Done") }
                ]
                delegate: Row {
                    id: stepItem
                    required property var modelData
                    required property int index
                    readonly property int current: wizard.step === "pick" ? 0 : (wizard.step === "link" ? 1 : 2)
                    readonly property bool active: index === current
                    readonly property bool past: index < current
                    spacing: Theme.space2

                    Rectangle {
                        visible: stepItem.index > 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: 48 * Theme.s
                        height: 2
                        radius: 1
                        color: stepItem.past || stepItem.active ? Theme.accent : Theme.cardBorder
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26 * Theme.s
                        height: width
                        radius: width / 2
                        color: stepItem.active || stepItem.past ? Theme.accent : "transparent"
                        border.width: stepItem.active || stepItem.past ? 0 : 1
                        border.color: Theme.textDisabled
                        Label {
                            anchors.centerIn: parent
                            text: stepItem.past ? "✓" : String(stepItem.index + 1)
                            font.pixelSize: Theme.fontSmall
                            font.bold: true
                            color: stepItem.active || stepItem.past ? Theme.text : Theme.textDisabled
                        }
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: stepItem.modelData.label
                        font.pixelSize: Theme.fontBody
                        font.bold: stepItem.active
                        color: stepItem.active ? Theme.text : (stepItem.past ? Theme.textSubtle : Theme.textDisabled)
                    }
                }
            }
        }

        StackLayout {
            id: pages
            anchors {
                top: stepIndicator.bottom
                topMargin: Theme.space2
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
            currentIndex: wizard.step === "pick" ? 0 : (wizard.step === "link" ? 1 : 2)

            // ============================================================ PICK
            SettingsPage {
                id: pickPage
                maxContentWidth: 820 * Theme.s
                spacing: Theme.space3

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Which console do you want to add?")
                    font.pixelSize: Theme.fontHeadline
                    font.bold: true
                    color: Theme.text
                    wrapMode: Text.WordWrap
                }
                BodyText {
                    text: qsTr("Turn the console on, or put it in rest mode, and make sure it is on the same network as %1.").arg(Chiaki.caps.deviceNoun)
                }

                // ---- (a) found on the network ----
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    SectionLabel {
                        Layout.fillWidth: false
                        text: qsTr("FOUND ON YOUR NETWORK")
                    }
                    Spinner {
                        Layout.topMargin: Theme.space3
                        visible: Chiaki.discoveryActive
                        running: visible
                        implicitWidth: 18 * Theme.s
                        implicitHeight: 18 * Theme.s
                    }
                    Label {
                        Layout.topMargin: Theme.space3
                        visible: Chiaki.discoveryActive
                        text: qsTr("Searching…")
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textSubtle
                    }
                    Item { Layout.fillWidth: true }
                }

                Repeater {
                    id: foundRepeater
                    model: wizard.discoveredList
                    delegate: ChoiceCard {
                        required property var modelData
                        cardKey: modelData.key
                        iconSource: modelData.ps5 ? "qrc:/icons/console-ps5.svg" : "qrc:/icons/console-ps4.svg"
                        title: modelData.name
                        subtitle: {
                            const parts = [wizard.consoleLabel(modelData.ps5), Theme.statusText(modelData.state, false, false)];
                            if (!wizard.streamer && modelData.address)
                                parts.push(modelData.address);
                            return parts.join("  ·  ");
                        }
                        badge: modelData.state === "ready" ? qsTr("On") : (modelData.state === "standby" ? qsTr("Rest mode") : "")
                        badgeColor: Theme.statusColor(modelData.state)
                        note: modelData.duid && wizard.signedIn ? qsTr("Can be linked through PlayStation Network - no code needed") : ""
                        noteColor: Theme.accent
                        onActivated: wizard.linkFromHost(modelData)
                        Component.onCompleted: if (wizard.restoreKey === cardKey) Qt.callLater(wizard.restoreCardFocus)
                        Component.onDestruction: if (activeFocus) { wizard.restoreKey = cardKey; Qt.callLater(wizard.restoreCardFocus); }
                    }
                }

                BodyText {
                    visible: wizard.discoveredList.length === 0
                    text: Chiaki.discoveryActive
                          ? qsTr("No new console found yet. Consoles that are already linked are not listed here.")
                          : qsTr("Not searching the network right now.")
                }

                // ---- (b) PlayStation account ----
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    SectionLabel {
                        Layout.fillWidth: false
                        text: qsTr("ON YOUR PLAYSTATION ACCOUNT")
                    }
                    Spinner {
                        Layout.topMargin: Theme.space3
                        visible: Chiaki.psnDevicesLoading
                        running: visible
                        implicitWidth: 18 * Theme.s
                        implicitHeight: 18 * Theme.s
                    }
                    Item { Layout.fillWidth: true }
                    AppButton {
                        Layout.topMargin: Theme.space2
                        visible: wizard.signedIn
                        kind: "tertiary"
                        text: qsTr("Refresh")
                        enabled: !Chiaki.psnDevicesLoading
                        onClicked: Chiaki.refreshPsnDevices()
                    }
                }

                ChoiceCard {
                    visible: !wizard.signedIn
                    iconSource: "qrc:/icons/account.svg"
                    title: qsTr("Sign in to see your consoles")
                    subtitle: qsTr("Consoles on your PlayStation account can be linked without a code, and you can play them over the internet.")
                    onActivated: root.showSignIn("wizard")
                }

                Repeater {
                    id: psnRepeater
                    model: wizard.signedIn ? wizard.psnList : []
                    delegate: ChoiceCard {
                        required property var modelData
                        cardKey: modelData.key
                        iconSource: modelData.ps5 ? "qrc:/icons/console-ps5.svg" : "qrc:/icons/console-ps4.svg"
                        title: modelData.name
                        subtitle: modelData.onLan ? qsTr("%1  ·  also on this network").arg(wizard.consoleLabel(modelData.ps5))
                                                  : wizard.consoleLabel(modelData.ps5)
                        cardEnabled: modelData.remotePlayEnabled
                        badge: modelData.remotePlayEnabled ? qsTr("No code needed") : qsTr("Remote Play off")
                        badgeColor: modelData.remotePlayEnabled ? Theme.accent : Theme.warning
                        note: modelData.remotePlayEnabled ? ""
                              : qsTr("Turn on Remote Play on the console: Settings → System → Remote Play → Enable Remote Play. Then choose Refresh.")
                        onActivated: wizard.linkFromPsn(modelData)
                        Component.onCompleted: if (wizard.restoreKey === cardKey) Qt.callLater(wizard.restoreCardFocus)
                        Component.onDestruction: if (activeFocus) { wizard.restoreKey = cardKey; Qt.callLater(wizard.restoreCardFocus); }
                    }
                }

                BodyText {
                    visible: wizard.signedIn && wizard.psnList.length === 0
                    text: {
                        if (Chiaki.psnDevicesLoading)
                            return qsTr("Getting the consoles on your account…");
                        if (!Chiaki.psnDevicesUpdatedAt || isNaN(Chiaki.psnDevicesUpdatedAt.getTime()))
                            return qsTr("The console list has not been loaded yet. Choose Refresh.");
                        if ((Chiaki.psnDevices || []).length === 0)
                            return qsTr("No PS5 was found on your account.");
                        return qsTr("All PS5 consoles on your account are already linked or listed above.");
                    }
                }

                // ---- (c) address ----
                SectionLabel {
                    text: qsTr("ENTER IP ADDRESS")
                }
                BodyText {
                    text: qsTr("For a console on another network, or one that is not found automatically. On the PS5 the address is under Settings → Network → Connection Status → View Connection Status.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space3

                    EntryField {
                        id: ipField
                        Layout.fillWidth: true
                        placeholderText: qsTr("For example 192.168.1.20")
                        echoMode: wizard.streamer ? TextInput.Password : TextInput.Normal
                        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
                        Material.accent: wizard.ipProblem.length ? Theme.danger : Theme.accent
                        onSubmitted: wizard.startProbe()
                        onEditingFinished: if (text.trim().length) wizard.ipTouched = true
                        onTextChanged: {
                            if (wizard.probeResult && text.trim() !== wizard.probeAddress)
                                wizard.probeResult = null;
                        }
                        KeyNavigation.priority: KeyNavigation.BeforeItem
                        KeyNavigation.right: readOnly ? searchButton : null
                    }
                    AppButton {
                        id: searchButton
                        kind: "secondary"
                        text: wizard.probing ? qsTr("Searching…") : qsTr("Search")
                        enabled: !wizard.probing
                        onClicked: wizard.startProbe()
                        KeyNavigation.left: ipField
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: wizard.ipProblem
                    color: Theme.danger
                    font.pixelSize: Theme.fontBody
                    wrapMode: Text.WordWrap
                }
                RowLayout {
                    visible: wizard.probing
                    spacing: Theme.space2
                    Spinner { running: wizard.probing }
                    Label {
                        text: qsTr("Asking the console at this address…")
                        color: Theme.textSubtle
                        font.pixelSize: Theme.fontBody
                    }
                }

                // probe result
                Rectangle {
                    id: probeCard
                    visible: !!wizard.probeResult
                    Layout.fillWidth: true
                    implicitHeight: probeColumn.implicitHeight + 2 * Theme.space4
                    radius: Theme.radiusM
                    color: Theme.card
                    border.width: 1
                    border.color: wizard.probeResult && !wizard.probeResult.found ? Theme.warning : Theme.cardBorder

                    readonly property var r: wizard.probeResult || ({})

                    ColumnLayout {
                        id: probeColumn
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                            margins: Theme.space4
                        }
                        spacing: Theme.space2

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.space3
                            Image {
                                visible: !!probeCard.r.found
                                Layout.preferredWidth: 64 * Theme.s
                                Layout.preferredHeight: 26 * Theme.s
                                fillMode: Image.PreserveAspectFit
                                sourceSize.width: width * 2
                                source: probeCard.r.ps5 ? "qrc:/icons/console-ps5.svg" : "qrc:/icons/console-ps4.svg"
                            }
                            Image {
                                visible: !probeCard.r.found
                                Layout.preferredWidth: 24 * Theme.s
                                Layout.preferredHeight: 24 * Theme.s
                                sourceSize: Qt.size(width, height)
                                source: "qrc:/icons/warning.svg"
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    text: probeCard.r.found
                                          ? "%1  ·  %2".arg(probeCard.r.name || qsTr("PlayStation console")).arg(wizard.consoleLabel(probeCard.r.ps5))
                                          : qsTr("No answer - check the address, or save anyway")
                                    font.pixelSize: Theme.fontLabel
                                    font.bold: true
                                    color: Theme.text
                                    wrapMode: Text.WordWrap
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: {
                                        if (!probeCard.r.found)
                                            return qsTr("The console may be off, on another network, or blocked by a firewall. A console you reach over the internet can still be saved and linked through PlayStation Network.");
                                        let s = Theme.statusText(probeCard.r.state, probeCard.r.registered, false);
                                        if (probeCard.r.registered)
                                            s += "  ·  " + qsTr("already linked to %1").arg(Chiaki.caps.deviceNoun);
                                        return s;
                                    }
                                    font.pixelSize: Theme.fontBody
                                    color: Theme.textSubtle
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        RowLayout {
                            Layout.topMargin: Theme.space2
                            spacing: Theme.space3
                            AppButton {
                                id: probePrimary
                                kind: "primary"
                                glyph: "confirm"
                                text: {
                                    if (!probeCard.r.found)
                                        return qsTr("Save anyway");
                                    return probeCard.r.registered ? qsTr("Save address") : qsTr("Link this console");
                                }
                                onClicked: {
                                    const r = probeCard.r;
                                    if (r.found && !r.registered) {
                                        const h = wizard.findHostByAddress(r.address);
                                        wizard.goLink({ hostId: h ? h.id : "", address: r.address, name: r.name || wizard.nameForAddress(r.address),
                                                        ps5: r.ps5, ps5Known: true, duid: h ? (h.duid || "") : "", mac: r.mac || "" });
                                        return;
                                    }
                                    const id = wizard.saveAddress(r.address, r.mac);
                                    if (r.found && r.registered) {
                                        root.notify("success", qsTr("Address saved"),
                                                    qsTr("%1 can now also be reached at this address.").arg(r.name || qsTr("The console")), "");
                                        wizard.finishClose();
                                        return;
                                    }
                                    // Not answering: saved; link it (PSN when possible, else with a code).
                                    const h = wizard.findHost(id);
                                    wizard.goLink({ hostId: id, address: r.address, name: wizard.nameForAddress(r.address), ps5: true, ps5Known: false,
                                                    duid: h ? (h.duid || "") : "", mac: "" });
                                }
                            }
                            AppButton {
                                visible: !probeCard.r.found
                                kind: "secondary"
                                text: qsTr("Try again")
                                onClicked: wizard.startProbe()
                            }
                        }
                    }
                }

                // ---- code without a found console ----
                SectionLabel {
                    text: qsTr("OTHER WAYS")
                }
                ChoiceCard {
                    title: qsTr("Link with a code from the console")
                    subtitle: qsTr("Searches this network for the console that shows the Link Device screen.")
                    onActivated: wizard.goLink({ hostId: "", address: "255.255.255.255", name: qsTr("Console on this network"),
                                                 ps5: true, ps5Known: false, duid: "", mac: "" })
                }
                Item { Layout.preferredHeight: Theme.space6 }
            }

            // ============================================================ LINK
            SettingsPage {
                id: linkPage
                maxContentWidth: 820 * Theme.s
                spacing: Theme.space3

                readonly property var t: wizard.target || ({})

                // header: which console
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space4
                    Image {
                        visible: linkPage.t.ps5Known !== false
                        Layout.preferredWidth: 80 * Theme.s
                        Layout.preferredHeight: 32 * Theme.s
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: width * 2
                        source: linkPage.t.ps5 ? "qrc:/icons/console-ps5.svg" : "qrc:/icons/console-ps4.svg"
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Link %1").arg(linkPage.t.name || "")
                            font.pixelSize: Theme.fontHeadline
                            font.bold: true
                            color: Theme.text
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: {
                                const parts = [];
                                if (linkPage.t.ps5Known !== false)
                                    parts.push(wizard.consoleLabel(linkPage.t.ps5));
                                if (linkPage.t.address)
                                    parts.push(wizard.maskedAddress(linkPage.t.address));
                                return parts.join("  ·  ");
                            }
                            font.pixelSize: Theme.fontBody
                            color: Theme.textSubtle
                        }
                    }
                }

                // ---------------- shared status + Cancel (both link modes) ----------------
                // One bar outside the PSN and PIN columns, so Cancel is always visible (and focusable)
                // while a link runs, whichever mode started it (UI-BUG-1).
                Rectangle {
                    id: linkStatusBar
                    visible: wizard.linking || wizard.psnLinking
                    Layout.fillWidth: true
                    implicitHeight: linkStatusRow.implicitHeight + 2 * Theme.space3
                    radius: Theme.radiusM
                    color: Theme.accentSubtle
                    border.width: 1
                    border.color: Theme.accentStroke
                    RowLayout {
                        id: linkStatusRow
                        anchors {
                            left: parent.left
                            right: parent.right
                            verticalCenter: parent.verticalCenter
                            leftMargin: Theme.space4
                            rightMargin: Theme.space3
                        }
                        spacing: Theme.space3
                        Spinner {
                            running: linkStatusBar.visible
                        }
                        Label {
                            Layout.fillWidth: true
                            text: wizard.psnLinking
                                  ? (wizard.progress.phase === "registering" ? qsTr("Linking…") : qsTr("Connecting to PlayStation Network…"))
                                  : qsTr("Linking… keep the Link Device screen open on the console.")
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            wrapMode: Text.WordWrap
                        }
                        AppButton {
                            id: cancelLinkButton
                            visible: wizard.linking || wizard.psnLinking
                            kind: "secondary"
                            glyph: "back"
                            text: qsTr("Cancel")
                            onClicked: Chiaki.cancelRegistration()
                        }
                    }
                }

                // ---------------- PSN (no code) ----------------
                ColumnLayout {
                    visible: wizard.linkMode === "psn"
                    Layout.fillWidth: true
                    spacing: Theme.space3

                    BodyText {
                        text: qsTr("The console is linked through your PlayStation account - no code needed. It must be on or in rest mode and signed in to the same account. The stream starts as soon as it is linked.")
                    }
                    RowLayout {
                        spacing: Theme.space3
                        AppButton {
                            id: psnLinkButton
                            kind: "primary"
                            glyph: "confirm"
                            enabled: !wizard.psnLinking
                            text: qsTr("Link via PlayStation Network (no code)")
                            onClicked: wizard.startPsnLink()
                        }
                    }
                    AppButton {
                        visible: !wizard.psnLinking
                        kind: "tertiary"
                        text: qsTr("Use a code from the console instead")
                        onClicked: {
                            wizard.linkMode = "pin";
                            wizard.errorText = "";
                            Qt.callLater(wizard.focusStep);
                        }
                    }
                }

                // ---------------- PIN: sign-in needed first ----------------
                ColumnLayout {
                    visible: wizard.linkMode === "pin" && !wizard.hasAccountId
                    Layout.fillWidth: true
                    spacing: Theme.space3

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: signInCol.implicitHeight + 2 * Theme.space4
                        radius: Theme.radiusM
                        color: Theme.card
                        border.width: 1
                        border.color: Theme.cardBorder
                        ColumnLayout {
                            id: signInCol
                            anchors {
                                left: parent.left
                                right: parent.right
                                top: parent.top
                                margins: Theme.space4
                            }
                            spacing: Theme.space3
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Linking needs your PlayStation account")
                                font.pixelSize: Theme.fontTitle
                                font.bold: true
                                color: Theme.text
                                wrapMode: Text.WordWrap
                            }
                            BodyText {
                                text: qsTr("The console is linked to the account you play with. Sign in once; it also lets you play over the internet and link consoles without a code.")
                            }
                            AppButton {
                                id: signInForLinkButton
                                kind: "primary"
                                glyph: "confirm"
                                text: qsTr("Sign in to PlayStation")
                                onClicked: root.showSignIn("wizard")
                            }
                        }
                    }

                    Expander {
                        id: accountAdvanced
                        title: qsTr("Advanced: link without signing in")

                        BodyText {
                            text: qsTr("Public lookup finds the account ID from your PSN online ID. It only works when your PSN privacy settings let anyone find you.")
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Privacy: this sends your online ID to psn.flipscreen.games, a third-party service that is not run by Sony or by this app.")
                            color: Theme.warning
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.space3
                            EntryField {
                                id: lookupField
                                Layout.fillWidth: true
                                placeholderText: qsTr("PSN online ID")
                                echoMode: wizard.streamer ? TextInput.Password : TextInput.Normal
                                onSubmitted: lookupButton.clicked()
                            }
                            AppButton {
                                id: lookupButton
                                property bool busy: false
                                kind: "secondary"
                                text: busy ? qsTr("Looking up…") : qsTr("Public lookup")
                                enabled: !busy
                                onClicked: {
                                    if (busy)
                                        return;
                                    const username = lookupField.text.trim();
                                    if (!username.length) {
                                        lookupStatus.text = qsTr("Enter your PSN online ID first.");
                                        lookupStatus.color = Theme.danger;
                                        return;
                                    }
                                    busy = true;
                                    lookupStatus.text = "";
                                    const button = lookupButton;
                                    const request = new XMLHttpRequest();
                                    request.onreadystatechange = function() {
                                        if (request.readyState !== XMLHttpRequest.DONE)
                                            return;
                                        let accountId = "";
                                        let problem = "";
                                        try {
                                            if (request.status !== 200) {
                                                problem = request.status
                                                        ? qsTr("The lookup service answered with error %1.").arg(request.status)
                                                        : qsTr("Could not reach the lookup service.");
                                            } else {
                                                const response = JSON.parse(request.responseText);
                                                accountId = response && response["encoded_id"] ? String(response["encoded_id"]) : "";
                                                if (!accountId.length)
                                                    problem = response && response["error"] ? String(response["error"])
                                                                                            : qsTr("No account found with this online ID.");
                                            }
                                        } catch (e) {
                                            problem = qsTr("The lookup service sent an answer that could not be read.");
                                        }
                                        button.busy = false;
                                        if (accountId.length) {
                                            Chiaki.settings.psnAccountId = accountId;
                                            lookupStatus.text = qsTr("Account ID found and saved.");
                                            lookupStatus.color = Theme.success;
                                            Qt.callLater(wizard.focusStep);
                                        } else {
                                            lookupStatus.text = problem;
                                            lookupStatus.color = Theme.danger;
                                        }
                                    };
                                    request.open("GET", "https://psn.flipscreen.games/search.php?username=%1".arg(encodeURIComponent(username)));
                                    request.send();
                                }
                            }
                        }
                        Label {
                            id: lookupStatus
                            Layout.fillWidth: true
                            visible: text.length > 0
                            font.pixelSize: Theme.fontBody
                            wrapMode: Text.WordWrap
                        }
                        BodyText {
                            text: qsTr("Or enter the account ID yourself (base64, 12 characters).")
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.space3
                            EntryField {
                                id: accountIdField
                                Layout.fillWidth: true
                                placeholderText: qsTr("Account ID, for example AbCdEfGhIjk=")
                                echoMode: wizard.streamer ? TextInput.Password : TextInput.Normal
                                validator: RegularExpressionValidator { regularExpression: /^[A-Za-z0-9+\/]{0,11}=?$/ }
                                onSubmitted: if (saveAccountIdButton.enabled) saveAccountIdButton.clicked()
                            }
                            AppButton {
                                id: saveAccountIdButton
                                kind: "secondary"
                                text: qsTr("Use this ID")
                                enabled: /^[A-Za-z0-9+\/]{11}=$/.test(accountIdField.text.trim())
                                onClicked: {
                                    Chiaki.settings.psnAccountId = accountIdField.text.trim();
                                    Qt.callLater(wizard.focusStep);
                                }
                            }
                        }
                    }
                }

                // ---------------- PIN entry ----------------
                ColumnLayout {
                    visible: wizard.linkMode === "pin" && wizard.hasAccountId
                    Layout.fillWidth: true
                    spacing: Theme.space3

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: howCol.implicitHeight + 2 * Theme.space4
                        radius: Theme.radiusM
                        color: Theme.card
                        border.width: 1
                        border.color: Theme.cardBorder
                        ColumnLayout {
                            id: howCol
                            anchors {
                                left: parent.left
                                right: parent.right
                                top: parent.top
                                margins: Theme.space4
                            }
                            spacing: Theme.space2
                            Label {
                                Layout.fillWidth: true
                                text: linkPage.t.ps5 === false
                                      ? qsTr("On the PS4: Settings → Remote Play Connection Settings → Add Device. Enter the 8 digits shown there (the code expires after a few minutes).")
                                      : qsTr("On the PS5: Settings → System → Remote Play → Link device. Enter the 8 digits shown there (the code expires after a few minutes).")
                                font.pixelSize: Theme.fontLabel
                                color: Theme.text
                                wrapMode: Text.WordWrap
                            }
                            BodyText {
                                visible: wizard.broadcastTarget
                                text: qsTr("%1 searches the local network for the console that shows the code.").arg(wizard.capitalised(Chiaki.caps.deviceNoun))
                            }
                        }
                    }

                    DigitBoxes {
                        id: pinBoxes
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: Theme.space2
                        count: 8
                        masked: wizard.streamer
                        error: wizard.errorReason === "wrongPin"
                        enabled: !wizard.linking
                        onSubmitted: wizard.startPinLink()
                        onEdited: if (wizard.errorReason === "wrongPin" && !empty) { wizard.errorReason = ""; wizard.errorText = ""; }
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: Chiaki.lastInputFromController
                              ? qsTr("D-pad ↑/↓ changes a digit, ←/→ moves. Type or paste (%1+V) on a keyboard.").arg(Chiaki.caps.modifierLabel)
                              : qsTr("Type or paste (%1+V) the code. Backspace goes back.").arg(Chiaki.caps.modifierLabel)
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textDisabled
                    }

                    // error / info
                    RowLayout {
                        visible: wizard.errorText.length > 0 || wizard.infoText.length > 0
                        Layout.fillWidth: true
                        spacing: Theme.space2
                        Image {
                            Layout.preferredWidth: 22 * Theme.s
                            Layout.preferredHeight: 22 * Theme.s
                            Layout.alignment: Qt.AlignTop
                            sourceSize: Qt.size(width, height)
                            source: wizard.errorText.length ? "qrc:/icons/error.svg" : "qrc:/icons/info.svg"
                        }
                        Label {
                            Layout.fillWidth: true
                            text: wizard.errorText.length ? wizard.errorText : wizard.infoText
                            color: wizard.errorText.length ? Theme.danger : Theme.textSubtle
                            font.pixelSize: Theme.fontBody
                            wrapMode: Text.WordWrap
                        }
                    }

                    RowLayout {
                        Layout.topMargin: Theme.space2
                        spacing: Theme.space3
                        AppButton {
                            id: linkButton
                            visible: !wizard.linking
                            kind: "primary"
                            glyph: "confirm"
                            text: qsTr("Link")
                            enabled: pinBoxes.complete
                            onClicked: wizard.startPinLink()
                        }
                    }

                    C.CheckBox {
                        id: playAfterBox
                        text: qsTr("Start playing when linked")
                        checked: wizard.playAfter
                        enabled: !wizard.linking
                        onToggled: wizard.playAfter = checked
                    }

                    AppButton {
                        visible: !!linkPage.t.duid && wizard.signedIn && !wizard.linking
                        kind: "tertiary"
                        text: qsTr("Link via PlayStation Network instead (no code)")
                        onClicked: {
                            wizard.linkMode = "psn";
                            wizard.errorText = "";
                            wizard.errorReason = "";
                            Qt.callLater(wizard.focusStep);
                        }
                    }

                    Expander {
                        id: moreOptions
                        title: qsTr("More options")
                        expanded: wizard.errorReason === "passcode"

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Console login passcode (4 digits)")
                            font.pixelSize: Theme.fontLabel
                            color: Theme.text
                        }
                        BodyText {
                            text: qsTr("Only if the console asks for a passcode when you log in on it. This is not the 8-digit link code.")
                        }
                        DigitBoxes {
                            id: passcodeBoxes
                            count: 4
                            masked: true
                            error: wizard.errorReason === "passcode"
                            enabled: !wizard.linking
                            onSubmitted: wizard.startPinLink()
                            onEdited: if (wizard.errorReason === "passcode") { wizard.errorReason = ""; wizard.errorText = ""; }
                        }
                        AppButton {
                            visible: !passcodeBoxes.empty
                            kind: "tertiary"
                            text: qsTr("Clear passcode")
                            onClicked: passcodeBoxes.clear()
                        }

                        ColumnLayout {
                            visible: linkPage.t.ps5Known === false
                            Layout.fillWidth: true
                            spacing: Theme.space2
                            Label {
                                text: qsTr("Console")
                                font.pixelSize: Theme.fontLabel
                                color: Theme.text
                            }
                            SegmentedControl {
                                id: consoleTypeControl
                                model: [qsTr("PS5"), qsTr("PS4")]
                                currentIndex: linkPage.t.ps5 === false ? 1 : 0
                                onActivated: (i) => {
                                    const t = Object.assign({}, wizard.target);
                                    t.ps5 = i === 0;
                                    wizard.target = t;
                                }
                            }
                        }

                        ColumnLayout {
                            visible: linkPage.t.ps5 === false
                            Layout.fillWidth: true
                            spacing: Theme.space2
                            Label {
                                text: qsTr("PS4 system software")
                                font.pixelSize: Theme.fontLabel
                                color: Theme.text
                            }
                            SegmentedControl {
                                model: [qsTr("8.0 or newer"), qsTr("7.0 – 7.x"), qsTr("Older than 7.0")]
                                currentIndex: wizard.ps4Target === 900 ? 1 : (wizard.ps4Target === 800 ? 2 : 0)
                                onActivated: (i) => wizard.ps4Target = [1000, 900, 800][i]
                            }
                            BodyText {
                                visible: wizard.ps4Target === 800
                                text: qsTr("Older PS4 software links with your PSN online ID, which is saved when you sign in.")
                            }
                        }
                    }

                    Expander {
                        id: detailsExpander
                        visible: !wizard.streamer && wizard.logLines.length > 0 // the lines hold addresses
                        title: qsTr("Show details")

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: Math.min(logText.implicitHeight + 2 * Theme.space3, 240 * Theme.s)
                            radius: Theme.radiusS
                            color: Qt.rgba(0, 0, 0, 0.3)
                            clip: true
                            Flickable {
                                id: logFlick
                                anchors.fill: parent
                                anchors.margins: Theme.space3
                                contentHeight: logText.implicitHeight
                                boundsBehavior: Flickable.StopAtBounds
                                clip: true
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                                onContentHeightChanged: contentY = Math.max(0, contentHeight - height)
                                Label {
                                    id: logText
                                    width: logFlick.width
                                    text: wizard.logLines.join("\n")
                                    font.family: Theme.fontMono
                                    font.pixelSize: Theme.fontCaption
                                    color: Theme.textSubtle
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                        }
                    }
                }

                AppButton {
                    visible: !wizard.linking && !wizard.psnLinking
                    kind: "tertiary"
                    glyph: "back"
                    text: qsTr("Choose another console")
                    onClicked: wizard.goPick()
                }
                Item { Layout.preferredHeight: Theme.space6 }
            }

            // ============================================================ DONE
            SettingsPage {
                id: donePage
                maxContentWidth: 720 * Theme.s
                spacing: Theme.space4

                readonly property string phase: wizard.progress.phase || "idle"
                readonly property bool connecting: wizard.linkedPlayAfter && phase !== "idle" && phase !== "failed"

                Item { Layout.preferredHeight: Theme.space8 }
                Image {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 72 * Theme.s
                    Layout.preferredHeight: 72 * Theme.s
                    sourceSize: Qt.size(width, height)
                    source: "qrc:/icons/success.svg"
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("%1 %2 is ready").arg(wizard.consoleLabel(wizard.linkedPs5)).arg(wizard.linkedName)
                    font.pixelSize: Theme.fontHeadline
                    font.bold: true
                    color: Theme.text
                    wrapMode: Text.WordWrap
                }
                BodyText {
                    horizontalAlignment: Text.AlignHCenter
                    text: donePage.connecting
                          ? qsTr("The console is linked to %1. The stream starts by itself.").arg(Chiaki.caps.deviceNoun)
                          : qsTr("The console is linked to %1. You find it on the home screen from now on.").arg(Chiaki.caps.deviceNoun)
                }

                RowLayout {
                    visible: donePage.connecting
                    Layout.alignment: Qt.AlignHCenter
                    spacing: Theme.space2
                    Spinner { running: donePage.connecting }
                    Label {
                        color: Theme.textSubtle
                        font.pixelSize: Theme.fontBody
                        text: {
                            switch (donePage.phase) {
                            case "registering": return qsTr("Linking…");
                            case "registered":
                            case "starting": return qsTr("Starting the stream…");
                            case "waking": return qsTr("Waking the console…");
                            case "waitingForConsole":
                                return qsTr("Waiting for the console (%1 s)…").arg(wizard.progress.secondsLeft || 0);
                            default: return qsTr("Connecting through PlayStation Network…");
                            }
                        }
                    }
                }
                Label {
                    visible: wizard.linkedPlayAfter && donePage.phase === "failed"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: wizard.progress.error || qsTr("The stream could not be started.")
                    color: Theme.danger
                    font.pixelSize: Theme.fontBody
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: Theme.space4
                    spacing: Theme.space3
                    AppButton {
                        id: playNowButton
                        visible: !donePage.connecting
                        kind: "primary"
                        glyph: "confirm"
                        text: wizard.linkedPlayAfter && donePage.phase === "failed" ? qsTr("Try again") : qsTr("Play now")
                        onClicked: {
                            if (wizard.linkedPlayAfter && donePage.phase === "failed")
                                Chiaki.retryLastConnect();
                            else if (wizard.linkedHostId)
                                Chiaki.connectToHostId(wizard.linkedHostId);
                        }
                    }
                    AppButton {
                        visible: donePage.connecting
                        kind: "secondary"
                        text: qsTr("Cancel")
                        onClicked: Chiaki.cancelConnect()
                    }
                    AppButton {
                        id: doneBackButton
                        kind: "secondary"
                        glyph: "back"
                        text: qsTr("Back to consoles")
                        onClicked: wizard.finishClose()
                    }
                }
            }
        }
    }
}
