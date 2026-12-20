import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import "."

// Folded "advanced settings" block at the bottom of a settings page. One focus stop (the header
// button, Cross / Enter toggles it); the content below is laid out but hidden, disabled and not
// focusable while folded. SettingsPage.prepareRow() unfolds it before a search jump (it looks for
// isExpertSection on the row's ancestors) through expandInstantly(), so the jump does not wait for
// the fold animation.
//
//   ExpertSection {
//       SettingCard { title: qsTr("More"); SettingRow { ... } }
//   }
//
// expanded is per page instance (false each time Settings opens, kept while the dialog stays open).
// Folding never touches `visible` of the content (the settings selftest and countRows rely on it):
// it animates Layout.maximumHeight and opacity.
ColumnLayout {
    id: section

    readonly property bool isExpertSection: true
    property bool expanded: false
    property int count: 0
    // Rows in the section that are not at their default (or are set by an experiment override), so a
    // folded section still shows that something unusual is active.
    property int changed: 0
    property var hookedRows: []
    // false while a fold should jump instead of animate (see expandInstantly)
    property bool animate: true
    // 0 = folded, 1 = open; animated between the two
    property real reveal: expanded ? 1.0 : 0.0
    default property alias content: inner.data

    Layout.fillWidth: true
    spacing: Theme.space3

    Behavior on reveal {
        enabled: section.animate && section.visible
        NumberAnimation { duration: Theme.animMed; easing.type: Theme.easeOut }
    }

    // Rows in the section that are not hidden on this PC (their own visibility; folding does not
    // touch `visible`, so this also works while folded). acc: { n, changed }.
    function countRows(item, acc) {
        const kids = item ? item.children : [];
        for (let i = 0; i < kids.length; ++i) {
            const k = kids[i];
            if (k.rowId !== undefined && k.rowId.length > 0 && k.title !== undefined) {
                if (hookedRows.indexOf(k) < 0) {
                    hookedRows.push(k);
                    k.visibleChanged.connect(section.scheduleRecount);
                    if (k.modifiedChanged)
                        k.modifiedChanged.connect(section.scheduleRecount);
                    if (k.overriddenChanged)
                        k.overriddenChanged.connect(section.scheduleRecount);
                }
                if (!k.visible)
                    continue;
                ++acc.n;
                if (k.modified === true || k.overridden === true)
                    ++acc.changed;
            } else if (k.visible) {
                countRows(k, acc);
            }
        }
    }
    function recount() {
        const acc = { n: 0, changed: 0 };
        countRows(inner, acc);
        count = acc.n;
        changed = acc.changed;
    }
    function scheduleRecount() {
        // rows can still emit while the page (and this section) is being destroyed
        if (section && typeof section.recount === "function")
            Qt.callLater(section.recount);
    }
    function toggle() {
        expanded = !expanded;
    }
    // Open without the animation (search jumps scroll to a row right after this).
    function expandInstantly() {
        if (expanded)
            return;
        animate = false;
        expanded = true;
        animate = true;
    }

    Component.onCompleted: Qt.callLater(recount)
    onVisibleChanged: if (visible) Qt.callLater(recount)
    onExpandedChanged: Qt.callLater(recount)

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: Theme.space2
        spacing: Theme.space3

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.stroke
        }
        AppButton {
            id: header
            kind: "tertiary"
            icon.source: "qrc:/icons/chevron-right.svg"
            iconRotation: section.expanded ? 90 : 0
            text: section.expanded
                  ? (section.changed > 0 ? qsTr("Hide advanced settings (%1 changed)").arg(section.changed)
                                         : qsTr("Hide advanced settings"))
                  : (section.count > 0
                     ? (section.changed > 0 ? qsTr("Show advanced settings (%1, %2 changed)").arg(section.count).arg(section.changed)
                                            : qsTr("Show advanced settings (%1)").arg(section.count))
                     : qsTr("Show advanced settings"))
            // a changed setting hidden in here is shown in the warning colour
            textColor: section.changed > 0 ? Theme.warning : "transparent"
            onClicked: section.toggle()
            Keys.onRightPressed: (event) => event.accepted = true
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.stroke
        }
    }

    ColumnLayout {
        id: inner
        Layout.fillWidth: true
        Layout.maximumHeight: section.reveal >= 1.0 ? Number.POSITIVE_INFINITY : inner.implicitHeight * section.reveal
        spacing: Theme.space4
        clip: section.reveal < 1.0
        enabled: section.expanded
        opacity: section.reveal
    }
}
