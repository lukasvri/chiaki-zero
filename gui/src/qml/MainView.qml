import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "ui"
import "ui/StreamProfiles.js" as StreamProfiles
import "ui/Privacy.js" as Privacy
import "ui/RouteText.js" as RouteText
import "controls" as C

// Home screen: header (app name + status, account, Add console, settings, quit), a compact row of
// chips (stream quality, network search, hidden consoles), a responsive console grid and a hint bar.
// Works with mouse, keyboard and controller:
//   cards:  arrows move, Enter/Cross = primary action, W/Triangle = wake, M/Menu/Square = more,
//           Del = hide/delete, Up from the first row goes to the toolbar rows.
//   always: PgUp/L1 = settings, PgDn/R1 = refresh PSN, F1/L3 = the newest notification's action,
//           F2/R3 = Add console, Esc/Circle = quit (from a header button: back to the consoles).
// The grid has max(1, floor(width / 360 px)) columns and stretches the cards to fill a row.
Pane {
    id: home
    padding: 0
    focusPolicy: Qt.NoFocus

    readonly property bool signedIn: Chiaki.psnSignedIn
    readonly property string onlineId: Privacy.onlineId(Chiaki.psnOnlineId, Chiaki.settings.streamerMode)
    // product name from the build (CHIAKI_APP_DISPLAY_NAME via Chiaki.caps), never hard-coded
    readonly property string appName: Chiaki.caps.appName || Qt.application.displayName
    readonly property int readyCount: {
        modelRevision; // ListModel.get() is not tracked: re-evaluate after every sync
        let n = 0;
        for (let i = 0; i < hostModel.count; ++i) {
            const h = hostModel.get(i);
            if (h.registered && (h.hostState === "ready" || h.psnOnly))
                n++;
        }
        return n;
    }
    property int modelRevision: 0
    property string focusedHostId: ""
    property bool syncing: false
    property bool firstActivation: true
    readonly property bool steamShortcutAvailable: typeof Chiaki.createSteamShortcut === "function" && Qt.platform.os !== "windows"
    readonly property var actionable: root.notifications ? root.notifications.latestActionable : null
    readonly property var currentHost: {
        modelRevision;
        return grid.currentIndex >= 0 && grid.currentIndex < hostModel.count ? hostModel.get(grid.currentIndex) : null;
    }

    background: Rectangle {
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.bgTop }
            GradientStop { position: 1.0; color: Theme.bgBottom }
        }
        DitheredBackground {}
    }

    // ---------------- model (Chiaki.hosts filtered to display == true, updated in place) ----------------
    ListModel {
        id: hostModel
    }

    function mapHost(h) {
        return {
            hostId: h.id || "",
            name: h.name || "",
            address: h.address || "",
            ps5: !!h.ps5,
            hostState: h.state || "unknown",
            app: h.app || "",
            discovered: !!h.discovered,
            manual: !!h.manual,
            registered: !!h.registered,
            psnOnly: !!h.psnOnly,
            duid: h.duid || "",
            mac: h.mac || "",
            canWake: !!h.canWake,
            canHide: !!h.canHide,
            canDelete: !!h.canDelete,
            consolePinSet: !!h.consolePinSet
        };
    }
    function sameHost(a, b) {
        for (const k in b) {
            if (a[k] !== b[k])
                return false;
        }
        return true;
    }
    function indexOfHost(id, from) {
        for (let i = from || 0; i < hostModel.count; ++i) {
            if (hostModel.get(i).hostId === id)
                return i;
        }
        return -1;
    }
    // Updates hostModel in place, so the grid keeps its delegates and the focused card (decision D4).
    function syncHosts() {
        const list = Chiaki.hosts || [];
        const out = [];
        for (let i = 0; i < list.length; ++i) {
            if (list[i].display)
                out.push(mapHost(list[i]));
        }
        syncing = true;
        for (let i = 0; i < out.length; ++i) {
            if (i < hostModel.count && hostModel.get(i).hostId === out[i].hostId) {
                if (!sameHost(hostModel.get(i), out[i]))
                    hostModel.set(i, out[i]);
                continue;
            }
            const j = indexOfHost(out[i].hostId, i + 1);
            if (j >= 0) {
                hostModel.move(j, i, 1);
                if (!sameHost(hostModel.get(i), out[i]))
                    hostModel.set(i, out[i]);
            } else {
                hostModel.insert(i, out[i]);
            }
        }
        while (hostModel.count > out.length)
            hostModel.remove(hostModel.count - 1);
        syncing = false;
        modelRevision++;

        // keep the focus on the same console
        const keep = focusedHostId ? indexOfHost(focusedHostId, 0) : -1;
        if (keep >= 0)
            grid.currentIndex = keep;
        else if (hostModel.count > 0 && (grid.currentIndex < 0 || grid.currentIndex >= hostModel.count))
            grid.currentIndex = 0;
        rememberFocusedHost();

        // the grid emptied while it had the focus: move it to the empty state
        if (hostModel.count === 0 && grid.activeFocus)
            focusDefault();
        else if (hostModel.count > 0 && emptyState.focusInside())
            grid.forceActiveFocus(Qt.TabFocusReason);
    }
    function rememberFocusedHost() {
        if (syncing)
            return;
        if (grid.currentIndex >= 0 && grid.currentIndex < hostModel.count)
            focusedHostId = hostModel.get(grid.currentIndex).hostId;
    }

    Connections {
        target: Chiaki
        function onHostsChanged() {
            home.syncHosts();
        }
    }

    // ---------------- actions ----------------
    function hostAt(index) {
        return index >= 0 && index < hostModel.count ? hostModel.get(index) : null;
    }
    function primaryAction(h) {
        if (!h)
            return;
        if (h.registered) {
            Chiaki.connectToHostId(h.hostId);
        } else {
            root.showAddConsole({
                startStep: "register",
                presetHostId: h.hostId,
                presetAddress: h.address,
                presetDuid: h.duid,
                presetPs5: h.ps5
            });
        }
    }
    function wakeAction(h) {
        if (!h)
            return;
        if (!h.canWake) {
            root.notify("info", qsTr("Can't wake %1").arg(h.name || qsTr("this console")),
                        h.registered ? qsTr("Wake-up works for a linked console in rest mode on this network.")
                                     : qsTr("Link the console first."), "");
            return;
        }
        Chiaki.wakeUpHostId(h.hostId);
    }
    function removeAction(h) {
        if (!h)
            return;
        if (h.canDelete) {
            const text = h.registered
                    ? qsTr("This removes the link to %1 from %2. To play on it again you have to link it again.").arg(h.name).arg(Chiaki.caps.deviceNoun)
                    : qsTr("This removes the saved address %1.").arg(Chiaki.settings.streamerMode ? qsTr("(hidden)") : h.address);
            root.showConfirmDialog(h.registered ? qsTr("Delete %1?").arg(h.name) : qsTr("Remove saved console?"), text,
                                   () => Chiaki.deleteHostId(h.hostId), null,
                                   { acceptText: qsTr("Delete"), rejectText: qsTr("Cancel"), danger: true });
        } else if (h.canHide) {
            root.showConfirmDialog(qsTr("Hide %1?").arg(h.name),
                                   qsTr("The console is no longer shown here. You can show it again in Settings › Consoles."),
                                   () => Chiaki.hideHostId(h.hostId), null,
                                   { acceptText: qsTr("Hide"), rejectText: qsTr("Cancel") });
        }
    }
    function openMenu(index, anchorItem) {
        const h = hostAt(index);
        if (!h)
            return;
        grid.currentIndex = index;
        cardMenu.host = h;
        cardMenu.routes = h.registered ? Chiaki.connectRoutes(h.hostId) : null;
        const anchor = anchorItem || (grid.currentItem ? grid.currentItem : grid);
        cardMenu.parent = anchor;
        cardMenu.x = anchorItem ? anchor.width - cardMenu.width : Math.round((anchor.width - cardMenu.width) / 2);
        cardMenu.y = anchorItem ? anchor.height + Theme.space1 : Math.round(anchor.height * 0.6);
        cardMenu.open();
    }
    function refreshPsn() {
        if (!home.signedIn) {
            root.notify("info", qsTr("Not signed in"),
                        qsTr("Sign in to PlayStation to see your consoles over the internet."), "signIn");
            return;
        }
        Chiaki.refreshPsnToken(true);
    }
    function confirmQuit() {
        root.showConfirmDialog(qsTr("Quit %1?").arg(home.appName), "", () => Qt.quit(), null,
                               { acceptText: qsTr("Quit"), rejectText: qsTr("Cancel") });
    }
    function runNotificationAction() {
        if (home.actionable && root.notifications) {
            root.notifications.trigger(home.actionable.uid);
            return true;
        }
        return false;
    }

    // ---------------- focus ----------------
    readonly property var headerItems: [accountButton, addButton, settingsButton, quitButton]
    readonly property var toolbarItems: [qualityButton, discoveryButton, hiddenButton]

    function focusDefault() {
        if (hostModel.count > 0) {
            if (grid.currentIndex < 0)
                grid.currentIndex = 0;
            grid.forceActiveFocus(Qt.TabFocusReason);
        } else {
            emptyState.focusFirst();
        }
    }
    function focusRow(items, index) {
        const shown = items.filter((it) => it && it.visible && it.enabled);
        if (shown.length === 0)
            return false;
        shown[Math.max(0, Math.min(index, shown.length - 1))].forceActiveFocus(Qt.TabFocusReason);
        return true;
    }
    function stepInRow(items, item, dir) {
        const shown = items.filter((it) => it && it.visible && it.enabled);
        const i = shown.indexOf(item);
        if (i < 0)
            return;
        const j = i + dir;
        if (j >= 0 && j < shown.length)
            shown[j].forceActiveFocus(Qt.TabFocusReason);
    }
    function focusToolbar() {
        if (!focusRow(toolbarItems, 0))
            focusRow(headerItems, 1);
    }
    function focusBelowToolbar() {
        focusDefault();
    }

    StackView.onActivated: {
        syncHosts();
        if (firstActivation) {
            firstActivation = false;
            if (!Chiaki.autoConnect && !Chiaki.window.directStream && root.maybeShowOnboarding())
                return;
        }
        focusDefault();
    }
    Component.onCompleted: syncHosts()

    Keys.onPressed: (event) => {
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier))
            return;
        switch (event.key) {
        case Qt.Key_PageUp:
            root.showSettings("stream");
            break;
        case Qt.Key_PageDown:
            home.refreshPsn();
            break;
        case Qt.Key_F1:
            if (!home.runNotificationAction())
                root.showSettings("account");
            break;
        case Qt.Key_F2:
            if (root.notifications && root.notifications.latestActionable && root.notifications.count > 0)
                root.notifications.dismiss(root.notifications.latestActionable.uid);
            else
                root.showAddConsole({ startStep: "pick" });
            break;
        case Qt.Key_Escape:
            home.confirmQuit();
            break;
        default:
            return;
        }
        event.accepted = true;
    }

    // ---------------- header ----------------
    RowLayout {
        id: header
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            topMargin: Theme.space6
            leftMargin: Theme.space8 + Theme.space2
            rightMargin: Theme.space8
        }
        spacing: Theme.space3

        Image {
            Layout.preferredWidth: Math.round(44 * Theme.s)
            Layout.preferredHeight: Layout.preferredWidth
            source: "qrc:/icons/chiaking-logo-white.svg"
            sourceSize: Qt.size(Math.round(88 * Theme.s), Math.round(88 * Theme.s))
            fillMode: Image.PreserveAspectFit
        }

        ColumnLayout {
            spacing: Theme.space1 / 2
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: home.appName
                font.pixelSize: Theme.fontTitleLarge
                font.weight: Theme.weightSemibold
                font.letterSpacing: Theme.trackingHeadline
                color: Theme.text
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space2
                // status dot: green while a console is ready to play
                Rectangle {
                    Layout.alignment: Qt.AlignVCenter
                    Layout.preferredWidth: Math.round(8 * Theme.s)
                    Layout.preferredHeight: Layout.preferredWidth
                    radius: width / 2
                    color: home.readyCount > 0 ? Theme.success : Theme.textMuted
                }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    color: Theme.textSubtle
                    font.pixelSize: Theme.fontSmall
                    text: {
                        const parts = [];
                        if (home.signedIn)
                            parts.push(home.onlineId ? qsTr("Signed in as %1").arg(home.onlineId) : qsTr("Signed in to PlayStation"));
                        else
                            parts.push(qsTr("Not signed in"));
                        if (hostModel.count === 0)
                            parts.push(qsTr("no consoles yet"));
                        else if (home.readyCount === 1)
                            parts.push(qsTr("1 console ready"));
                        else
                            parts.push(qsTr("%1 consoles ready").arg(home.readyCount));
                        return parts.join("  ·  ");
                    }
                }
            }
        }

        AppButton {
            id: accountButton
            kind: "secondary"
            icon.source: "qrc:/icons/account.svg"
            text: home.signedIn ? (home.onlineId || qsTr("Signed in")) : qsTr("Sign in")
            Layout.maximumWidth: Math.round(260 * Theme.s)
            onClicked: root.showSettings("account")
            Keys.onLeftPressed: home.stepInRow(home.headerItems, accountButton, -1)
            Keys.onRightPressed: home.stepInRow(home.headerItems, accountButton, 1)
            Keys.onUpPressed: {}
            Keys.onDownPressed: home.focusToolbar()
            Keys.onEscapePressed: home.focusDefault()
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("PlayStation account")
        }

        AppButton {
            id: addButton
            kind: "primary"
            icon.source: "qrc:/icons/plus.svg"
            text: qsTr("Add console")
            onClicked: root.showAddConsole({ startStep: "pick" })
            Keys.onLeftPressed: home.stepInRow(home.headerItems, addButton, -1)
            Keys.onRightPressed: home.stepInRow(home.headerItems, addButton, 1)
            Keys.onUpPressed: {}
            Keys.onDownPressed: home.focusToolbar()
            Keys.onEscapePressed: home.focusDefault()
        }

        // icon actions (in the focus chain, unlike IconButton, so keyboard and controller reach them)
        AppButton {
            id: settingsButton
            kind: "tertiary"
            icon.source: "qrc:/icons/settings-20px.svg"
            text: Theme.tv ? qsTr("Settings") : ""
            Layout.preferredWidth: Theme.tv ? implicitWidth : Theme.controlHeight + Theme.space2
            Accessible.name: qsTr("Settings")
            onClicked: root.showSettings("stream")
            Keys.onLeftPressed: home.stepInRow(home.headerItems, settingsButton, -1)
            Keys.onRightPressed: home.stepInRow(home.headerItems, settingsButton, 1)
            Keys.onUpPressed: {}
            Keys.onDownPressed: home.focusToolbar()
            Keys.onEscapePressed: home.focusDefault()
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("Settings (PgUp)")
        }

        AppButton {
            id: quitButton
            kind: "tertiary"
            icon.source: "qrc:/icons/close.svg"
            text: ""
            Layout.preferredWidth: Theme.controlHeight + Theme.space2
            Accessible.name: qsTr("Quit")
            // same confirmation as Esc / Circle (a click on the corner should not end the app at once)
            onClicked: home.confirmQuit()
            Keys.onLeftPressed: home.stepInRow(home.headerItems, quitButton, -1)
            Keys.onRightPressed: {}
            Keys.onUpPressed: {}
            Keys.onDownPressed: home.focusToolbar()
            Keys.onEscapePressed: home.focusDefault()
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("Quit")
        }
    }

    // ---------------- quality + discovery row (compact chips) ----------------
    RowLayout {
        id: toolbar
        anchors {
            top: header.bottom
            left: parent.left
            right: parent.right
            topMargin: Theme.space5
            leftMargin: Theme.space8
            rightMargin: Theme.space8
        }
        spacing: Theme.space2

        // Stream quality for both places; the line of the place the last stream used is bold.
        AppButton {
            id: qualityButton
            readonly property string boldPlace: Chiaki.settings.lastLocation === "home" ? "home" : "away"
            readonly property string homeLine: qsTr("Home: %1").arg(StreamProfiles.summary(Chiaki.settings, "home"))
            readonly property string awayLine: qsTr("Away: %1").arg(StreamProfiles.summary(Chiaki.settings, "away"))
            kind: "secondary"
            icon.source: "qrc:/icons/stream.svg"
            text: homeLine + "\n" + awayLine
            topPadding: Theme.space1
            bottomPadding: Theme.space1
            Accessible.name: homeLine + ", " + awayLine
            contentItem: RowLayout {
                spacing: Theme.space2
                Icon {
                    Layout.alignment: Qt.AlignVCenter
                    source: "qrc:/icons/stream.svg"
                    size: Theme.iconM
                    color: qualityButton.foregroundColor
                }
                ColumnLayout {
                    spacing: 0
                    Label {
                        text: qualityButton.homeLine
                        font.pixelSize: Theme.fontSmall
                        font.weight: qualityButton.boldPlace === "home" ? Theme.weightSemibold : Theme.weightRegular
                        color: qualityButton.boldPlace === "home" ? Theme.text : Theme.textSubtle
                    }
                    Label {
                        text: qualityButton.awayLine
                        font.pixelSize: Theme.fontSmall
                        font.weight: qualityButton.boldPlace === "away" ? Theme.weightSemibold : Theme.weightRegular
                        color: qualityButton.boldPlace === "away" ? Theme.text : Theme.textSubtle
                    }
                }
            }
            onClicked: root.showSettings("stream", { editLocation: boldPlace })
            Keys.onLeftPressed: {}
            Keys.onRightPressed: home.stepInRow(home.toolbarItems, qualityButton, 1)
            Keys.onUpPressed: home.focusRow(home.headerItems, 1)
            Keys.onDownPressed: home.focusBelowToolbar()
            Keys.onEscapePressed: home.focusDefault()
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("Home: %1").arg(StreamProfiles.explain(Chiaki.settings, "home")) + "\n"
                          + qsTr("Away: %1").arg(StreamProfiles.explain(Chiaki.settings, "away"))
        }

        Item { Layout.preferredWidth: Theme.space2 }

        // network search status: a chip with a live spinner while searching
        Chip {
            id: discoveryChip
            Layout.alignment: Qt.AlignVCenter
            tone: Chiaki.discoveryActive ? Theme.accent : Theme.textMuted
            dot: !Chiaki.discoveryActive
            strong: false
            pixelSize: Theme.fontSmall
            text: Chiaki.discoveryActive ? qsTr("Searching the local network…")
                                         : (Chiaki.discoveryEnabled ? qsTr("Search paused") : qsTr("Automatic search is off"))
        }
        Spinner {
            Layout.alignment: Qt.AlignVCenter
            size: Math.round(20 * Theme.s)
            running: Chiaki.discoveryActive
            visible: running
        }

        AppButton {
            id: discoveryButton
            kind: "tertiary"
            text: Chiaki.discoveryEnabled ? qsTr("Turn off") : qsTr("Turn on")
            onClicked: Chiaki.discoveryEnabled = !Chiaki.discoveryEnabled
            Keys.onLeftPressed: home.stepInRow(home.toolbarItems, discoveryButton, -1)
            Keys.onRightPressed: home.stepInRow(home.toolbarItems, discoveryButton, 1)
            Keys.onUpPressed: home.focusRow(home.headerItems, 1)
            Keys.onDownPressed: home.focusBelowToolbar()
            Keys.onEscapePressed: home.focusDefault()
            ToolTip.visible: hovered
            ToolTip.delay: 600
            ToolTip.text: qsTr("Look for consoles on this network automatically")
        }

        Item { Layout.fillWidth: true }

        AppButton {
            id: hiddenButton
            kind: "tertiary"
            visible: Chiaki.hiddenHostCount > 0
            text: Chiaki.hiddenHostCount === 1 ? qsTr("1 hidden console – show")
                                               : qsTr("%1 hidden consoles – show").arg(Chiaki.hiddenHostCount)
            onClicked: root.showSettings("consoles")
            Keys.onLeftPressed: home.stepInRow(home.toolbarItems, hiddenButton, -1)
            Keys.onRightPressed: {}
            Keys.onUpPressed: home.focusRow(home.headerItems, 1)
            Keys.onDownPressed: home.focusBelowToolbar()
            Keys.onEscapePressed: home.focusDefault()
        }
    }

    Label {
        id: sectionLabel
        anchors {
            top: toolbar.bottom
            left: parent.left
            topMargin: Theme.space6
            leftMargin: Theme.space8 + Theme.space1
        }
        visible: hostModel.count > 0
        text: hostModel.count === 1 ? qsTr("CONSOLE") : qsTr("CONSOLES · %1").arg(hostModel.count)
        font.pixelSize: Theme.fontCaption
        font.letterSpacing: Theme.trackingOverline * 2
        font.weight: Theme.weightSemibold
        color: Theme.textMuted
    }

    // ---------------- console grid (responsive: columns from the width, cards stretch) ----------------
    GridView {
        id: grid
        readonly property real gap: Math.round(20 * Theme.s)
        readonly property real minCell: Math.round(360 * Theme.s)
        readonly property int columns: Math.max(1, Math.floor(width / minCell))
        // a lone card on a wide window does not grow without limit
        readonly property real cardWidth: Math.min(cellWidth - gap, Math.round(640 * Theme.s))
        readonly property real cardHeight: Math.round(244 * Theme.s)

        anchors {
            top: sectionLabel.bottom
            left: parent.left
            right: parent.right
            bottom: hintBar.top
            topMargin: Theme.space3
            leftMargin: Theme.space8 - 4
            rightMargin: Theme.space8 - 4
            bottomMargin: Theme.space3
        }
        visible: hostModel.count > 0
        clip: true
        cellWidth: Math.floor(width / columns)
        cellHeight: cardHeight + gap
        model: hostModel
        keyNavigationWraps: false
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false
        currentIndex: -1
        onCurrentIndexChanged: home.rememberFocusedHost()
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        Keys.onUpPressed: (event) => {
            if (currentIndex < columns)
                home.focusToolbar();
            else
                moveCurrentIndexUp();
        }
        Keys.onDownPressed: {
            if (currentIndex + columns < count)
                moveCurrentIndexDown();
            else if (Math.floor(currentIndex / columns) < Math.floor((count - 1) / columns))
                currentIndex = count - 1; // partial last row
        }
        Keys.onLeftPressed: {
            if (currentIndex > 0)
                moveCurrentIndexLeft();
        }
        Keys.onRightPressed: {
            if (currentIndex < count - 1)
                moveCurrentIndexRight();
        }
        Keys.onPressed: (event) => {
            if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier))
                return;
            const h = home.hostAt(currentIndex);
            switch (event.key) {
            case Qt.Key_Return:
            case Qt.Key_Enter:
                home.primaryAction(h);
                break;
            case Qt.Key_Yes:
            case Qt.Key_W:
                home.wakeAction(h);
                break;
            case Qt.Key_No:
            case Qt.Key_Menu:
            case Qt.Key_M:
            case Qt.Key_Space:
                home.openMenu(currentIndex, null);
                break;
            case Qt.Key_Delete:
                home.removeAction(h);
                break;
            default:
                return;
            }
            event.accepted = true;
        }

        delegate: Item {
            id: cell
            required property int index
            required property string hostId
            required property string name
            required property string address
            required property bool ps5
            required property string hostState
            required property string app
            required property bool discovered
            required property bool manual
            required property bool registered
            required property bool psnOnly
            required property string duid
            required property bool canWake
            required property bool consolePinSet

            width: grid.cellWidth
            height: grid.cellHeight

            ConsoleCard {
                x: Math.max(4, Math.round((grid.cellWidth - grid.cardWidth) / 2))
                y: 4
                width: grid.cardWidth
                height: grid.cardHeight
                hostId: cell.hostId
                name: cell.name
                address: cell.address
                ps5: cell.ps5
                hostState: cell.hostState
                app: cell.app
                discovered: cell.discovered
                manual: cell.manual
                registered: cell.registered
                psnOnly: cell.psnOnly
                duid: cell.duid
                canWake: cell.canWake
                consolePinSet: cell.consolePinSet
                focused: grid.activeFocus && grid.currentIndex === cell.index && !cardMenu.visible
                onSelected: {
                    grid.currentIndex = cell.index;
                    grid.forceActiveFocus(Qt.MouseFocusReason);
                }
                onPrimaryRequested: {
                    grid.currentIndex = cell.index;
                    grid.forceActiveFocus(Qt.MouseFocusReason);
                    home.primaryAction(home.hostAt(cell.index));
                }
                onMenuRequested: (anchorItem) => home.openMenu(cell.index, anchorItem)
            }
        }
    }

    // ---------------- empty state ----------------
    Item {
        id: emptyState
        anchors {
            top: toolbar.bottom
            left: parent.left
            right: parent.right
            bottom: hintBar.top
        }
        visible: hostModel.count === 0

        readonly property var buttons: [signInButton, emptyAddButton]
        function focusFirst() {
            if (!home.focusRow(buttons, 0))
                home.focusRow(home.headerItems, 1);
        }
        function focusInside() {
            return signInButton.activeFocus || emptyAddButton.activeFocus;
        }

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * Theme.space8, Math.round(560 * Theme.s))
            spacing: Theme.space4

            Image {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Math.round(220 * Theme.s)
                Layout.preferredHeight: Math.round(140 * Theme.s)
                source: "image://svg/console-ps5#light_standby"
                sourceSize: Qt.size(Math.round(440 * Theme.s), Math.round(280 * Theme.s))
                fillMode: Image.PreserveAspectFit
                opacity: 0.45
            }
            // While the network search runs: spinner + "Looking for consoles…"; otherwise "No consoles yet".
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: Theme.space3
                Spinner {
                    Layout.alignment: Qt.AlignVCenter
                    size: Math.round(28 * Theme.s)
                    running: emptyState.visible && Chiaki.discoveryActive
                    visible: running
                }
                Label {
                    Layout.alignment: Qt.AlignVCenter
                    text: Chiaki.discoveryActive ? qsTr("Looking for consoles on your network…") : qsTr("No consoles yet")
                    font.pixelSize: Chiaki.discoveryActive ? Theme.fontTitleLarge : Theme.fontHeadline
                    font.weight: Theme.weightSemibold
                    font.letterSpacing: Theme.trackingHeadline
                    color: Theme.text
                }
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.textSubtle
                font.pixelSize: Theme.fontBody
                text: home.signedIn
                      ? qsTr("Turn on your PS5 or put it in rest mode. Consoles on your PlayStation account and on this network show up here, or add one by its IP address.")
                      : qsTr("Sign in to PlayStation to find your PS5 and link it without a PIN, or add a console on this network with a PIN from its Remote Play settings.")
            }
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: Theme.space2
                spacing: Theme.space3

                AppButton {
                    id: signInButton
                    visible: !home.signedIn
                    kind: "primary"
                    large: true
                    icon.source: "qrc:/icons/account.svg"
                    text: qsTr("Sign in to PlayStation")
                    glyph: activeFocus ? "confirm" : ""
                    onClicked: root.showSignIn("settings")
                    Keys.onLeftPressed: {}
                    Keys.onRightPressed: home.stepInRow(emptyState.buttons, signInButton, 1)
                    Keys.onUpPressed: home.focusToolbar()
                    Keys.onDownPressed: {}
                }
                AppButton {
                    id: emptyAddButton
                    kind: home.signedIn ? "primary" : "secondary"
                    large: true
                    icon.source: "qrc:/icons/plus.svg"
                    text: qsTr("Add console")
                    glyph: activeFocus ? "confirm" : ""
                    onClicked: root.showAddConsole({ startStep: "pick" })
                    Keys.onLeftPressed: home.stepInRow(emptyState.buttons, emptyAddButton, -1)
                    Keys.onRightPressed: {}
                    Keys.onUpPressed: home.focusToolbar()
                    Keys.onDownPressed: {}
                }
            }
        }
    }

    // ---------------- card menu ----------------
    AppMenu {
        id: cardMenu
        property var host: null
        property var routes: null // Chiaki.connectRoutes() of host, read when the menu opens
        readonly property bool hasHost: host !== null
        modal: true

        onClosed: {
            if (home.StackView.status === StackView.Active && !root.dialogOpen())
                home.focusDefault();
        }

        // heading: the console name
        AppMenuItem {
            text: cardMenu.hasHost ? cardMenu.host.name : ""
            enabled: false
            font.weight: Theme.weightSemibold
        }
        AppMenuSeparator {}
        AppMenuItem {
            text: cardMenu.hasHost && cardMenu.host.registered
                  ? (cardMenu.host.hostState === "standby" && cardMenu.host.canWake ? qsTr("Wake and play") : qsTr("Play"))
                  : qsTr("Link this console…")
            onTriggered: home.primaryAction(cardMenu.host)
        }
        AppMenuItem {
            text: RouteText.psnText(cardMenu.routes)
            readonly property bool shown: text !== ""
            visible: shown
            enabled: shown // else the arrow keys stop on the hidden row
            height: shown ? implicitHeight : 0
            onTriggered: {
                if (cardMenu.routes.psn === "signIn")
                    root.showSignIn("settings");
                else
                    Chiaki.connectToHostVia(cardMenu.host.hostId, "psn");
            }
        }
        AppMenuItem {
            text: RouteText.addressText(cardMenu.routes)
            readonly property bool shown: text !== ""
            visible: shown
            enabled: shown // else the arrow keys stop on the hidden row
            height: shown ? implicitHeight : 0
            onTriggered: Chiaki.connectToHostVia(cardMenu.host.hostId, "address")
        }
        AppMenuItem {
            text: RouteText.tailscaleText(cardMenu.routes)
            readonly property bool shown: text !== ""
            visible: shown
            enabled: shown // else the arrow keys stop on the hidden row
            height: shown ? implicitHeight : 0
            onTriggered: {
                if (cardMenu.routes.tailscale === "off")
                    Chiaki.openTailscale();
                else
                    root.showAddConsole({ startStep: "pick", initialFocus: "ip" });
            }
        }
        AppMenuItem {
            readonly property bool shown: cardMenu.hasHost && cardMenu.host.canWake
            visible: shown
            enabled: shown // else the arrow keys stop on the hidden row
            height: shown ? implicitHeight : 0
            text: qsTr("Wake up")
            onTriggered: home.wakeAction(cardMenu.host)
        }
        AppMenuItem {
            readonly property bool shown: cardMenu.hasHost && cardMenu.host.registered
            visible: shown
            enabled: shown // else the arrow keys stop on the hidden row
            height: shown ? implicitHeight : 0
            text: cardMenu.hasHost && cardMenu.host.consolePinSet ? qsTr("Change login passcode…") : qsTr("Login passcode…")
            onTriggered: root.showConsolePin(cardMenu.host.hostId)
        }
        AppMenuItem {
            text: qsTr("Stream settings…")
            onTriggered: root.showSettings("stream")
        }
        AppMenuItem {
            readonly property bool shown: home.steamShortcutAvailable
            visible: shown
            enabled: shown // else the arrow keys stop on the hidden row
            height: shown ? implicitHeight : 0
            text: qsTr("Create Steam shortcut…")
            onTriggered: root.showSteamShortcutDialog(false)
        }
        AppMenuSeparator {
            visible: cardMenu.hasHost && (cardMenu.host.canHide || cardMenu.host.canDelete)
            height: visible ? implicitHeight : 0
        }
        AppMenuItem {
            readonly property bool shown: cardMenu.hasHost && cardMenu.host.canHide && !cardMenu.host.canDelete
            visible: shown
            enabled: shown // else the arrow keys stop on the hidden row
            height: shown ? implicitHeight : 0
            text: qsTr("Hide console…")
            onTriggered: home.removeAction(cardMenu.host)
        }
        AppMenuItem {
            readonly property bool shown: cardMenu.hasHost && cardMenu.host.canDelete
            visible: shown
            enabled: shown // else the arrow keys stop on the hidden row
            height: shown ? implicitHeight : 0
            danger: true
            text: cardMenu.hasHost && cardMenu.host.registered ? qsTr("Delete console…") : qsTr("Remove saved address…")
            onTriggered: home.removeAction(cardMenu.host)
        }
    }

    // ---------------- hints ----------------
    HintBar {
        id: hintBar
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        leftText: home.appName + " " + (Chiaki.caps.version || Qt.application.version)
        hints: {
            const h = home.currentHost;
            const onGrid = grid.activeFocus && h !== null;
            const list = [];
            if (onGrid) {
                const primary = !h.registered ? qsTr("Link")
                              : (h.hostState === "standby" && h.canWake ? qsTr("Wake and play") : qsTr("Play"));
                list.push({ action: "confirm", label: primary, trigger: () => home.primaryAction(home.currentHost) });
                list.push({ action: "alt2", keyText: "W", label: qsTr("Wake"), visible: h.canWake,
                            trigger: () => home.wakeAction(home.currentHost) });
                list.push({ action: "alt", keyText: "M", label: qsTr("More"),
                            trigger: () => home.openMenu(grid.currentIndex, null) });
            } else {
                list.push({ action: "confirm", label: qsTr("Select") });
            }
            if (home.actionable)
                list.push({ action: "l3", label: home.actionable.label, trigger: () => home.runNotificationAction() });
            list.push({ action: "l1", label: qsTr("Settings"), trigger: () => root.showSettings("stream") });
            list.push({ action: "r1", label: qsTr("Refresh PSN"), visible: home.signedIn, trigger: () => home.refreshPsn() });
            if (home.actionable)
                list.push({ action: "r3", label: qsTr("Dismiss"), trigger: () => root.notifications.dismiss(home.actionable.uid) });
            else
                list.push({ action: "r3", label: qsTr("Add console"), trigger: () => root.showAddConsole({ startStep: "pick" }) });
            list.push({ action: "back", label: onGrid || hostModel.count === 0 ? qsTr("Quit") : qsTr("Consoles"),
                        trigger: () => home.confirmQuit() });
            return list;
        }
    }
}
