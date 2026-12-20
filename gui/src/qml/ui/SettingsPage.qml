import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import "."

// Scrollable settings page. Children (SettingCards / SettingRows / anything) go into a centred
// column. Keeps the active focus item visible while moving with keyboard / D-pad, and can jump to a
// row: focusRow("matchRefresh").
Flickable {
    id: page

    default property alias content: column.data
    property real maxContentWidth: 1100 * Theme.s
    property real sideMargin: Theme.space8
    property alias spacing: column.spacing

    contentWidth: width
    contentHeight: column.implicitHeight + 2 * Theme.space6
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

    ColumnLayout {
        id: column
        width: Math.max(0, Math.min(page.width - 2 * page.sideMargin, page.maxContentWidth))
        x: Math.round((page.width - width) / 2)
        y: Theme.space6
        spacing: Theme.space4
    }

    function containsItem(item) {
        let current = item;
        while (current) {
            if (current === page.contentItem)
                return true;
            current = current.parent;
        }
        return false;
    }
    // Outermost item inside a nested scrollable (ListView in a row), so the whole list is scrolled
    // into view instead of a delegate inside it.
    function visibilityTarget(item) {
        let target = item;
        let current = item ? item.parent : null;
        while (current && current !== page.contentItem) {
            if (current.contentY !== undefined && current.contentHeight !== undefined)
                target = current;
            current = current.parent;
        }
        return target;
    }
    function ensureVisible(item) {
        if (!item || !containsItem(item))
            return;
        const target = visibilityTarget(item);
        const margin = Theme.space4;
        const top = target.mapToItem(page.contentItem, 0, 0).y;
        const bottom = top + target.height;
        const maxY = Math.max(0, page.contentHeight - page.height);
        if (top - margin < page.contentY)
            page.contentY = Math.max(0, top - margin);
        else if (bottom + margin > page.contentY + page.height)
            page.contentY = Math.min(maxY, bottom + margin - page.height);
    }

    function findRow(parentItem, id) {
        if (!parentItem)
            return null;
        const kids = parentItem.children;
        for (let i = 0; i < kids.length; ++i) {
            const k = kids[i];
            if (k.rowId !== undefined && k.rowId === id)
                return k;
            const found = findRow(k, id);
            if (found)
                return found;
        }
        return null;
    }
    // Before a search jump: unfold every ExpertSection around the row (SettingsDialog calls this
    // before focusRow). Pages may override it for their own collapsed parts.
    function prepareRow(id) {
        const row = findRow(column, id);
        for (let p = row ? row.parent : null; p && p !== page; p = p.parent) {
            if (p.isExpertSection === true) {
                // no fold animation: the jump scrolls to the row right after this
                if (typeof p.expandInstantly === "function")
                    p.expandInstantly();
                else
                    p.expanded = true;
            }
        }
    }
    // Scroll to the SettingRow with this rowId, focus its control and flash it. Returns false if absent.
    function focusRow(id) {
        const row = findRow(column, id);
        if (!row)
            return false;
        ensureVisible(row);
        if (row.focusControl)
            row.focusControl();
        if (row.highlight)
            row.highlight();
        return true;
    }
    // Focus the first focusable item on the page (when the page is opened from a sidebar).
    function focusFirst() {
        const item = column.nextItemInFocusChain(true);
        if (item && containsItem(item)) {
            item.forceActiveFocus(Qt.TabFocusReason);
            page.contentY = 0;
            return true;
        }
        return false;
    }

    Connections {
        target: page.Window.window
        ignoreUnknownSignals: true
        function onActiveFocusItemChanged() {
            if (page.visible && page.Window.window)
                page.ensureVisible(page.Window.window.activeFocusItem);
        }
    }
}
