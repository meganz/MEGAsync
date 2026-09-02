import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Dialogs

import common

import components.buttons
import components.textFields

import syncs
import SyncsComponents

FocusScope {
    id: root

    readonly property int textEditMargin: 2

    property alias chosenPath: folderItem.text
    property alias folderField: folderItem
    property alias title: folderItem.title
    property alias leftIconSource: folderItem.leftIconSource

    property Sizes sizes: Sizes {}

    signal buttonClicked
    signal pressed

    implicitHeight: folderItem.height

    TextField {
        id: folderItem

        anchors {
            left: parent.left
            right: changeButtonItem.left
            top: parent.top
            rightMargin: textEditMargin
        }
        leftIconColor: enabled ? ColorTheme.iconSecondary : ColorTheme.iconDisabled
        textField.readOnly: true
        toolTip {
            leftIconSource: leftIconSource
            timeout: 5000
        }

        onPressed: {
            root.pressed()
        }
    }

    SecondaryButton {
        id: changeButtonItem

        height: folderItem.textField.height
        anchors {
            right: parent.right
            bottom: folderItem.bottom
            bottomMargin: folderItem.hint.visible ?  folderItem.hint.height + sizes.hintTextMargin : 0
        }
        focus: true
        text: Strings.choose
        onClicked: {
            root.buttonClicked();
        }
    }
}
