import QtQuick

import common

import components.images
import components.menus
import components.texts as Texts

FocusScope {
    id: root

    readonly property int itemContentHorizontalPadding: 16
    property int outerHorizontalPadding: 8
    property int outerTopPadding: 0
    property int outerBottomPadding: 0

    property alias text: itemText.text
    property alias iconSource: itemImage.source
    property Colors colors: Colors {
        itemBackgroundHover: ColorTheme.textInverse
    }
    property Sizes sizes: Sizes {
        focusRadius: 4
    }

    signal triggered()

    activeFocusOnTab: true
    // At least the design width, wider when a translated text needs it.
    implicitWidth: Math.max(200, contentRow.implicitWidth
                                 + 2 * (itemContentHorizontalPadding + outerHorizontalPadding))
    implicitHeight: sizes.itemHeight + outerTopPadding + outerBottomPadding

    Accessible.role: Accessible.MenuItem
    Accessible.name: root.text
    Accessible.focusable: true
    Accessible.onPressAction: {
        root.triggered();
    }

    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Space
                || event.key === Qt.Key_Enter
                || event.key === Qt.Key_Return) {
            root.triggered();
            event.accepted = true;
        }
    }

    Rectangle {
        anchors {
            fill: parent
            leftMargin: root.outerHorizontalPadding
            rightMargin: root.outerHorizontalPadding
            topMargin: root.outerTopPadding
            bottomMargin: root.outerBottomPadding
        }
        radius: root.sizes.focusRadius
        color: mouseArea.pressed ? root.colors.itemBackgroundPressed
                                 : mouseArea.containsMouse ? root.colors.itemBackgroundHover
                                                           : root.colors.itemBackground
        border {
            width: root.activeFocus ? root.sizes.focusBorderWidth : 0
            color: root.activeFocus ? root.colors.focus : "transparent"
        }

        Row {
            id: contentRow

            anchors {
                left: parent.left
                leftMargin: root.itemContentHorizontalPadding
                verticalCenter: parent.verticalCenter
            }
            spacing: root.sizes.itemContentSpacing

            SvgImage {
                id: itemImage

                width: root.sizes.iconWidth
                height: root.sizes.iconHeight
                sourceSize: Qt.size(root.sizes.iconWidth, root.sizes.iconHeight)
                color: root.colors.icon
            }

            Texts.Text {
                id: itemText

                anchors.verticalCenter: parent.verticalCenter
                verticalAlignment: Text.AlignVCenter
                font.pixelSize: root.sizes.textFontSize
                color: root.colors.text
            }
        }
    }

    MouseArea {
        id: mouseArea

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor

        onPressed: {
            root.forceActiveFocus();
        }

        onClicked: {
            root.triggered();
        }
    }
}
