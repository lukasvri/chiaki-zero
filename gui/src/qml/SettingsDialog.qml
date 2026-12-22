import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "ui"
import "controls" as C
import "settings/SettingsSearchIndex.js" as SearchIndex

// The Settings window: a category sidebar with search on the left, the selected page on the right.
//
// Keyboard / controller:
//   sidebar: Up/Down choose a category (the page is shown at once), Right/Enter/Cross enter the page,
//            typing starts a search, Esc/Circle closes Settings.
//   page:    Up/Down move between settings, Left (when the control does not use it) or Esc/Circle
//            go back to the sidebar, Del/Backspace/Square reset the focused setting.
//   always:  PageUp/PageDown (L1/R1) previous/next category, Ctrl+F or Triangle search.
//
// Pages live in settings/<Name>Page.qml and are loaded on first use. A page may declare
// `property Item shell` (set to this dialog), `function focusFirst(): bool`,
// `function focusRow(id): bool` (ui/SettingsPage has both) and `function prepareRow(id)` (expand a
// collapsed section before focusRow).
DialogView {
    id: dialog
    // One top bar: Back (DialogView), the breadcrumb "Settings › <Page>" with the page subtitle under
    // it, and the search field on the right (searchBox is placed into the bar). No second page header.
    title: qsTr("Settings") + "  ›  " + (pages[currentIndex] ? pages[currentIndex].label : "")
    header: pages[currentIndex] ? pages[currentIndex].subtitle : ""
    buttonVisible: false
    // Shortcut labels: Ctrl on Windows / Linux, Cmd on macOS
    readonly property string mod: Chiaki.caps.modifierLabel

    // Page shown when the window opens: stream | picture | sound | controller | keyboardMouse |
    // consoles | account | advanced | about ("network" is an alias of "stream").
    // Main.showSettings(page, opts) sets it after push.
    property string initialPage: "stream"
    // Place the Stream page edits: "home" | "away". UI state only (Main.showSettings opts may set it).
    property string editLocation: Chiaki.settings.lastLocation === "home" ? "home" : "away"
    // Old page ids that now live elsewhere.
    readonly property var pageAliases: ({ network: "stream" })
    property int currentIndex: 0
    readonly property string currentPage: pages[currentIndex] ? pages[currentIndex].id : ""
    readonly property bool sessionActive: !!Chiaki.session
    property bool completed: false
    property bool focusPageWhenActive: false

    readonly property var pages: [
        { id: "stream", label: qsTr("Stream"), icon: "stream", file: "StreamPage.qml",
          subtitle: qsTr("Quality for Home and Away") },
        { id: "picture", label: qsTr("Picture & display"), icon: "picture", file: "PicturePage.qml",
          subtitle: qsTr("Filters, window, refresh rate") },
        { id: "sound", label: qsTr("Sound"), icon: "sound", file: "SoundPage.qml",
          subtitle: qsTr("Volume, devices and microphone") },
        { id: "controller", label: qsTr("Controller"), icon: "controller", file: "ControllerPage.qml",
          subtitle: qsTr("Vibration, touchpad and buttons") },
        { id: "keyboardMouse", label: qsTr("Keyboard & mouse"), icon: "keyboard", file: "KeyboardMousePage.qml",
          subtitle: qsTr("Play with keyboard and mouse") },
        { id: "consoles", label: qsTr("Consoles"), icon: "consoles", file: "ConsolesPage.qml",
          subtitle: qsTr("Your consoles, waking and automatic connection") },
        { id: "account", label: qsTr("PlayStation Network"), icon: "account", file: "AccountPage.qml",
          subtitle: qsTr("Sign-in and privacy") },
        { id: "advanced", label: qsTr("Advanced"), icon: "advanced", file: "AdvancedPage.qml",
          subtitle: qsTr("Network tuning, video decoding, interface") },
        { id: "about", label: qsTr("About"), icon: "about", file: "AboutPage.qml",
          subtitle: qsTr("Version, logs, backup and defaults") }
    ]

    function pageIndex(id) {
        if (pageAliases[id] !== undefined)
            id = pageAliases[id];
        for (let i = 0; i < pages.length; ++i) {
            if (pages[i].id === id)
                return i;
        }
        return -1;
    }
    function pageLabel(id) {
        const i = pageIndex(id);
        return i >= 0 ? pages[i].label : id;
    }
    function currentLoader() {
        return pageRepeater.itemAt(currentIndex);
    }
    function currentPageItem() {
        const loader = currentLoader();
        return loader && loader.status === Loader.Ready ? loader.item : null;
    }
    function focusInPage() {
        const w = dialog.Window.window;
        let item = w ? w.activeFocusItem : null;
        while (item) {
            if (item === pageHost)
                return true;
            item = item.parent;
        }
        return false;
    }

    // Show a category. enter: also move the focus into the page.
    function openPage(id, enter) {
        const i = pageIndex(id);
        if (i < 0) {
            console.warn("SettingsDialog: unknown page", id);
            return false;
        }
        currentIndex = i;
        categoryList.currentIndex = i;
        if (enter)
            Qt.callLater(enterPage);
        return true;
    }
    function stepPage(dir) {
        const inPage = focusInPage();
        searchField.text = "";
        const i = (currentIndex + dir + pages.length) % pages.length;
        openPage(pages[i].id, inPage);
        if (!inPage)
            categoryList.forceActiveFocus(Qt.TabFocusReason);
    }
    // Focus the first control of the current page (falls back to the sidebar for an empty page).
    function enterPage() {
        const page = currentPageItem();
        if (page && typeof page.focusFirst === "function" && page.focusFirst())
            return true;
        const item = topFence.nextItemInFocusChain(true);
        if (item && item !== bottomFence && item !== topFence) {
            item.forceActiveFocus(Qt.TabFocusReason);
            return true;
        }
        categoryList.forceActiveFocus(Qt.TabFocusReason);
        return false;
    }
    function backToSidebar() {
        if (searchField.text.length > 0 && resultsList.count > 0)
            resultsList.forceActiveFocus(Qt.TabFocusReason);
        else
            categoryList.forceActiveFocus(Qt.TabFocusReason);
    }
    // Jump to one setting: load its page, expand its section, scroll to it, focus and flash it.
    // True when the item and all its ancestors up to the page are visible.
    function rowShown(item, page) {
        for (let it = item; it && it !== page; it = it.parent) {
            if (!it.visible)
                return false;
        }
        return true;
    }
    function openRow(pageId, rowId) {
        hiddenRowNote.visible = false;
        if (!openPage(pageId, false))
            return;
        const page = currentPageItem();
        if (!rowId) {
            Qt.callLater(enterPage);
            return;
        }
        if (page && typeof page.prepareRow === "function")
            page.prepareRow(rowId);
        rowJump.pageId = pageId;
        rowJump.rowId = rowId;
        rowJump.restart();
    }

    // ---- search ----
    readonly property string query: searchField.text.trim().toLowerCase()
    readonly property var results: {
        const q = query;
        if (!q.length)
            return [];
        const words = q.split(/\s+/);
        const out = [];
        for (let i = 0; i < SearchIndex.entries.length; ++i) {
            const e = SearchIndex.entries[i];
            if (pageIndex(e.page) < 0)
                continue;
            const title = qsTranslate("SettingsSearchIndex", e.title);
            const hay = (title + " " + e.title + " " + (e.keywords || "") + " " + pageLabel(e.page)).toLowerCase();
            let ok = true;
            for (const w of words) {
                if (hay.indexOf(w) < 0) {
                    ok = false;
                    break;
                }
            }
            if (!ok)
                continue;
            const t = title.toLowerCase();
            const score = t.startsWith(q) ? 0 : (t.indexOf(q) >= 0 ? 1 : 2);
            out.push({ page: e.page, rowId: e.rowId, title: title, pageLabel: pageLabel(e.page), score: score, order: i });
        }
        out.sort((a, b) => a.score - b.score || a.order - b.order);
        return out;
    }
    function startSearch(text) {
        searchField.forceActiveFocus(Qt.ShortcutFocusReason);
        searchField.readOnly = false;
        if (text) {
            // Typing while a list has focus starts a new search with that text.
            searchField.text = text;
            searchField.cursorPosition = searchField.text.length;
        } else {
            searchField.selectAll();
        }
    }
    // PageUp / PageDown (L1 / R1) category, Ctrl+F / Triangle search. Used by the content and by the
    // search box in the top bar (which is not inside the content, so key events do not reach it).
    function handleShellKey(event) {
        if (event.key === Qt.Key_PageUp && !(event.modifiers & Qt.ControlModifier)) {
            dialog.stepPage(-1);
            event.accepted = true;
        } else if (event.key === Qt.Key_PageDown && !(event.modifiers & Qt.ControlModifier)) {
            dialog.stepPage(1);
            event.accepted = true;
        } else if (event.key === Qt.Key_Yes
                   || (event.key === Qt.Key_F && (event.modifiers & Qt.ControlModifier))) {
            dialog.startSearch("");
            event.accepted = true;
        }
    }
    function openResult(i) {
        const r = results[i];
        if (r)
            openRow(r.page, r.rowId);
    }

    // ---- restart confirmation (used by pages through `shell`) ----
    // Shows "Restart now / Later". Later keeps the new value; it applies the next time the app starts.
    function confirmRestart(message) {
        restartDialog.message = message || qsTr("This change takes effect after restarting the app.");
        restartDialog.restoreFocusItem = dialog.Window.window ? dialog.Window.window.activeFocusItem : null;
        restartDialog.open();
    }

    onInitialPageChanged: {
        if (!completed)
            return;
        if (openPage(initialPage, false))
            focusPageWhenActive = initialPage !== "stream";
    }

    Component.onCompleted: {
        Chiaki.settings.reloadExperimentOverrides();
        if (pageIndex(initialPage) < 0)
            initialPage = "stream";
        openPage(initialPage, false);
        completed = true;
        if (Chiaki.settings.experimentOverride("CHIAKI_SETTINGS_SELFTEST") === "1")
            selfTestTimer.start();
    }

    // CHIAKI_SETTINGS_SELFTEST=1: load every page, unfold and find every search-index row, log the
    // result and close Settings again (in the test store: end the app, exit code 1 if a row is missing).
    function runSelfTest() {
        const missing = [];
        let found = 0;
        for (let i = 0; i < pages.length; ++i) {
            openPage(pages[i].id, false);
            const page = currentPageItem();
            if (!page) {
                missing.push(pages[i].id + " (page did not load)");
                continue;
            }
            for (let j = 0; j < SearchIndex.entries.length; ++j) {
                const e = SearchIndex.entries[j];
                if (e.page !== pages[i].id || !e.rowId)
                    continue;
                if (typeof page.prepareRow === "function")
                    page.prepareRow(e.rowId);
                const row = typeof page.findRow === "function" ? page.findRow(page, e.rowId) : null;
                if (row)
                    ++found;
                else
                    missing.push(e.page + "/" + e.rowId);
            }
        }
        for (let j = 0; j < SearchIndex.entries.length; ++j) {
            if (pageIndex(SearchIndex.entries[j].page) < 0)
                missing.push(SearchIndex.entries[j].page + " (unknown page)");
        }
        if (missing.length === 0)
            console.log("Settings selftest: PASS (" + found + " rows)");
        else
            for (const m of missing)
                console.warn("Settings selftest: missing row " + m);
        Chiaki.finishSelfTest(missing.length === 0);
        openPage("stream", false);
        Qt.callLater(dialog.close);
    }

    Item {
        id: contentRoot

        Keys.onPressed: (event) => dialog.handleShellKey(event)

        Connections {
            target: dialog.StackView
            function onActivated() {
                // Back from a sub-dialog (ProfileDialog, ...) or opened: pick up
                // edits to chiaki_exp.txt.
                Chiaki.settings.reloadExperimentOverrides();
                if (dialog.focusPageWhenActive) {
                    dialog.focusPageWhenActive = false;
                    Qt.callLater(dialog.enterPage);
                }
            }
        }

        Timer {
            id: selfTestTimer
            interval: 300
            onTriggered: dialog.runSelfTest()
        }

        Timer {
            id: rowJump
            property string pageId
            property string rowId
            // Let the layout settle after a page load or an expanded section before scrolling.
            interval: 30
            onTriggered: {
                const page = dialog.currentPageItem();
                hiddenRowNote.visible = false;
                const row = page && typeof page.findRow === "function" ? page.findRow(page, rowId) : null;
                if (row && !dialog.rowShown(row, page)) {
                    // The row exists but is hidden here (other OS, codec or mode): say so.
                    hiddenRowNote.rowId = rowId;
                    hiddenRowNote.title = row.title || "";
                    hiddenRowNote.visible = true;
                    dialog.enterPage();
                    return;
                }
                if (page && typeof page.focusRow === "function" && page.focusRow(rowId))
                    return;
                console.warn("SettingsSearchIndex: row '" + rowId + "' not found on page '" + pageId + "'");
                dialog.enterPage();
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

        // ---------------- sidebar ----------------
        Rectangle {
            id: sidebar
            anchors {
                top: parent.top
                bottom: hintBar.top
                left: parent.left
            }
            width: Theme.sidebarWidth
            color: Theme.alpha(Theme.surface1, 0.55)

            Rectangle {
                anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
                width: 1
                color: Theme.cardBorder
            }

            // Declared before the search field so the window opens with the focus on the categories.
            ListView {
                id: categoryList
                anchors {
                    top: parent.top
                    topMargin: Theme.space3
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                    bottomMargin: Theme.space3
                }
                visible: dialog.query.length === 0
                clip: true
                focus: true
                activeFocusOnTab: true
                keyNavigationWraps: false
                boundsBehavior: Flickable.StopAtBounds
                highlightMoveDuration: Theme.animFast
                model: dialog.pages
                currentIndex: 0
                onCurrentIndexChanged: {
                    if (currentIndex >= 0 && currentIndex !== dialog.currentIndex)
                        dialog.currentIndex = currentIndex;
                }

                Keys.onPressed: (event) => {
                    switch (event.key) {
                    case Qt.Key_Up:
                        if (currentIndex <= 0) {
                            searchField.forceActiveFocus(Qt.TabFocusReason);
                            event.accepted = true;
                        }
                        return;
                    case Qt.Key_Right:
                    case Qt.Key_Return:
                    case Qt.Key_Enter:
                    case Qt.Key_Space:
                        dialog.enterPage();
                        event.accepted = true;
                        return;
                    case Qt.Key_Left:
                        event.accepted = true;
                        return;
                    }
                    const t = event.text;
                    if (t.length === 1 && t.charCodeAt(0) > 32 && t.charCodeAt(0) !== 127
                            && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
                        dialog.startSearch(t);
                        event.accepted = true;
                    }
                }

                delegate: ItemDelegate {
                    id: categoryDelegate
                    required property var modelData
                    required property int index
                    readonly property bool selected: index === dialog.currentIndex
                    width: ListView.view.width
                    height: 44 * Theme.s
                    focusPolicy: Qt.NoFocus
                    padding: 0
                    onClicked: {
                        dialog.currentIndex = index;
                        categoryList.currentIndex = index;
                        categoryList.forceActiveFocus(Qt.MouseFocusReason);
                    }
                    background: Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.space2
                        anchors.rightMargin: Theme.space2
                        radius: Theme.radiusS
                        color: categoryDelegate.selected
                               ? (categoryList.activeFocus ? Theme.accentSubtle : Theme.fillSelected)
                               : (categoryDelegate.hovered ? Theme.fillHover : "transparent")
                        border.width: categoryDelegate.selected && categoryList.activeFocus ? Theme.focusWidth : 0
                        border.color: Theme.accent
                        Behavior on color { ColorAnimation { duration: Theme.animFast } }
                        Rectangle {
                            visible: categoryDelegate.selected
                            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                            width: 3
                            height: parent.height * 0.55
                            radius: 1.5
                            color: Theme.accent
                        }
                    }
                    contentItem: RowLayout {
                        spacing: Theme.space3
                        Item { Layout.preferredWidth: Theme.space3 }
                        Icon {
                            Layout.preferredWidth: Theme.iconM
                            Layout.preferredHeight: Theme.iconM
                            source: "qrc:/icons/%1.svg".arg(categoryDelegate.modelData.icon)
                            size: Theme.iconM
                            color: categoryDelegate.selected ? Theme.accent : Theme.textSubtle
                        }
                        Label {
                            Layout.fillWidth: true
                            text: categoryDelegate.modelData.label
                            font.pixelSize: Theme.fontBody
                            font.weight: categoryDelegate.selected ? Theme.weightSemibold : Theme.weightRegular
                            color: categoryDelegate.selected ? Theme.text : Theme.textSubtle
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            // Search results replace the categories while a query is typed.
            ListView {
                id: resultsList
                anchors.fill: categoryList
                visible: dialog.query.length > 0
                clip: true
                activeFocusOnTab: visible
                boundsBehavior: Flickable.StopAtBounds
                model: dialog.results
                currentIndex: 0
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                Keys.onPressed: (event) => {
                    switch (event.key) {
                    case Qt.Key_Up:
                        if (currentIndex <= 0) {
                            searchField.forceActiveFocus(Qt.TabFocusReason);
                            event.accepted = true;
                        }
                        return;
                    case Qt.Key_Right:
                    case Qt.Key_Return:
                    case Qt.Key_Enter:
                    case Qt.Key_Space:
                        dialog.openResult(currentIndex);
                        event.accepted = true;
                        return;
                    case Qt.Key_Escape:
                        searchField.text = "";
                        categoryList.forceActiveFocus(Qt.TabFocusReason);
                        event.accepted = true;
                        return;
                    case Qt.Key_Left:
                        event.accepted = true;
                        return;
                    }
                    const t = event.text;
                    if (t.length === 1 && t.charCodeAt(0) > 32 && t.charCodeAt(0) !== 127
                            && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
                        dialog.startSearch(t);
                        event.accepted = true;
                    }
                }

                delegate: ItemDelegate {
                    id: resultDelegate
                    required property var modelData
                    required property int index
                    readonly property bool current: ListView.isCurrentItem
                    width: ListView.view.width
                    height: resultColumn.implicitHeight + Theme.space3
                    focusPolicy: Qt.NoFocus
                    padding: 0
                    onClicked: {
                        resultsList.currentIndex = index;
                        dialog.openResult(index);
                    }
                    background: Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.space2
                        anchors.rightMargin: Theme.space2
                        radius: Theme.radiusS
                        color: resultDelegate.current && resultsList.activeFocus ? Theme.accentSubtle
                             : (resultDelegate.hovered ? Theme.fillHover : "transparent")
                        border.width: resultDelegate.current && resultsList.activeFocus ? Theme.focusWidth : 0
                        border.color: Theme.accent
                    }
                    // "Page ›" over the setting's title
                    contentItem: ColumnLayout {
                        id: resultColumn
                        spacing: 0
                        Label {
                            Layout.fillWidth: true
                            Layout.leftMargin: Theme.space4
                            Layout.rightMargin: Theme.space3
                            text: resultDelegate.modelData.pageLabel + "  ›"
                            font.pixelSize: Theme.fontCaption
                            color: Theme.textMuted
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.leftMargin: Theme.space4
                            Layout.rightMargin: Theme.space3
                            text: resultDelegate.modelData.title
                            font.pixelSize: Theme.fontBody
                            color: Theme.text
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                header: Label {
                    width: resultsList.width
                    visible: resultsList.count > 0
                    height: visible ? implicitHeight + Theme.space2 : 0
                    leftPadding: Theme.space4
                    text: resultsList.count === 1 ? qsTr("1 result") : qsTr("%1 results").arg(resultsList.count)
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textMuted
                }

                ColumnLayout {
                    anchors.top: parent.top
                    anchors.topMargin: Theme.space4
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width - 2 * Theme.space4
                    visible: resultsList.count === 0
                    spacing: Theme.space3
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: qsTr("No settings match \"%1\"").arg(searchField.text.trim())
                        color: Theme.textSubtle
                        font.pixelSize: Theme.fontBody
                    }
                    AppButton {
                        Layout.alignment: Qt.AlignHCenter
                        kind: "tertiary"
                        text: qsTr("Clear search")
                        focusPolicy: Qt.NoFocus
                        onClicked: {
                            searchField.text = "";
                            categoryList.forceActiveFocus(Qt.TabFocusReason);
                        }
                    }
                }
            }

            // Placed in the DialogView top bar, right of the breadcrumb (the bar belongs to DialogView,
            // so the box is re-parented to the dialog root and drawn over the bar).
            Item {
                id: searchBox
                parent: dialog
                z: 2
                anchors {
                    top: parent.top
                    right: parent.right
                    topMargin: Math.round((Theme.toolbarHeight - height) / 2)
                    rightMargin: Theme.space4
                }
                width: Math.min(300 * Theme.s, Math.max(180 * Theme.s, dialog.width * 0.24))
                height: Theme.controlHeight
                Keys.onPressed: (event) => dialog.handleShellKey(event)

                C.TextField {
                    id: searchField
                    anchors.fill: parent
                    leftPadding: 34 * Theme.s
                    font.pixelSize: Theme.fontBody
                    placeholderText: qsTr("Search  (%1+F)").arg(dialog.mod)
                    onTextChanged: resultsList.currentIndex = 0

                    Keys.onDownPressed: (event) => {
                        if (dialog.query.length > 0 && resultsList.count > 0)
                            resultsList.forceActiveFocus(Qt.TabFocusReason);
                        else
                            categoryList.forceActiveFocus(Qt.TabFocusReason);
                    }
                    Keys.onUpPressed: (event) => {
                        event.accepted = true;
                    }
                    Keys.onReturnPressed: (event) => {
                        if (!searchField.readOnly && dialog.results.length > 0) {
                            searchField.readOnly = true;
                            dialog.openResult(0);
                        } else {
                            event.accepted = false;   // C.TextField: start / stop editing
                        }
                    }
                    Keys.onEscapePressed: (event) => {
                        if (!searchField.readOnly) {
                            event.accepted = false;   // C.TextField ends editing
                            return;
                        }
                        if (searchField.text.length > 0)
                            searchField.text = "";
                        else
                            categoryList.forceActiveFocus(Qt.TabFocusReason);
                    }
                    Keys.onRightPressed: (event) => {
                        if (!searchField.readOnly) {
                            event.accepted = false;
                            return;
                        }
                        dialog.enterPage();
                    }

                    Icon {
                        anchors {
                            left: parent.left
                            leftMargin: Theme.space2
                            verticalCenter: parent.verticalCenter
                        }
                        source: "qrc:/icons/search.svg"
                        size: Theme.iconM
                        color: searchField.activeFocus ? Theme.accent : Theme.textMuted
                    }
                }
            }
        }

        // ---------------- page area ----------------
        Item {
            id: pageArea
            anchors {
                top: parent.top
                bottom: hintBar.top
                left: sidebar.right
                right: parent.right
            }

            // Left (when the focused control does not use it) and Esc/Circle go back to the sidebar.
            Keys.onPressed: (event) => {
                if ((event.key === Qt.Key_Left && !event.modifiers) || event.key === Qt.Key_Escape) {
                    dialog.backToSidebar();
                    event.accepted = true;
                }
            }

            ColumnLayout {
                id: pageHeader
                anchors {
                    top: parent.top
                    left: parent.left
                    right: parent.right
                    // the page name and subtitle are in the top bar (breadcrumb); only the note is here
                    topMargin: hiddenRowNote.visible ? Theme.space4 : 0
                    leftMargin: Theme.space8
                    rightMargin: Theme.space8
                }
                spacing: 2
                Label {
                    id: hiddenRowNote
                    property string title
                    property string rowId
                    Layout.fillWidth: true
                    visible: false
                    text: rowId === "hdrBrightness"
                          ? qsTr("“%1” is only shown when Home or Away uses H.265 HDR. Choose it in Settings > Stream > Show advanced settings > Video codec.").arg(title)
                          : qsTr("“%1” is not shown on %2 or with the current settings (for example it needs another operating system, keyboard and mouse play turned on, or a PS4).")
                                .arg(title).arg(Chiaki.caps.deviceNoun)
                    font.pixelSize: Theme.fontBody
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                    Connections {
                        target: dialog
                        function onCurrentIndexChanged() { hiddenRowNote.visible = false; }
                    }
                }
            }

            Item {
                id: pageHost
                anchors {
                    top: pageHeader.bottom
                    bottom: parent.bottom
                    left: parent.left
                    right: parent.right
                }

                // Focus fences: Up on the first control / Down on the last control of a page land
                // here and are sent back, so the D-pad never jumps from the page into the sidebar.
                Item {
                    id: topFence
                    width: 0
                    height: 0
                    activeFocusOnTab: true
                    onActiveFocusChanged: {
                        if (!activeFocus)
                            return;
                        const item = topFence.nextItemInFocusChain(true);
                        if (item && item !== bottomFence && item !== topFence)
                            item.forceActiveFocus(Qt.TabFocusReason);
                        else
                            categoryList.forceActiveFocus(Qt.TabFocusReason);
                    }
                }

                Repeater {
                    id: pageRepeater
                    model: dialog.pages
                    delegate: Loader {
                        id: pageLoader
                        required property var modelData
                        required property int index
                        readonly property bool isCurrent: index === dialog.currentIndex
                        property bool visited: false
                        width: pageHost.width
                        height: pageHost.height
                        visible: isCurrent
                        active: isCurrent || visited
                        source: Qt.resolvedUrl("settings/" + modelData.file)
                        onIsCurrentChanged: if (isCurrent) visited = true
                        Component.onCompleted: if (isCurrent) visited = true
                        onLoaded: {
                            if (item && ("shell" in item))
                                item.shell = dialog;
                        }
                        onStatusChanged: {
                            if (status === Loader.Error)
                                console.warn("SettingsDialog: could not load", modelData.file);
                        }
                    }
                }

                Label {
                    anchors.centerIn: parent
                    visible: {
                        const loader = pageRepeater.itemAt(dialog.currentIndex);
                        return !!loader && loader.status === Loader.Error;
                    }
                    text: qsTr("This page could not be loaded. See the log for details.")
                    color: Theme.warning
                }

                Item {
                    id: bottomFence
                    width: 0
                    height: 0
                    activeFocusOnTab: true
                    onActiveFocusChanged: {
                        if (!activeFocus)
                            return;
                        const item = bottomFence.nextItemInFocusChain(false);
                        if (item && item !== topFence && item !== bottomFence)
                            item.forceActiveFocus(Qt.TabFocusReason);
                        else
                            categoryList.forceActiveFocus(Qt.TabFocusReason);
                    }
                }
            }
        }

        // ---------------- hint bar (full width, same component as the home screen) ----------------
        HintBar {
            id: hintBar
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
            hints: [
                { action: "l1", label: "" },
                { action: "r1", label: qsTr("Category") },
                { action: "confirm", label: qsTr("Select") },
                { action: "back", label: qsTr("Back") },
                { action: "alt2", keyText: dialog.mod + "+F", label: qsTr("Search"),
                  trigger: () => dialog.startSearch("") },
                { action: "alt", keyText: qsTr("Del"), label: qsTr("Reset to default") }
            ]
        }

        // ---------------- restart confirmation ----------------
        // Themed dialog (ui/AppDialog: modal, centred, surface3, scrim; has restoreFocusItem).
        AppDialog {
            id: restartDialog
            property string message: ""
            title: qsTr("Restart needed")
            onOpened: restartNowButton.forceActiveFocus(Qt.TabFocusReason)
            onClosed: {
                if (restoreFocusItem && restoreFocusItem.visible)
                    restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
                restoreFocusItem = null;
            }

            ColumnLayout {
                spacing: Theme.space6
                Label {
                    Layout.maximumWidth: 520 * Theme.s
                    Layout.preferredWidth: Math.min(implicitWidth, 520 * Theme.s)
                    text: restartDialog.message
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontBody
                }
                Label {
                    Layout.maximumWidth: 520 * Theme.s
                    text: qsTr("Choose Later to keep the change; it is used the next time the app starts.")
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontSmall
                    color: Theme.textSubtle
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    spacing: Theme.space3
                    AppButton {
                        id: laterButton
                        kind: "secondary"
                        glyph: "back"
                        text: qsTr("Later")
                        onClicked: restartDialog.close()
                        Keys.onRightPressed: restartNowButton.forceActiveFocus(Qt.TabFocusReason)
                        Keys.onLeftPressed: {}
                    }
                    AppButton {
                        id: restartNowButton
                        kind: "primary"
                        glyph: "confirm"
                        text: qsTr("Restart now")
                        onClicked: {
                            restartDialog.close();
                            if (Chiaki.settings.restartApplication())
                                Qt.quit();
                        }
                        Keys.onLeftPressed: laterButton.forceActiveFocus(Qt.TabFocusReason)
                        Keys.onRightPressed: {}
                    }
                }
            }
        }
    }
}
