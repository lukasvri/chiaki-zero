import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "."

// One setting: title, help text and badges on the left, the control on the right.
//
//   SettingRow {
//       rowId: "matchRefresh"; title: qsTr("Match display refresh rate"); help: qsTr("...")
//       applies: "live"; value: Chiaki.settings.matchRefresh; defaultValue: true
//       onResetRequested: Chiaki.settings.matchRefresh = defaultValue
//       stepEnabled: true; onStepRequested: (dir) => Chiaki.settings.matchRefresh = dir > 0
//       C.CheckBox { ... }            // the control (default property)
//   }
//
// Keyboard / controller contract: the row is a FocusScope around its control, which stays in the
// normal focus chain (Up/Down handled by the C.* controls). Left/Right that the control does not
// accept reach the row: with stepEnabled the row emits stepRequested(-1 / +1) and accepts them.
// Delete/Backspace or controller Square (Key_No), when not accepted by the control, emit
// resetRequested() while the row is modified.
//
// The control shows the saved selection. Compare it with a named profile or a different suggested
// value under the help text. location ("home" | "away"): a Home / Away pill next to the title for
// settings that exist once per place. note: an extra caption under the help (status, warnings).
// When the row is narrower than 760*s (big Windows scaling) the control moves under the text.
FocusScope {
    id: row

    property string title: ""
    property string help: ""
    property string rowId: ""
    property string applies: ""             // "live" | "next" | "restart" | ""
    property string defaultText: ""         // shown as "Default: <text>"
    property string overrideKey: ""         // chiaki_exp.txt key, e.g. "CHIAKI_EXP_PACING"
    property var value: undefined
    property var defaultValue: undefined
    property bool modified: value !== undefined && defaultValue !== undefined && !valuesEqual(value, defaultValue)
    property bool stepEnabled: false
    property real controlWidth: 340 * Theme.s
    property var recommendedValue: undefined
    property string recommendedText: ""
    property string recommendedSource: ""   // "" = "Recommended"; else e.g. the chosen profile name
    property string recommendedReason: ""   // why the recommendation fits this PC (SystemAdvice.js), always shown
    property string location: ""            // "" | "home" | "away"
    property string note: ""
    property color noteColor: Theme.textSubtle
    readonly property bool recommendedMatches: recommendedValue !== undefined && value !== undefined
                                               && valuesEqual(value, recommendedValue)
    readonly property bool stacked: width > 0 && width < 760 * Theme.s
    default property alias control: controlHolder.data

    readonly property string overrideValue: overrideKey.length > 0
        ? (Chiaki.settings.experimentOverridesRevision, Chiaki.settings.experimentOverride(overrideKey))
        : ""
    readonly property bool overridden: overrideValue.length > 0

    signal resetRequested()
    signal stepRequested(int dir)

    function valuesEqual(a, b) {
        if (typeof a === "number" && typeof b === "number")
            return Math.abs(a - b) < 1e-6;
        return a == b;
    }
    // Focus the row's first focusable control (used by SettingsPage.focusRow and mouse clicks).
    function focusControl() {
        const item = row.nextItemInFocusChain(true);
        if (item && isAncestorOf(item))
            item.forceActiveFocus(Qt.TabFocusReason);
        else
            row.forceActiveFocus(Qt.TabFocusReason);
    }
    function isAncestorOf(item) {
        let current = item;
        while (current) {
            if (current === row)
                return true;
            current = current.parent;
        }
        return false;
    }
    // Short accent flash, e.g. after jumping here from search.
    function highlight() {
        flash.restart();
    }

    Layout.fillWidth: true
    implicitWidth: content.implicitWidth + 2 * Theme.space3
    implicitHeight: content.implicitHeight + 2 * Theme.space2

    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Right:
            if (row.stepEnabled) {
                row.stepRequested(event.key === Qt.Key_Left ? -1 : 1);
                event.accepted = true;
            }
            break;
        case Qt.Key_Delete:
        case Qt.Key_Backspace:
        case Qt.Key_No:             // controller Square
            if (row.modified) {
                row.resetRequested();
                event.accepted = true;
            }
            break;
        }
    }

    Rectangle {
        id: frame
        anchors.fill: parent
        radius: Theme.radiusS
        color: row.activeFocus ? Theme.accentSubtle : (rowHover.hovered ? Theme.rowHover : "transparent")
        border.width: row.activeFocus ? Theme.focusWidth : 0
        border.color: Theme.accent
        Behavior on color {
            enabled: row.visible
            ColorAnimation { duration: Theme.animFast }
        }

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Theme.accent
            opacity: 0
            SequentialAnimation on opacity {
                id: flash
                running: false
                NumberAnimation { to: 0.35; duration: Theme.animMed }
                NumberAnimation { to: 0; duration: 2 * Theme.animSlow }
            }
        }
    }
    HoverHandler { id: rowHover }
    TapHandler {
        // Clicking the text part focuses the control (clicks on the control itself go to the control).
        onTapped: if (!row.activeFocus) row.focusControl()
    }

    GridLayout {
        id: content
        anchors.fill: parent
        anchors.leftMargin: Theme.space3
        anchors.rightMargin: Theme.space3
        anchors.topMargin: Theme.space2
        anchors.bottomMargin: Theme.space2
        columns: row.stacked ? 1 : 2
        columnSpacing: Theme.space6
        rowSpacing: Theme.space2

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: Theme.spaceHalf

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space2
                Label {
                    text: row.title
                    font.pixelSize: Theme.fontLabel
                    font.weight: Theme.weightMedium
                    color: row.enabled ? Theme.text : Theme.textDisabled
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                    Layout.maximumWidth: implicitWidth + 1
                }
                LocationBadge {
                    location: row.location
                    Layout.alignment: Qt.AlignVCenter
                }
                ApplyBadge {
                    applies: row.applies
                    Layout.alignment: Qt.AlignVCenter
                }
                IconButton {
                    id: resetButton
                    visible: row.modified
                    size: Math.round(28 * Theme.s)
                    iconSize: Theme.iconS
                    iconSource: "qrc:/icons/reset.svg"
                    onClicked: row.resetRequested()
                    tooltip: row.recommendedSource.length > 0 && row.defaultText.length > 0
                        && row.valuesEqual(row.defaultValue, row.recommendedValue)
                        ? qsTr("Restore %1 (%2)").arg(row.recommendedSource).arg(row.defaultText)
                        : row.defaultText.length > 0
                        ? qsTr("Reset to default (%1)").arg(row.defaultText)
                        : qsTr("Reset to default")
                }
                Item { Layout.fillWidth: true }
            }
            Label {
                visible: text.length > 0
                text: row.help
                font.pixelSize: Theme.fontSmall
                lineHeight: Theme.lineHeightBody
                color: row.enabled ? Theme.textSubtle : Theme.textDisabled
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: text.length > 0
                text: row.note
                font.pixelSize: Theme.fontSmall
                lineHeight: Theme.lineHeightBody
                color: row.noteColor
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            RecommendedBadge {
                visible: !row.overridden && row.recommendedText.length > 0
                    && row.recommendedValue !== undefined && row.value !== undefined
                    && (row.recommendedSource.length > 0 || !row.recommendedMatches)
                suggestion: row.recommendedText
                isDefault: row.defaultValue !== undefined && row.valuesEqual(row.defaultValue, row.recommendedValue)
                defaultText: row.defaultText
                Layout.fillWidth: true
                matches: row.recommendedMatches
                source: row.recommendedSource
                Layout.topMargin: 2
            }
            Label {
                visible: !row.overridden && row.recommendedReason.length > 0
                text: qsTr("For this PC: %1").arg(row.recommendedReason)
                textFormat: Text.PlainText
                font.pixelSize: Theme.fontCaption
                color: row.enabled ? Theme.textSubtle : Theme.textDisabled
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            Label {
                visible: row.defaultText.length > 0 && !row.overridden && row.recommendedText.length === 0
                text: qsTr("Default: %1").arg(row.defaultText)
                font.pixelSize: Theme.fontCaption
                color: Theme.textMuted
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Label {
                visible: row.overridden
                text: qsTr("Overridden by chiaki_exp.txt: %1").arg(row.overrideValue)
                font.pixelSize: Theme.fontCaption
                font.weight: Theme.weightSemibold
                color: Theme.warning
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }

        Item {
            id: controlHolder
            Layout.preferredWidth: row.stacked ? Math.min(content.width, Math.max(row.controlWidth, 480 * Theme.s))
                                               : row.controlWidth
            Layout.preferredHeight: childrenRect.height
            Layout.alignment: row.stacked ? (Qt.AlignVCenter | Qt.AlignLeft) : (Qt.AlignVCenter | Qt.AlignRight)
        }
    }
}
