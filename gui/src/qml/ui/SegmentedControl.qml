pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

import "."
import "FocusNav.js" as FocusNav

// Row of mutually exclusive options. One focus stop: Left/Right (D-pad) select and emit activated,
// Up/Down move focus like the gamepad-aware controls in controls/ (firstInFocusChain/lastInFocusChain).
// Look: a track (fill + hairline) with one sliding accent indicator under the selected segment.
FocusScope {
    id: control
    property var model: []
    property int currentIndex: -1
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false
    // Disabled entries cannot be selected (array of indices)
    property var disabledIndices: []
    // Drawn outlined instead of filled (e.g. the profile a "custom" setup is based on); -1 = none
    property int outlinedIndex: -1
    // With nothing selected (currentIndex -1, e.g. an off-grid bitrate or a custom profile), the first
    // Left/Right only highlights a segment: startIndex (the caller's nearest value), else outlinedIndex.
    // Left/Right then move the highlight and Cross / Enter applies it, so browsing with the D-pad never
    // overwrites a value that is not on the list.
    property int startIndex: -1
    property int highlightIndex: -1
    signal activated(int index)

    readonly property int count: model ? model.length : 0

    // focus came from a mouse click: no focus ring (rings are for keyboard / controller only)
    property bool mouseFocus: false

    onCurrentIndexChanged: highlightIndex = -1
    onActiveFocusChanged: {
        if (!activeFocus) {
            highlightIndex = -1;
            mouseFocus = false;
        }
    }

    function isEnabledIndex(i) {
        return i >= 0 && i < count && (!disabledIndices || disabledIndices.indexOf(i) < 0);
    }
    // activated() is emitted first; currentIndex is only written when the handler did not already
    // move it there (e.g. through a binding on the setting), so a `currentIndex: <binding>` survives.
    function select(i) {
        if (!isEnabledIndex(i))
            return;
        highlightIndex = -1;
        activated(i);
        if (currentIndex !== i)
            currentIndex = i;
    }
    function nextEnabled(from, dir) {
        let i = from;
        for (let n = 0; n < count; ++n) {
            i += dir;
            if (i < 0 || i >= count)
                return -1;
            if (isEnabledIndex(i))
                return i;
        }
        return -1;
    }
    function step(dir) {
        if (currentIndex < 0 || !isEnabledIndex(currentIndex)) {
            // nothing selected: move a highlight only (applied with Cross / Enter)
            let i = -1;
            if (highlightIndex >= 0)
                i = nextEnabled(highlightIndex, dir);
            else if (isEnabledIndex(startIndex))
                i = startIndex;
            else if (isEnabledIndex(outlinedIndex))
                i = outlinedIndex;
            else
                i = nextEnabled(dir > 0 ? -1 : count, dir);
            if (i < 0)
                return highlightIndex >= 0; // at the end: stay on the row
            highlightIndex = i;
            return true;
        }
        const i = nextEnabled(currentIndex, dir);
        if (i < 0)
            return false;
        select(i);
        return true;
    }

    FontMetrics {
        id: segmentFont
        font.pixelSize: Theme.fontBody
        font.weight: Theme.weightSemibold
    }
    readonly property real naturalSegmentWidth: {
        let w = 0;
        for (let i = 0; i < count; ++i)
            w = Math.max(w, segmentFont.advanceWidth(String(model[i])));
        return Math.ceil(w) + 2 * Theme.space4;
    }

    activeFocusOnTab: true
    implicitWidth: naturalSegmentWidth * count + 2 * inset
    implicitHeight: Theme.controlHeight

    // track padding around the segments
    readonly property real inset: 2
    readonly property real segmentWidth: count > 0 ? (width - 2 * inset) / count : 0

    Keys.onPressed: (event) => {
        control.mouseFocus = false;
        switch (event.key) {
        case Qt.Key_Left:
            if (control.step(-1) || !control.sendOutput)
                event.accepted = true;
            break;
        case Qt.Key_Right:
            if (control.step(1) || !control.sendOutput)
                event.accepted = true;
            break;
        case Qt.Key_Return:
        case Qt.Key_Enter:
        case Qt.Key_Space:
        case Qt.Key_Yes:
            if (control.highlightIndex >= 0) {
                control.select(control.highlightIndex);
                event.accepted = true;
            }
            break;
        case Qt.Key_Escape:
        case Qt.Key_Back:
        case Qt.Key_No:
            if (control.highlightIndex >= 0) {
                control.highlightIndex = -1;
                event.accepted = true;
            }
            break;
        case Qt.Key_Up:
        case Qt.Key_Down:
            FocusNav.handleUpDown(control, event);
            break;
        }
    }

    // track
    Rectangle {
        id: frame
        anchors.fill: parent
        radius: Theme.radiusS
        color: Theme.fill
        border.width: 1
        border.color: control.activeFocus ? Theme.strokeStrong : Theme.stroke
        opacity: control.enabled ? 1.0 : 0.5
    }

    // sliding indicator under the selected segment
    Rectangle {
        id: indicator
        readonly property bool shown: control.currentIndex >= 0 && control.currentIndex < control.count
        visible: shown
        x: control.inset + Math.max(0, control.currentIndex) * control.segmentWidth
        y: control.inset
        width: control.segmentWidth
        height: control.height - 2 * control.inset
        radius: Theme.radiusS - control.inset
        color: !control.enabled ? Theme.fillSelected
             : (control.isEnabledIndex(control.currentIndex) ? Theme.accent : Theme.alpha(Theme.accent, 0.35))
        Behavior on x {
            enabled: control.visible && indicator.shown
            NumberAnimation { duration: Theme.animFast; easing.type: Theme.easeOut }
        }
        Behavior on width {
            enabled: control.visible && indicator.shown
            NumberAnimation { duration: Theme.animFast; easing.type: Theme.easeOut }
        }
    }

    Row {
        id: segmentRow
        anchors.fill: parent
        anchors.margins: control.inset
        Repeater {
            model: control.model
            delegate: Rectangle {
                id: segment
                required property int index
                required property var modelData
                readonly property bool selected: index === control.currentIndex
                readonly property bool usable: control.isEnabledIndex(index) && control.enabled
                readonly property bool outlined: !selected && index === control.outlinedIndex
                // D-pad highlight while nothing is selected (Cross / Enter applies it)
                readonly property bool highlighted: !selected && index === control.highlightIndex && control.activeFocus
                width: control.segmentWidth
                height: segmentRow.height
                radius: Theme.radiusS - control.inset
                border.width: outlined || highlighted ? Theme.focusWidth : 0
                border.color: highlighted ? Theme.focusRing : Theme.accent
                color: selected ? "transparent"
                                : (highlighted ? Theme.accentSubtle
                                               : (segmentMouse.pressed && usable ? Theme.fillPressed
                                                  : (segmentMouse.containsMouse && usable ? Theme.fillHover : "transparent")))
                Behavior on color {
                    enabled: control.visible
                    ColorAnimation { duration: Theme.animFast }
                }

                Label {
                    id: segmentText
                    anchors.centerIn: parent
                    width: Math.max(0, segment.width - 2 * Theme.space2)
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: Theme.fontCaption
                    text: segment.modelData
                    font.pixelSize: Theme.fontBody
                    font.weight: Theme.weightSemibold
                    color: !segment.usable ? Theme.textDisabled
                                           : (segment.selected ? Theme.textOnAccent : Theme.text)
                }
                MouseArea {
                    id: segmentMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: segment.usable
                    onClicked: {
                        if (!control.activeFocus)
                            control.mouseFocus = true;
                        control.forceActiveFocus(Qt.MouseFocusReason);
                        control.select(segment.index);
                    }
                }
            }
        }
    }

    // keyboard / controller focus
    FocusRing {
        target: frame
        shown: control.activeFocus && !control.mouseFocus && control.highlightIndex < 0
    }
}
