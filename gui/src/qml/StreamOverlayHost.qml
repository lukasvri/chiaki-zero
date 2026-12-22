import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "ui"

// In-stream overlay for pages such as the key binding editor. On the Vulkan backend it is a panel over the
// stream; on OpenGL (runtimeRendererBackend 1) with a session it is a separate frameless window.
//
// Interface (decision A8):
//   openPanel(url, props): bool - shows a page (e.g. settings/KeyboardMousePage.qml) in a centred
//       overlay panel with a title bar; Esc / Circle / the close button close it
//   closeTop(): bool          - closes the open overlay; false when none was open
//   anyOpen                   - true while an overlay is shown
//   grabInputRequested(item) / releaseInputRequested() - Main forwards these to root.grabInput /
//       root.releaseInput (they are emitted synchronously, in the same order as before)
Item {
    id: host

    readonly property bool preferSeparateWindows: Chiaki.window.runtimeRendererBackend === 1 && Chiaki.session
    property bool useSeparateWindows: false
    readonly property bool anyOpen: pageRect.opacity > 0

    // Up to 1100 px wide (48 px margin each side)
    readonly property real overlayWidth: Math.max(320, Math.min(host.width - 96, 1100))

    signal grabInputRequested(Item item)
    signal releaseInputRequested()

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
        if (!pageRect.opacity)
            return false;
        closePage();
        return true;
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
