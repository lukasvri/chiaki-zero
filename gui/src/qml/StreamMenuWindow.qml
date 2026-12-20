import QtQuick
import QtQuick.Window

import org.streetpea.chiaking

import "stream"

// OpenGL backend (runtimeRendererBackend 1): QML is not drawn over the video there, so the in-stream
// panel lives in this frameless tool window at the right edge of the stream window. It hosts the
// SAME stream/StreamPanel as the Vulkan path; StreamView positions it and owns the open state.
Window {
    id: streamMenuWindow

    property bool open: false
    property bool closing: false
    property alias panel: streamPanel
    property Item streamView: null
    property var history: null

    signal closeRequested()
    signal closeAnimationFinished()

    visible: open || closing
    flags: Qt.Tool | Qt.FramelessWindowHint
    color: "transparent"
    modality: Qt.NonModal

    function focusInitialItem() {
        requestActivate();
        streamPanel.focusInitial();
    }

    onVisibleChanged: {
        if (visible)
            focusTimer.restart();
    }
    onActiveChanged: {
        if (active && visible && open && !streamPanel.activeFocus)
            focusTimer.restart();
    }
    onOpenChanged: if (open && visible) focusTimer.restart()

    // Activation of a just-shown window completes asynchronously; focus the panel after it.
    Timer {
        id: focusTimer
        interval: 0
        onTriggered: {
            if (streamMenuWindow.visible && streamMenuWindow.open)
                streamMenuWindow.focusInitialItem();
        }
    }

    StreamPanel {
        id: streamPanel
        anchors.fill: parent
        focus: true
        open: streamMenuWindow.open
        streamView: streamMenuWindow.streamView
        history: streamMenuWindow.history || ({ mbps: [], rtt: [], loss: [] })
        onCloseRequested: streamMenuWindow.closeRequested()
        onCloseAnimationFinished: streamMenuWindow.closeAnimationFinished()
    }
}
