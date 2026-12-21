import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "."

// Notification cards (bottom right above the hint bar, clear of the header and the first console row;
// top centre and compact on the connect/stream screens so they stay off the video centre).
// Up to 3 cards, newest on top.
//   push(level, title, text, action)   level: error | warning | info | success
//                                      action: "" | "signIn" | "retry" | "openSettings:<page>"
// Errors stay 10 s, others 6 s (paused while hovered). Cards with an action stay until used or
// closed. While streaming they hide after a while (info cards at once) and come back when the stream ends.
// Listens to Chiaki.error(title, text) (as "error") and Chiaki.notice(level, title, text, action).
// The host does not route actions itself: actionRequested(action) is handled by Main.
Item {
    id: host
    property bool compact: false
    // Set while the home screen is shown: L3 / F1 there runs the newest card's action, so that card
    // shows the glyph.
    property bool actionKeyActive: false
    // false while the stream has the mouse (cards cannot be clicked): no buttons on the cards
    property bool interactive: true
    property int maxVisible: 3
    readonly property int count: cards.count
    readonly property var latestActionable: {
        for (let i = 0; i < cards.count; ++i) {
            const c = cards.get(i);
            if (c.action)
                return { uid: c.uid, action: c.action, label: actionLabel(c.action), title: c.title };
        }
        return null;
    }

    signal actionRequested(string action)

    property int nextUid: 1
    property var deferred: []

    function levelColor(level) {
        switch (level) {
        case "error": return Theme.danger;
        case "warning": return Theme.warning;
        case "success": return Theme.success;
        default: return Theme.accent;
        }
    }
    function levelIcon(level) {
        switch (level) {
        case "error": return "qrc:/icons/error.svg";
        case "warning": return "qrc:/icons/warning.svg";
        case "success": return "qrc:/icons/success.svg";
        default: return "qrc:/icons/info.svg";
        }
    }
    function actionLabel(action) {
        if (action === "signIn")
            return Chiaki.settings.psnAccountId ? qsTr("Sign in again") : qsTr("Sign in");
        if (action === "retry")
            return qsTr("Try again");
        if (action.startsWith("openSettings"))
            return qsTr("Open settings");
        return "";
    }

    function push(level, title, text, action) {
        level = level || "info";
        title = title || "";
        text = text || "";
        action = action || "";
        if (!title && !text)
            return;
        console.log("[notify]", level, title, "-", text, action ? "(action " + action + ")" : "");
        // The same message again: move it to the top and restart its timer.
        for (let i = 0; i < cards.count; ++i) {
            const c = cards.get(i);
            if (c.title === title && c.text === text) {
                cards.remove(i);
                break;
            }
        }
        cards.insert(0, { uid: nextUid++, level: level, title: title, text: text, action: action,
                          sticky: action.length > 0 });
        // Over the limit: drop the oldest card without an action first.
        while (cards.count > maxVisible) {
            let drop = cards.count - 1;
            for (let i = cards.count - 1; i > 0; --i) {
                if (!cards.get(i).sticky) {
                    drop = i;
                    break;
                }
            }
            cards.remove(drop);
        }
    }

    function indexOfUid(uid) {
        for (let i = 0; i < cards.count; ++i) {
            if (cards.get(i).uid === uid)
                return i;
        }
        return -1;
    }
    function dismiss(uid) {
        const i = indexOfUid(uid);
        if (i >= 0)
            cards.remove(i);
    }
    function dismissAll() {
        cards.clear();
        deferred = [];
    }
    // Run a card's action and close it.
    function trigger(uid) {
        const i = indexOfUid(uid);
        if (i < 0)
            return;
        const action = cards.get(i).action;
        cards.remove(i);
        if (action)
            host.actionRequested(action);
    }
    // A card with an action timed out while streaming: show it again on the home screen.
    function defer(uid) {
        const i = indexOfUid(uid);
        if (i < 0)
            return;
        const c = cards.get(i);
        const list = deferred.slice();
        list.push({ level: c.level, title: c.title, text: c.text, action: c.action });
        deferred = list;
        cards.remove(i);
    }

    onCompactChanged: {
        if (compact) {
            // Tips such as "Update available" wait for the home screen, so they never lie over a starting stream.
            for (let i = cards.count - 1; i >= 0; --i) {
                const c = cards.get(i);
                if (c.level === "info" && c.sticky)
                    defer(c.uid);
            }
        } else if (deferred.length > 0) {
            const list = deferred;
            deferred = [];
            for (let i = 0; i < list.length; ++i)
                push(list[i].level, list[i].title, list[i].text, list[i].action);
        }
    }

    function copyText(text) {
        clipboardHelper.text = text;
        clipboardHelper.selectAll();
        clipboardHelper.copy();
        clipboardHelper.text = "";
    }

    TextEdit {
        id: clipboardHelper
        visible: false
    }

    Connections {
        target: Chiaki
        function onError(title, text) {
            host.push("error", title, text, "");
        }
        function onNotice(level, title, text, action) {
            host.push(level, title, text, action);
        }
    }

    ListModel {
        id: cards
    }

    ListView {
        id: list
        interactive: false
        spacing: Theme.space2
        width: host.compact ? Math.min(Math.round(460 * Theme.s), host.width - 2 * Theme.space4)
                            : Math.min(Math.round(440 * Theme.s), host.width - 2 * Theme.space6)
        height: contentHeight
        anchors {
            top: host.compact ? parent.top : undefined
            bottom: host.compact ? undefined : parent.bottom
            topMargin: Theme.space4
            // clear of the hint bar of the home screen and the settings pages
            bottomMargin: Math.round(Theme.barHeight) + Theme.space4
        }
        x: host.compact ? Math.round((host.width - width) / 2) : host.width - width - Theme.space6
        model: cards

        add: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.animMed }
                NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.animMed; easing.type: Theme.easeOut }
            }
        }
        remove: Transition {
            NumberAnimation { property: "opacity"; to: 0; duration: Theme.animFast }
        }
        displaced: Transition {
            NumberAnimation { property: "y"; duration: Theme.animMed; easing.type: Theme.easeOut }
        }

        // The card is laid out with plain positioners (no Layouts): a wrapped Label inside a Layout
        // reports the height of its unwrapped text, which let long texts and the action buttons
        // spill out of the card. Here the card height follows the text column.
        delegate: Rectangle {
            id: card
            required property int uid
            required property string level
            required property string title
            required property string text
            required property string action
            required property bool sticky
            required property int index

            readonly property color levelColor: host.levelColor(level)
            readonly property bool hovered: cardHover.hovered
            // Errors 10 s, others 6 s. Cards with an action stay (on the home screen).
            readonly property int lifetime: level === "error" ? 10000 : 6000
            readonly property bool timed: !sticky || host.compact
            readonly property int duration: sticky ? 15000 : lifetime
            property real remaining: 1.0

            readonly property real pad: host.compact ? Theme.space3 : Theme.space4
            readonly property real badgeSize: Math.round((host.compact ? 26 : 32) * Theme.s)

            width: ListView.view.width
            implicitHeight: Math.max(levelBadge.height, textColumn.height) + 2 * pad
            height: implicitHeight
            radius: Theme.radiusM
            color: Theme.surface2
            border.width: 1
            border.color: Theme.strokeStrong

            function expire() {
                if (card.sticky)
                    host.defer(card.uid);
                else
                    host.dismiss(card.uid);
            }

            Elevation {
                level: 2
            }

            HoverHandler {
                id: cardHover
            }

            // Home screen: the time-left bar runs down (paused while hovered).
            NumberAnimation on remaining {
                id: lifeAnim
                running: card.timed && !host.compact
                paused: running && card.hovered
                from: 1.0
                to: 0.0
                duration: card.duration
                onFinished: card.expire()
            }
            // Over a stream (compact): one timer, nothing animates per frame on top of the video.
            Timer {
                interval: card.duration
                running: card.timed && host.compact && !card.hovered
                onTriggered: card.expire()
            }

            // level stripe (inset, so it stays inside the rounded corners)
            Rectangle {
                x: Theme.space2
                y: Theme.space3
                width: 3
                height: Math.max(0, card.height - 2 * Theme.space3)
                radius: 1.5
                color: card.levelColor
            }

            // time left (home screen only)
            Rectangle {
                x: card.radius
                y: card.height - height - 1
                height: 2
                width: Math.max(0, (card.width - 2 * card.radius) * card.remaining)
                radius: 1
                color: card.levelColor
                opacity: 0.6
                visible: card.timed && !host.compact
            }

            Rectangle {
                id: levelBadge
                x: card.pad + Theme.space1
                y: card.pad
                width: card.badgeSize
                height: card.badgeSize
                radius: width / 2
                color: Theme.alpha(card.levelColor, 0.18)
                Icon {
                    anchors.centerIn: parent
                    size: Math.round(card.badgeSize * 0.62)
                    source: host.levelIcon(card.level)
                    color: card.levelColor
                }
            }

            Column {
                id: textColumn
                x: levelBadge.x + levelBadge.width + Theme.space3
                y: card.pad
                width: Math.max(0, closeButton.x - Theme.space2 - x)
                spacing: Theme.space1

                Label {
                    width: parent.width
                    visible: text.length > 0
                    text: card.title
                    font.pixelSize: host.compact ? Theme.fontBody : Theme.fontLabel
                    font.weight: Theme.weightSemibold
                    color: Theme.text
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
                Label {
                    width: parent.width
                    visible: text.length > 0
                    text: card.text
                    font.pixelSize: host.compact ? Theme.fontSmall : Theme.fontBody
                    lineHeight: Theme.lineHeightBody
                    color: Theme.textSubtle
                    wrapMode: Text.Wrap
                    maximumLineCount: host.compact ? 3 : 8
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }

                // spacer above the buttons
                Item {
                    width: 1
                    height: Theme.space1
                    visible: buttonFlow.visible
                }
                Flow {
                    id: buttonFlow
                    width: parent.width
                    spacing: Theme.space2
                    visible: actionButton.visible || copyButton.visible

                    AppButton {
                        id: actionButton
                        width: Math.min(implicitWidth, buttonFlow.width)
                        visible: card.action.length > 0 && !host.compact && host.interactive
                        kind: "secondary"
                        text: host.actionLabel(card.action)
                        glyph: host.actionKeyActive && host.latestActionable
                               && host.latestActionable.uid === card.uid ? "l3" : ""
                        focusPolicy: Qt.NoFocus
                        onClicked: host.trigger(card.uid)
                    }
                    AppButton {
                        id: copyButton
                        width: Math.min(implicitWidth, buttonFlow.width)
                        visible: card.level === "error" && host.interactive
                        kind: "tertiary"
                        text: copied ? qsTr("Copied") : qsTr("Copy")
                        focusPolicy: Qt.NoFocus
                        property bool copied: false
                        onClicked: {
                            host.copyText(card.title + "\n" + card.text);
                            copied = true;
                        }
                    }
                }
            }

            IconButton {
                id: closeButton
                x: card.width - width - Theme.space2
                y: Theme.space2
                size: Math.round(28 * Theme.s)
                iconSize: Theme.iconS
                iconSource: "qrc:/icons/close.svg"
                tooltip: qsTr("Close")
                onClicked: host.dismiss(card.uid)
            }
        }
    }
}
