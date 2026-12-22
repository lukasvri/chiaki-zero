import QtQuick

import org.streetpea.chiaking

import "../controls" as C

// Brightest value of the HDR screen in nits (settings/display_target_peak, 0 = Auto), for Settings > Picture
// and the in-stream panel. A value from an older version that is not in the list stays selectable.
C.ComboBox {
    id: combo
    readonly property int stored: Chiaki.settings.displayTargetPeak
    property var peaks: [0, 400, 600, 800, 1000, 1500, 2000]

    function follow() {
        if (peaks.indexOf(stored) < 0)
            peaks = peaks.concat(stored).sort((a, b) => a - b);
        currentIndex = peaks.indexOf(stored);
    }
    width: parent ? parent.width : implicitWidth
    model: peaks.map((nits) => nits > 0 ? qsTr("%1 nits").arg(nits) : qsTr("Auto"))
    onStoredChanged: follow()
    Component.onCompleted: follow()
    onActivated: (index) => Chiaki.settings.displayTargetPeak = peaks[index]
}
