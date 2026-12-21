import QtQuick
import QtQuick.Controls

import "."

// The row already shows the explanation and selected control. Keep this caption
// short enough for a narrow column, and wrap long profile names at high DPI.
Label {
    property string suggestion: ""
    property bool matches: false
    property string source: ""
    property bool isDefault: false
    property string defaultText: ""

    text: {
        if (source.length > 0)
            return matches ? qsTr("Matches %1 · %2").arg(source).arg(suggestion)
                           : qsTr("Custom · %1 uses %2").arg(source).arg(suggestion);
        if (isDefault && defaultText.length > 0)
            return qsTr("Default: %1").arg(defaultText);
        return qsTr("Suggested: %1").arg(suggestion);
    }
    textFormat: Text.PlainText
    wrapMode: Text.Wrap
    font.pixelSize: Theme.fontCaption
    font.weight: matches ? Theme.weightMedium : Theme.weightSemibold
    color: !enabled ? Theme.textDisabled : (matches ? Theme.textSubtle : Theme.accent)
}
