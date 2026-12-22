// Where the notification cards are, with the real NotificationHost.qml:
//   qmltestrunner -platform offscreen -import test/qml/mock -input test/qml
import QtQuick
import QtTest

import org.streetpea.chiaking
import "../../gui/src/qml/ui"

Item {
    width: 1280
    height: 720

    NotificationHost {
        id: host
        anchors.fill: parent
    }

    TestCase {
        name: "Notifications"
        when: windowShown

        function cards() {
            for (const child of host.children)
                if (child.contentItem && child.count !== undefined)
                    return child;
            return null;
        }

        // On the home screen the cards are at the bottom, clear of the buttons at the top, also after a stream
        function test_update_card_after_stream() {
            Chiaki.notice("info", "Update available", "Version v9.0.0 is out.", "openSettings:about");
            const list = cards();
            tryCompare(list, "count", 1);
            tryVerify(() => list.height > 50);
            const y = list.y;
            verify(y > 400, "at the bottom: " + y);
            verify(y + list.height < host.height);

            host.compact = true; // a stream starts
            tryCompare(list, "count", 0);
            Chiaki.notice("warning", "Something", "over the stream", "");
            tryCompare(list, "count", 1);
            tryVerify(() => list.y > 0 && list.y < 50);
            host.dismissAll();

            host.compact = false;
            tryCompare(list, "count", 0);
        }
        function test_card_comes_back_at_the_bottom() {
            host.dismissAll();
            Chiaki.notice("info", "Update available", "Version v9.0.0 is out.", "openSettings:about");
            const list = cards();
            tryVerify(() => list.y > 400);
            const y = list.y;
            host.compact = true;
            tryCompare(list, "count", 0);
            host.compact = false;
            tryCompare(list, "count", 1);
            tryCompare(list, "y", y);
        }
    }
}
