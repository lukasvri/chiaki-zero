import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C
import "ui"

DialogView {
    id: dialog
    property bool finalClosing: false
    property bool quitButtonMapping: true
    title: Chiaki.currentControllerType
    buttonText: qsTr("Save mapping")
    buttonEnabled: Chiaki.controllerMappingAltered
    onAccepted: {
        Chiaki.controllerMappingApply();
        Chiaki.controllerMappingQuit();
    }
    Component.onDestruction: {
        if(Chiaki.controllerMappingInProgress)
        {
            finalClosing = true;
            Chiaki.controllerMappingButtonQuit();
            Chiaki.controllerMappingQuit();
        }  
    }

    Item {
        // Controller Mapping
        GridLayout {
            anchors {
                top: parent.top
                horizontalCenter: parent.horizontalCenter
                topMargin: Theme.space5
            }
            columns: 3
            rowSpacing: Theme.space2
            columnSpacing: Theme.space2

        C.CheckBox {
            id: analogStickMapping
            // keys below (grid navigation), not the C.CheckBox ones
            handleKeys: false
            firstInFocusChain: true
            lastInFocusChain: false
            text: qsTr("Allow mapping analog sticks and L2/R2")
            checked: Chiaki.enableAnalogStickMapping
            onToggled: Chiaki.enableAnalogStickMapping = checked
            Keys.onPressed: (event) => {
                switch (event.key) {
                case Qt.Key_Down:
                    if (!lastInFocusChain) {
                        let item = nextItemInFocusChain();
                        if (item)
                            item.forceActiveFocus(Qt.TabFocusReason);
                        for(var i = 0; i < 5; i++)
                        {
                            let item2 = item.nextItemInFocusChain();
                            if (item)
                            {
                                item.forceActiveFocus(Qt.TabFocusReason);
                                item = item2;
                            }
                        }
                        event.accepted = true;
                    }
                    break;
                case Qt.Key_Right:
                    if (!lastInFocusChain) {
                        let item = nextItemInFocusChain();
                        if (item)
                            item.forceActiveFocus(Qt.TabFocusReason);
                        event.accepted = true;
                    }
                    break;
                case Qt.Key_Return:
                    if (visualFocus) {
                        toggle();
                        toggled();
                    }
                    event.accepted = true;
                    break;
                }
            }
        }

            Repeater {
                activeFocusOnTab: true
                id: chiakiButtons
                model: Chiaki.currentControllerMapping
                RowLayout {
                    spacing: Theme.space5

                    Label {
                        Layout.preferredWidth: Math.round(150 * Theme.s)
                        color: Theme.textSubtle
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignRight
                        text: modelData.buttonName
                    }

                    C.Button {
                        handleKeys: false
                        firstInFocusChain: false
                        lastInFocusChain: false
                        Layout.preferredHeight: Theme.controlHeightLarge
                        text: {
                            if(modelData.physicalButton.length > 0)
                                modelData.physicalButton[0]
                        }

                        Component.onDestruction: {
                            if (visualFocus) {
                                let item = nextItemInFocusChain();
                                if (item)
                                    item.forceActiveFocus(Qt.TabFocusReason);
                            }
                        }
                        Keys.onPressed: (event) => {
                            switch (event.key) {
                                case Qt.Key_Left:
                                    if (!firstInFocusChain && (((index + 1)% 3) != 0)) {
                                        let item = nextItemInFocusChain(false);
                                        if (item)
                                            item.forceActiveFocus(Qt.TabFocusReason);
                                        event.accepted = true;
                                    }
                                    break;
                                case Qt.Key_Right:
                                    if (!lastInFocusChain) {
                                        let item = nextItemInFocusChain();
                                        if (item)
                                            item.forceActiveFocus(Qt.TabFocusReason);
                                        event.accepted = true;
                                    }
                                    break;
                                case Qt.Key_Up:
                                    if (!firstInFocusChain && index > 1)
                                    {
                                        let item = nextItemInFocusChain(false);
                                        if (item)
                                            item.forceActiveFocus(Qt.TabFocusReason);
                                        let count = index == 2 ? 5 : 6;
                                        for(var i = 0; i < count; i++)
                                        {
                                            let item2 = item.nextItemInFocusChain(false);
                                            if (item)
                                            {
                                                item.forceActiveFocus(Qt.TabFocusReason);
                                                item = item2;
                                            }
                                        }
                                        event.accepted = true;
                                    }
                                    break;
                                case Qt.Key_Down:
                                    if (!lastInFocusChain && index < (chiakiButtons.count - 3)) {
                                        let item = nextItemInFocusChain();
                                        if (item)
                                            item.forceActiveFocus(Qt.TabFocusReason);
                                        for(var i = 0; i < 6; i++)
                                        {
                                            let item2 = item.nextItemInFocusChain();
                                            if (item)
                                            {
                                                item.forceActiveFocus(Qt.TabFocusReason);
                                                item = item2;
                                            }
                                        }
                                        event.accepted = true;
                                    }
                                    break;
                                case Qt.Key_Return:
                                    if (visualFocus) {
                                        clicked();
                                    }
                                    event.accepted = true;
                                    break;
                            }
                        }
                        Material.roundedScale: Material.SmallScale
                        onClicked: {
                            buttonDialog.show({
                                value: modelData.buttonValue,
                                buttonIndex: 0,
                                mappingIndex: index,
                            });
                        }
                    }

                    C.Button {
                        handleKeys: false
                        firstInFocusChain: false
                        lastInFocusChain: index == (chiakiButtons.count - 1)
                        Layout.preferredHeight: Theme.controlHeightLarge
                        text: {
                            if(modelData.physicalButton.length > 1)
                                modelData.physicalButton[1]
                        }

                        Component.onDestruction: {
                            if (visualFocus) {
                                let item = nextItemInFocusChain();
                                if (item)
                                    item.forceActiveFocus(Qt.TabFocusReason);
                            }
                        }
                        Keys.onPressed: (event) => {
                            switch (event.key) {
                                case Qt.Key_Left:
                                    if (!firstInFocusChain) {
                                        let item = nextItemInFocusChain(false);
                                        if (item)
                                            item.forceActiveFocus(Qt.TabFocusReason);
                                        event.accepted = true;
                                    }
                                    break;
                                case Qt.Key_Right:
                                    if  (!lastInFocusChain && ((index - 1) % 3) != 0) {
                                        let item = nextItemInFocusChain();
                                        if (item)
                                            item.forceActiveFocus(Qt.TabFocusReason);
                                        event.accepted = true;
                                    }
                                    break;
                                case Qt.Key_Up:
                                    if (!firstInFocusChain && index > 1) {
                                        let item = nextItemInFocusChain(false);
                                        if (item)
                                            item.forceActiveFocus(Qt.TabFocusReason);
                                        for(var i = 0; i < 6; i++)
                                        {
                                            let item2 = item.nextItemInFocusChain(false);
                                            if (item)
                                            {
                                                item.forceActiveFocus(Qt.TabFocusReason);
                                                item = item2;
                                            }
                                        }
                                        event.accepted = true;
                                    }
                                    break;
                                case Qt.Key_Down:
                                    if (!lastInFocusChain && index < (chiakiButtons.count - 3)) {
                                        let item = nextItemInFocusChain();
                                        if (item)
                                            item.forceActiveFocus(Qt.TabFocusReason);
                                        for(var i = 0; i < 6; i++)
                                        {
                                            let item2 = item.nextItemInFocusChain();
                                            if (item)
                                            {
                                                item.forceActiveFocus(Qt.TabFocusReason);
                                                item = item2;
                                            }
                                        }
                                        event.accepted = true;
                                    }
                                    break;
                                case Qt.Key_Return:
                                    if (visualFocus) {
                                        clicked();
                                    }
                                    event.accepted = true;
                                    break;
                            }
                        }
                        Material.roundedScale: Material.SmallScale
                        onClicked: {
                            buttonDialog.show({
                                value: modelData.buttonValue,
                                buttonIndex: 1,
                                mappingIndex: index,
                            });
                        }
                    }
                }
            }
        }

        AppDialog {
            id: buttonDialog
            contentWidth: Math.round(400 * Theme.s)
            property int buttonValue
            property int buttonIndex
            property int mappingIndex
            property bool resetFocus: true
            focus: false
            parent: Overlay.overlay
            x: Math.round((root.width - width) / 2)
            y: Math.round((root.height - height) / 2)
            title: qsTr("Press a button")
            modal: true
            standardButtons: Dialog.Close
            closePolicy: Popup.CloseOnPressOutside
            onOpened: {
                Chiaki.controllerMappingSelectButton();
                buttonLabel.forceActiveFocus((Qt.TabFocusReason));
            }
            onClosed: {
                if(quitButtonMapping)
                    Chiaki.controllerMappingButtonQuit();
                else
                    quitButtonMapping = true;
                if(resetFocus)
                {
                    let item = chiakiButtons.itemAt(mappingIndex)
                    if(item)
                    {
                        let item2 = item.children[buttonIndex + 1];
                        if(item2)
                            item2.forceActiveFocus(Qt.TabFocusReason);
                    }
                }
                else
                    resetFocus = true;
                buttonLabel.focus = false;
                focus = false;
            }
            Material.roundedScale: Material.MediumScale

            function show(opts) {
                buttonValue = opts.value;
                buttonIndex = opts.buttonIndex;
                mappingIndex = opts.mappingIndex;
                open();
            }

            Label {
                id: buttonLabel
                width: Math.round(400 * Theme.s)
                wrapMode: Text.Wrap
                color: Theme.textSubtle
                text: qsTr("Press a %1 button to map it to this DualSense button, or click Close.").arg(Chiaki.currentControllerType)
            }
        }

        Connections {
            target: Chiaki

            function onControllerMappingInProgressChanged()
            {
                if(!Chiaki.controllerMappingInProgress && !finalClosing)
                    dialog.close();
            }

            function onControllerMappingButtonSelected(pressedButton, chiaki_button_value, chiaki_button_name)
            {
                Chiaki.updateButton(buttonDialog.buttonValue, pressedButton, buttonDialog.buttonIndex);
                quitButtonMapping = false;
                buttonDialog.close();
            }
        }
    }
}
