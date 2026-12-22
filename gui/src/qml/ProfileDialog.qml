import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C
import "ui"

// User profiles: switch to, create or delete a profile (a separate set of all settings).
// QmlSettings.profiles() returns ["default", <profiles...>]. The old "create new profile" marker is gone;
// the filter below only guards against an older build. Creating uses the "New profile" button and name field.
DialogView {
    id: dialog
    title: qsTr("User profiles")

    property bool creating: false
    readonly property var profileList: Array.from(Chiaki.settings.profiles).filter((p) => p !== "create new profile")
    readonly property string currentName: Chiaki.settings.currentProfile ? Chiaki.settings.currentProfile : "default"
    readonly property string selected: profileList.length > 0 ? profileList[Math.max(0, profileComboBox.currentIndex)] : "default"
    readonly property string newName: profileName.text.trim()
    // A slash would make the profile a part of another one in the registry or on disk
    readonly property bool newNameHasSlash: /[\\\/]/.test(newName)
    readonly property bool newNameValid: newName.length > 0 && newName !== "default" && !newNameHasSlash
                                         && newName !== "create new profile" && profileList.indexOf(newName) < 0
    readonly property bool canDelete: !creating && selected !== "default" && selected !== currentName
    readonly property bool deleting: canDelete && deleteBox.checked

    function displayName(name) {
        return name === "default" ? qsTr("Default") : name;
    }
    function apply() {
        if (deleting)
            Chiaki.settings.deleteProfile(selected);
        else if (creating)
            Chiaki.settings.currentProfile = newName;
        else
            Chiaki.settings.currentProfile = selected === "default" ? "" : selected;
        dialog.close();
    }

    buttonText: deleting ? qsTr("Delete profile") : creating ? qsTr("Create profile") : qsTr("Switch profile")
    buttonEnabled: deleting || (creating ? newNameValid : selected !== currentName)
    onAccepted: apply()

    Item {
        ColumnLayout {
            anchors {
                top: parent.top
                horizontalCenter: parent.horizontalCenter
                topMargin: Theme.space8
            }
            width: Math.min(parent.width - 2 * Theme.space6, 640 * Theme.s)
            spacing: Theme.space4

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textSubtle
                font.pixelSize: Theme.fontBody
                text: qsTr("Current profile: %1. Consoles, PSN sign-in and settings are stored per profile.").arg(dialog.displayName(dialog.currentName))
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space4
                enabled: !dialog.creating
                Label {
                    Layout.preferredWidth: 180 * Theme.s
                    text: qsTr("Profile")
                    font.pixelSize: Theme.fontLabel
                    font.weight: Theme.weightMedium
                    color: Theme.text
                }
                C.ComboBox {
                    id: profileComboBox
                    Layout.fillWidth: true
                    firstInFocusChain: true
                    model: dialog.profileList.map((p) => dialog.displayName(p))
                    currentIndex: Math.max(0, dialog.profileList.indexOf(dialog.currentName))
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space4
                visible: dialog.canDelete
                Label {
                    Layout.preferredWidth: 180 * Theme.s
                    text: qsTr("Delete this profile")
                    font.pixelSize: Theme.fontLabel
                    font.weight: Theme.weightMedium
                    color: Theme.text
                }
                C.CheckBox {
                    id: deleteBox
                    text: checked ? qsTr("Yes, delete it") : qsTr("No")
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space4
                visible: dialog.creating
                Label {
                    Layout.preferredWidth: 180 * Theme.s
                    text: qsTr("New profile name")
                    font.pixelSize: Theme.fontLabel
                    font.weight: Theme.weightMedium
                    color: Theme.text
                }
                C.TextField {
                    id: profileName
                    Layout.fillWidth: true
                    placeholderText: qsTr("e.g. Living room")
                    onAccepted: if (dialog.newNameValid) dialog.apply()
                }
            }

            Label {
                Layout.fillWidth: true
                visible: dialog.creating && dialog.newName.length > 0 && !dialog.newNameValid
                color: Theme.warning
                font.pixelSize: Theme.fontBody
                text: dialog.newNameHasSlash ? qsTr("The name can't contain \\ or /.") : qsTr("That name is already used.")
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: Theme.space2
                spacing: Theme.space3

                AppButton {
                    id: newButton
                    kind: "secondary"
                    text: dialog.creating ? qsTr("Cancel new profile") : qsTr("New profile…")
                    onClicked: {
                        dialog.creating = !dialog.creating;
                        deleteBox.checked = false;
                        if (dialog.creating) {
                            profileName.text = "";
                            profileName.forceActiveFocus(Qt.TabFocusReason);
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                AppButton {
                    kind: dialog.deleting ? "danger" : "primary"
                    glyph: "menu"
                    lastInFocusChain: true
                    enabled: dialog.buttonEnabled
                    text: dialog.buttonText
                    onClicked: dialog.apply()
                }
            }
        }
    }
}
