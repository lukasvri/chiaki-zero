import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "../ui"
import "../ui/Privacy.js" as Privacy
import "../controls" as C

// Settings > PlayStation Network: sign-in status, the consoles on the account, what signing in is good
// for, and streamer mode. The account ID is under "advanced".
SettingsPage {
    id: page
    property Item shell: null

    readonly property bool signedIn: Chiaki.psnSignedIn
    readonly property string accountId: Chiaki.settings.psnAccountId || ""
    readonly property bool streamer: Chiaki.settings.streamerMode
    readonly property string onlineId: Privacy.onlineId(Chiaki.psnOnlineId, streamer)
    property date now: new Date()

    function parseExpiry(text) {
        // Stored as "yyyy-MM-dd HH:mm:ss t" (local time)
        const m = /^(\d{4})-(\d{2})-(\d{2}) (\d{2}):(\d{2}):(\d{2})/.exec(text || "");
        if (!m)
            return null;
        return new Date(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6]);
    }
    function relativeTime(d) {
        if (!d || isNaN(d.getTime()))
            return "";
        const secs = Math.max(0, Math.round((now.getTime() - d.getTime()) / 1000));
        if (secs < 60)
            return qsTr("just now");
        const mins = Math.round(secs / 60);
        if (mins < 60)
            return qsTr("%n minute(s) ago", "", mins);
        const hours = Math.round(mins / 60);
        if (hours < 24)
            return qsTr("%n hour(s) ago", "", hours);
        return Qt.formatDateTime(d, Qt.locale().dateTimeFormat(Locale.ShortFormat));
    }

    readonly property string expiryText: {
        if (!signedIn)
            return "";
        const d = parseExpiry(Chiaki.settings.psnAuthTokenExpiry);
        if (!d)
            return qsTr("The sign-in renews itself when needed.");
        if (d.getTime() <= now.getTime())
            return qsTr("The sign-in renews itself the next time it is used.");
        return qsTr("The sign-in renews itself (current access valid until %1).")
               .arg(Qt.formatTime(d, Qt.locale().timeFormat(Locale.ShortFormat)));
    }
    readonly property string devicesText: {
        if (!signedIn)
            return "";
        if (Chiaki.psnDevicesLoading)
            return qsTr("Updating the console list…");
        const d = Chiaki.psnDevicesUpdatedAt;
        const rel = relativeTime(d);
        return rel.length ? qsTr("Console list updated %1.").arg(rel) : qsTr("The console list has not been loaded yet.");
    }

    Timer {
        interval: 30000
        repeat: true
        running: page.visible
        triggeredOnStart: true
        onTriggered: page.now = new Date()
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

    component Spinner: BusyIndicator {
        implicitWidth: 22 * Theme.s
        implicitHeight: 22 * Theme.s
        padding: 0
        Material.accent: Theme.accent
    }

    // ---------------- status ----------------
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: statusCol.implicitHeight + 2 * Theme.space6
        radius: Theme.radiusM
        color: Theme.card
        border.width: 1
        border.color: Theme.cardBorder

        ColumnLayout {
            id: statusCol
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                margins: Theme.space6
            }
            spacing: Theme.space4

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space4

                Rectangle {
                    implicitWidth: 64 * Theme.s
                    implicitHeight: implicitWidth
                    radius: width / 2
                    color: page.signedIn ? Theme.accent : Qt.rgba(1, 1, 1, 0.08)
                    border.width: page.signedIn ? 0 : 1
                    border.color: Theme.cardBorder
                    Label {
                        visible: page.signedIn
                        anchors.centerIn: parent
                        text: page.onlineId.length ? page.onlineId.charAt(0).toUpperCase() : "✓"
                        font.pixelSize: Theme.fontHeadline
                        font.bold: true
                        color: Theme.text
                    }
                    Image {
                        visible: !page.signedIn
                        anchors.centerIn: parent
                        width: 32 * Theme.s
                        height: width
                        sourceSize: Qt.size(width, height)
                        source: "qrc:/icons/account.svg"
                        opacity: 0.7
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: {
                            if (!page.signedIn)
                                return qsTr("Not signed in");
                            if (page.onlineId.length)
                                return page.onlineId;
                            return page.streamer ? qsTr("Signed in (name hidden)") : qsTr("Signed in");
                        }
                        font.pixelSize: Theme.fontTitle
                        font.bold: true
                        color: Theme.text
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: page.signedIn
                              ? qsTr("Signed in to PlayStation Network")
                              : (page.accountId.length
                                 ? qsTr("Your sign-in has ended. An account ID is still saved, so linking with a code works; sign in again to play over the internet.")
                                 : qsTr("Sign in to play over the internet, wake the console from anywhere and link a PS5 without a code."))
                        font.pixelSize: Theme.fontBody
                        color: page.signedIn ? Theme.success : Theme.textSubtle
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: page.expiryText
                        font.pixelSize: Theme.fontSmall
                        color: Theme.textSubtle
                        wrapMode: Text.WordWrap
                    }
                    RowLayout {
                        visible: page.devicesText.length > 0
                        spacing: Theme.space2
                        Spinner {
                            visible: Chiaki.psnDevicesLoading
                            running: visible
                            implicitWidth: 14 * Theme.s
                            implicitHeight: 14 * Theme.s
                        }
                        Label {
                            text: page.devicesText
                            font.pixelSize: Theme.fontSmall
                            color: Theme.textSubtle
                        }
                    }
                }
            }

            ButtonRow {
                AppButton {
                    id: signInButton
                    kind: page.signedIn ? "secondary" : "primary"
                    glyph: page.signedIn ? "" : "confirm"
                    text: page.signedIn ? qsTr("Sign in again") : qsTr("Sign in")
                    onClicked: root.showSignIn("settings")
                }
                AppButton {
                    visible: page.signedIn
                    kind: "secondary"
                    text: qsTr("Refresh console list")
                    enabled: !Chiaki.psnDevicesLoading
                    onClicked: Chiaki.refreshPsnDevices()
                }
                AppButton {
                    visible: page.signedIn || page.accountId.length > 0
                    kind: "danger"
                    text: qsTr("Sign out")
                    onClicked: root.showConfirmDialog(
                                   qsTr("Sign out of PlayStation Network?"),
                                   qsTr("Playing over the internet and linking without a code stop working until you sign in again.\nLinked consoles stay linked and still work on this network."),
                                   () => {
                                       Chiaki.psnSignOut();
                                       Qt.callLater(() => signInButton.forceActiveFocus(Qt.TabFocusReason));
                                   })
                }
                Item { Layout.fillWidth: true }
            }
        }
    }

    // ---------------- consoles on the account ----------------
    SettingCard {
        visible: page.signedIn
        title: qsTr("Consoles on your account")

        Repeater {
            model: page.signedIn ? (Chiaki.psnDevices || []) : []
            delegate: Rectangle {
                id: devRow
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: devLayout.implicitHeight + 2 * Theme.space3
                radius: Theme.radiusS
                color: devRow.activeFocus || devHover.hovered ? Qt.rgba(1, 1, 1, 0.03) : "transparent"
                HoverHandler { id: devHover }

                readonly property bool rpOn: modelData.remotePlayEnabled !== false

                RowLayout {
                    id: devLayout
                    anchors {
                        left: parent.left
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                        leftMargin: Theme.space3
                        rightMargin: Theme.space3
                    }
                    spacing: Theme.space4
                    Image {
                        Layout.preferredWidth: 56 * Theme.s
                        Layout.preferredHeight: 22 * Theme.s
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: width * 2
                        source: devRow.modelData.ps5 === false ? "qrc:/icons/console-ps4.svg" : "qrc:/icons/console-ps5.svg"
                        opacity: devRow.rpOn ? 0.95 : 0.45
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: devRow.modelData.name
                            font.pixelSize: Theme.fontLabel
                            color: Theme.text
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: {
                                if (!devRow.rpOn)
                                    return qsTr("Remote Play is off. Turn it on on the console: Settings → System → Remote Play.");
                                if (devRow.modelData.registered)
                                    return devRow.modelData.onLan ? qsTr("Linked · on this network") : qsTr("Linked · playable over the internet");
                                return qsTr("Not linked to %1 yet").arg(Chiaki.caps.deviceNoun);
                            }
                            font.pixelSize: Theme.fontSmall
                            color: devRow.rpOn ? (devRow.modelData.registered ? Theme.success : Theme.textSubtle) : Theme.warning
                            wrapMode: Text.WordWrap
                        }
                    }
                    AppButton {
                        visible: devRow.rpOn && !devRow.modelData.registered
                        kind: "secondary"
                        text: qsTr("Link")
                        onClicked: root.showAddConsole({ startStep: "register", presetDuid: devRow.modelData.duid,
                                                         presetHostId: devRow.modelData.hostId || "" })
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            visible: page.signedIn && (Chiaki.psnDevices || []).length === 0
            text: Chiaki.psnDevicesLoading ? qsTr("Getting the consoles on your account…")
                                           : qsTr("No PS5 found on your account. Choose Refresh console list after turning the console on.")
            font.pixelSize: Theme.fontBody
            color: Theme.textSubtle
            wrapMode: Text.WordWrap
        }
    }

    // ---------------- what you get ----------------
    SettingCard {
        title: qsTr("What sign-in gives you")
        // Onboarding text: only while not signed in
        visible: !page.signedIn

        Repeater {
            model: [
                { icon: "network", title: qsTr("Play over the internet"),
                  text: qsTr("Play your console from anywhere over the internet with no router setup required.") },
                { icon: "power-rest", title: qsTr("Wake over the internet"),
                  text: qsTr("Start the console from rest mode from anywhere.") },
                { icon: "consoles", title: qsTr("Link without a code"),
                  text: qsTr("Add a PS5 on your account in one step - no 8-digit code from the console needed.") }
            ]
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Layout.leftMargin: Theme.space3
                Layout.rightMargin: Theme.space3
                Layout.topMargin: Theme.space1
                Layout.bottomMargin: Theme.space1
                spacing: Theme.space4
                Image {
                    Layout.preferredWidth: 24 * Theme.s
                    Layout.preferredHeight: 24 * Theme.s
                    Layout.alignment: Qt.AlignTop
                    sourceSize: Qt.size(width, height)
                    source: "qrc:/icons/%1.svg".arg(modelData.icon)
                    opacity: 0.85
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: modelData.title
                        font.pixelSize: Theme.fontLabel
                        color: Theme.text
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.text
                        font.pixelSize: Theme.fontBody
                        color: Theme.textSubtle
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.topMargin: Theme.space2
            text: qsTr("Your password is only entered on Sony's official sign-in page. Chiaki-Zero saves only a secure login key on %1, which Sign out deletes.").arg(Chiaki.caps.deviceNoun)
            font.pixelSize: Theme.fontSmall
            color: Theme.textDisabled
            wrapMode: Text.WordWrap
        }
    }

    // ---------------- privacy ----------------
    SettingCard {
        title: qsTr("Privacy")

        SettingRow {
            rowId: "streamerMode"
            title: qsTr("Streamer mode")
            help: qsTr("Hides your PSN name, network addresses and PlayStation account IDs on screen. Console names stay visible.")
            applies: "live"
            value: Chiaki.settings.streamerMode
            defaultValue: false
            defaultText: qsTr("Off")
            recommendedValue: false
            recommendedText: qsTr("Off")
            onResetRequested: Chiaki.settings.streamerMode = false
            C.CheckBox {
                anchors.right: parent.right
                text: checked ? qsTr("On") : qsTr("Off")
                checked: Chiaki.settings.streamerMode
                onToggled: Chiaki.settings.streamerMode = checked
            }
        }
    }

    // ---------------- advanced ----------------
    ExpertSection {
        SettingCard {
            title: qsTr("Account")

            SettingRow {
                rowId: "psnAccountId"
                title: qsTr("Account ID")
                help: qsTr("Identifies your PlayStation account when a console is linked; set by signing in.")
                Label {
                    anchors.right: parent.right
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: {
                        if (!page.accountId.length)
                            return qsTr("Not set");
                        return page.streamer ? "••••••••••••" : page.accountId;
                    }
                    font.family: page.accountId.length && !page.streamer ? Theme.fontMono : Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                    color: page.accountId.length ? Theme.text : Theme.textDisabled
                    elide: Text.ElideRight
                }
            }

            SettingRow {
                rowId: "internetSettings"
                title: qsTr("Playing over the internet")
                help: qsTr("Port guessing and other connection options are under Advanced > Network tuning.")
                AppButton {
                    anchors.right: parent.right
                    kind: "tertiary"
                    text: qsTr("Open network tuning")
                    onClicked: {
                        if (page.shell && typeof page.shell.openRow === "function")
                            page.shell.openRow("advanced", "portGuessingEnabled");
                        else
                            root.showSettings("advanced");
                    }
                }
            }
        }
    }

    Item { Layout.preferredHeight: Theme.space4 }
}
