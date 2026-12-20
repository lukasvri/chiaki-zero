import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "ui"

// In-stream overlays (display / placebo / colour mapping settings, and pages such as the key binding
// editor), extracted from Main.qml. On the Vulkan backend they are panels over the stream; on OpenGL
// (runtimeRendererBackend 1) with a session they are separate frameless windows.
//
// Interface (decision A8):
//   required displayComponent / placeboComponent / colorMappingComponent - the dialog Components,
//       declared in Main.qml so the dialogs keep resolving `root` from Main's context
//   openDisplaySettings(), openPlaceboSettings()
//   openColorMapping(): bool  - opens the colour mapping overlay when the placebo overlay is open,
//       returns false otherwise (the caller pushes the full-page dialog instead)
//   openPanel(url, props): bool - shows a page (e.g. settings/KeyboardMousePage.qml) in a centred
//       overlay panel with a title bar; Esc / Circle / the close button close it
//   closeTop(): bool          - closes the open overlay; false when none was open
//   closeAll()                - closes any overlay without reopening another (going home)
//   anyOpen                   - true while an overlay is shown
//   grabInputRequested(item) / releaseInputRequested() - Main forwards these to root.grabInput /
//       root.releaseInput (they are emitted synchronously, in the same order as before)
Item {
    id: host

    required property Component displayComponent
    required property Component placeboComponent
    required property Component colorMappingComponent

    readonly property bool preferSeparateWindows: Chiaki.window.runtimeRendererBackend === 1 && Chiaki.session
    property bool useSeparateWindows: false
    readonly property bool anyOpen: displaySettingsRect.opacity > 0 || placeboSettingsRect.opacity > 0
                                    || colorMappingSettingsRect.opacity > 0 || pageRect.opacity > 0

    // Responsive overlay size: up to 1100 px wide (48 px margin each side), at most 85 % of the height.
    readonly property real overlayWidth: Math.max(320, Math.min(host.width - 96, 1100))
    function overlayHeight(natural) {
        return Math.max(200, Math.min(host.height * 0.85, natural));
    }

    signal grabInputRequested(Item item)
    signal releaseInputRequested()

    function focusLoaderItem(loader) {
        if (!loader.item.restoreFocusItem) {
            let item = loader.item.mainItem.nextItemInFocusChain();
            if (item)
                item.forceActiveFocus(Qt.TabFocusReason);
        } else {
            loader.item.restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
            loader.item.restoreFocusItem = null;
        }
    }

    function openDisplaySettings() {
        useSeparateWindows = preferSeparateWindows;
        const loader = useSeparateWindows ? separateDisplaySettingsLoader : displaySettingsLoader;
        if (loader.status == Loader.Ready) {
            if (anyOpen)
                closeTop();
            displaySettingsRect.opacity = 0.8;
            grabInputRequested(loader);
            focusLoaderItem(loader);
        }
    }

    function openPlaceboSettings() {
        if (!anyOpen)
            useSeparateWindows = preferSeparateWindows;
        const loader = useSeparateWindows ? separatePlaceboSettingsLoader : placeboSettingsLoader;
        if (loader.status == Loader.Ready) {
            if (anyOpen)
                closeTop();
            placeboSettingsRect.opacity = 0.8;
            grabInputRequested(loader);
            focusLoaderItem(loader);
        }
    }

    function openColorMapping() {
        if (!placeboSettingsRect.opacity)
            return false;
        closeTop();
        useSeparateWindows = preferSeparateWindows;
        const loader = useSeparateWindows ? separateColorMappingSettingsLoader : colorMappingSettingsLoader;
        if (loader.status == Loader.Ready) {
            grabInputRequested(loader);
            colorMappingSettingsRect.opacity = 0.8;
            focusLoaderItem(loader);
        }
        return true;
    }

    // Page panel ------------------------------------------------------------------------------
    property string pageTitle: ""

    function focusPage() {
        const loader = useSeparateWindows ? windowPage.loader : inScenePage.loader;
        const item = loader.item;
        if (!item)
            return;
        if (item.focusFirst && item.focusFirst())
            return;
        const next = item.nextItemInFocusChain(true);
        if (next)
            next.forceActiveFocus(Qt.TabFocusReason);
        else
            item.forceActiveFocus(Qt.TabFocusReason);
    }

    function openPanel(url, props) {
        if (anyOpen)
            closeTop();
        useSeparateWindows = preferSeparateWindows;
        const pageProps = {};
        pageTitle = "";
        if (props) {
            for (const k in props) {
                if (k === "title")
                    pageTitle = props[k];
                else
                    pageProps[k] = props[k];
            }
        }
        const loader = useSeparateWindows ? windowPage.loader : inScenePage.loader;
        loader.setSource(url, pageProps);
        if (loader.status !== Loader.Ready) {
            console.warn("StreamOverlayHost: could not load", url, loader.status);
            loader.source = "";
            useSeparateWindows = false;
            return false;
        }
        pageRect.opacity = 1.0;
        grabInputRequested(loader);
        focusPage();
        return true;
    }

    function closePage() {
        pageRect.opacity = 0.0;
        releaseInputRequested();
        useSeparateWindows = false;
        // unload after the fade-out (the page may hold focus until then)
        pageUnloadTimer.restart();
    }
    Timer {
        id: pageUnloadTimer
        interval: 250
        onTriggered: {
            if (pageRect.opacity === 0) {
                inScenePage.loader.source = "";
                windowPage.loader.source = "";
            }
        }
    }

    function closeTop() {
        if (pageRect.opacity) {
            closePage();
            return true;
        }
        if (displaySettingsRect.opacity) {
            displaySettingsRect.opacity = 0.0;
            const loader = useSeparateWindows ? separateDisplaySettingsLoader : displaySettingsLoader;
            loader.item.restoreFocusItem = Window.window.activeFocusItem;
            releaseInputRequested();
            useSeparateWindows = false;
            return true;
        }
        if (placeboSettingsRect.opacity) {
            placeboSettingsRect.opacity = 0.0;
            const loader = useSeparateWindows ? separatePlaceboSettingsLoader : placeboSettingsLoader;
            loader.item.restoreFocusItem = Window.window.activeFocusItem;
            releaseInputRequested();
            useSeparateWindows = false;
            return true;
        }
        if (colorMappingSettingsRect.opacity) {
            releaseInputRequested();
            colorMappingSettingsRect.opacity = 0.0;
            const loader = useSeparateWindows ? separateColorMappingSettingsLoader : colorMappingSettingsLoader;
            loader.item.restoreFocusItem = Window.window.activeFocusItem;
            openPlaceboSettings();
            return true;
        }
        return false;
    }

    function closeAll() {
        if (pageRect.opacity)
            closePage();
        else if (displaySettingsRect.opacity) {
            displaySettingsRect.opacity = 0.0;
            const loader = useSeparateWindows ? separateDisplaySettingsLoader : displaySettingsLoader;
            loader.item.restoreFocusItem = Window.window.activeFocusItem;
            releaseInputRequested();
            useSeparateWindows = false;
        }
        else if (placeboSettingsRect.opacity) {
            placeboSettingsRect.opacity = 0.0;
            const loader = useSeparateWindows ? separatePlaceboSettingsLoader : placeboSettingsLoader;
            loader.item.restoreFocusItem = Window.window.activeFocusItem;
            releaseInputRequested();
            useSeparateWindows = false;
        }
        else if (colorMappingSettingsRect.opacity) {
            colorMappingSettingsRect.opacity = 0.0;
            const loader = useSeparateWindows ? separateColorMappingSettingsLoader : colorMappingSettingsLoader;
            loader.item.restoreFocusItem = Window.window.activeFocusItem;
            releaseInputRequested();
            useSeparateWindows = false;
        }
    }

    // A dialog overlay over the stream: centred, responsive, rounded.
    component OverlayRect: Rectangle {
        property real naturalHeight: 600
        anchors.centerIn: parent
        width: host.overlayWidth
        height: host.overlayHeight(naturalHeight)
        radius: Theme.radiusL
        clip: true
        color: Material.background
        border.width: 1
        border.color: Theme.cardBorder
    }

    OverlayRect {
        id: placeboSettingsRect
        opacity: 0.0
        visible: opacity && !host.useSeparateWindows
        naturalHeight: 650
        Loader {
            anchors.fill: parent
            id: placeboSettingsLoader
            sourceComponent: host.placeboComponent
        }
    }
    OverlayRect {
        id: displaySettingsRect
        opacity: 0.0
        naturalHeight: displaySettingsLoader.item && displaySettingsLoader.item.gridHeight > 0
                       ? Math.max(500, displaySettingsLoader.item.gridHeight + 140) : 500
        visible: opacity && !host.useSeparateWindows
        Loader {
            anchors.fill: parent
            id: displaySettingsLoader
            sourceComponent: host.displayComponent
        }
    }
    OverlayRect {
        id: colorMappingSettingsRect
        opacity: 0.0
        naturalHeight: 600
        visible: opacity && !host.useSeparateWindows
        Loader {
            anchors.fill: parent
            id: colorMappingSettingsLoader
            sourceComponent: host.colorMappingComponent
        }
    }

    // Dimmed backdrop behind the page panel; a click outside closes it.
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.45)
        opacity: pageRect.opacity
        visible: pageRect.visible
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onClicked: host.closeTop()
            onWheel: (wheel) => wheel.accepted = true
        }
    }

    // Header + page, shared by the in-scene panel and the OpenGL window.
    component PagePanel: FocusScope {
        id: pagePanel
        property alias loader: innerLoader
        signal closeClicked()

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back
                    || (event.key === Qt.Key_O && (event.modifiers & Qt.ControlModifier))) {
                pagePanel.closeClicked();
                event.accepted = true;
            }
        }

        Rectangle {
            id: pageHeader
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 52 * Theme.s
            color: Theme.surface1
            Label {
                anchors.left: parent.left
                anchors.leftMargin: Theme.space6
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: pageClose.left
                text: host.pageTitle
                font.pixelSize: Theme.fontTitle
                font.weight: Theme.weightSemibold
                color: Theme.text
                elide: Text.ElideRight
            }
            Row {
                id: pageClose
                anchors.right: parent.right
                anchors.rightMargin: Theme.space3
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.space3
                GlyphHint {
                    anchors.verticalCenter: parent.verticalCenter
                    action: "back"
                    label: qsTr("Back")
                    visible: true // glyph or "Esc" keycap, following the last input
                }
                ToolButton {
                    anchors.verticalCenter: parent.verticalCenter
                    focusPolicy: Qt.NoFocus
                    // SVG icon instead of a "✕" glyph (glyphs depend on the system font)
                    icon.source: "qrc:/icons/close.svg"
                    icon.color: Theme.textSubtle
                    icon.width: Theme.iconM
                    icon.height: Theme.iconM
                    display: AbstractButton.IconOnly
                    Accessible.name: qsTr("Close")
                    onClicked: pagePanel.closeClicked()
                }
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.cardBorder
            }
        }
        Loader {
            id: innerLoader
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: pageHeader.bottom
            anchors.bottom: parent.bottom
            focus: true
        }
    }

    Rectangle {
        id: pageRect
        opacity: 0.0
        visible: opacity > 0 && !host.useSeparateWindows
        anchors.centerIn: parent
        width: host.overlayWidth
        height: Math.max(300, host.height * 0.85)
        radius: Theme.radiusL
        clip: true
        color: Theme.bg
        border.width: 1
        border.color: Theme.cardBorder
        Behavior on opacity { NumberAnimation { duration: Theme.animFast } }

        PagePanel {
            id: inScenePage
            anchors.fill: parent
            onCloseClicked: host.closeTop()
        }
    }

    Window {
        id: separateDisplaySettingsWindow
        visible: host.useSeparateWindows && displaySettingsRect.opacity > 0.0
        transientParent: Chiaki.window
        flags: Qt.Dialog | Qt.FramelessWindowHint
        color: Material.background
        modality: Qt.NonModal
        x: Math.round(host.mapToGlobal(0, 0).x)
        y: Math.round(host.mapToGlobal(0, 0).y)
        width: Math.round(host.width)
        height: separateDisplaySettingsLoader.item ? Math.min(Math.round(host.height), Math.round(separateDisplaySettingsLoader.item.gridHeight + 140)) : 500
        onVisibleChanged: if (visible) requestActivate()

        Shortcut {
            sequence: "Ctrl+O"
            onActivated: host.closeTop()
        }

        Shortcut {
            sequences: [StandardKey.Cancel]
            onActivated: host.closeTop()
        }

        Loader {
            anchors.fill: parent
            id: separateDisplaySettingsLoader
            sourceComponent: host.displayComponent
        }
    }

    Window {
        id: separatePlaceboSettingsWindow
        visible: host.useSeparateWindows && placeboSettingsRect.opacity > 0.0
        transientParent: Chiaki.window
        flags: Qt.Dialog | Qt.FramelessWindowHint
        color: Material.background
        modality: Qt.NonModal
        x: Math.round(host.mapToGlobal(0, 0).x)
        y: Math.round(host.mapToGlobal(0, 0).y)
        width: Math.round(host.width)
        height: Math.min(Math.round(host.height), 650)
        onVisibleChanged: if (visible) requestActivate()

        Shortcut {
            sequence: "Ctrl+O"
            onActivated: host.closeTop()
        }

        Shortcut {
            sequences: [StandardKey.Cancel]
            onActivated: host.closeTop()
        }

        Loader {
            anchors.fill: parent
            id: separatePlaceboSettingsLoader
            sourceComponent: host.placeboComponent
        }
    }

    Window {
        id: separateColorMappingSettingsWindow
        visible: host.useSeparateWindows && colorMappingSettingsRect.opacity > 0.0
        transientParent: Chiaki.window
        flags: Qt.Dialog | Qt.FramelessWindowHint
        color: Material.background
        modality: Qt.NonModal
        x: Math.round(host.mapToGlobal(0, 0).x)
        y: Math.round(host.mapToGlobal(0, 0).y)
        width: Math.round(host.width)
        height: Math.min(Math.round(host.height), 600)
        onVisibleChanged: if (visible) requestActivate()

        Shortcut {
            sequence: "Ctrl+O"
            onActivated: host.closeTop()
        }

        Shortcut {
            sequences: [StandardKey.Cancel]
            onActivated: host.closeTop()
        }

        Loader {
            anchors.fill: parent
            id: separateColorMappingSettingsLoader
            sourceComponent: host.colorMappingComponent
        }
    }

    Window {
        id: separatePageWindow
        visible: host.useSeparateWindows && pageRect.opacity > 0.0
        transientParent: Chiaki.window
        flags: Qt.Dialog | Qt.FramelessWindowHint
        color: Theme.bg
        modality: Qt.NonModal
        x: Math.round(host.mapToGlobal(0, 0).x + (host.width - width) / 2)
        y: Math.round(host.mapToGlobal(0, 0).y + (host.height - height) / 2)
        width: Math.round(host.overlayWidth)
        height: Math.round(Math.max(300, host.height * 0.85))
        onVisibleChanged: {
            if (visible) {
                requestActivate();
                Qt.callLater(host.focusPage);
            }
        }

        PagePanel {
            id: windowPage
            anchors.fill: parent
            focus: true
            onCloseClicked: host.closeTop()
        }
    }
}
