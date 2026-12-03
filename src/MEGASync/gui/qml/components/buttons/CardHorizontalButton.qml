import QtQuick
import QtQuick.Layouts

import common

import components.texts as Texts
import components.images

CardButton {
    id: root

    readonly property int horizontalMargin: 24
    readonly property int verticalMargin: 14
    readonly property int textSpacing: 4
    readonly property int titleLineHeight: 24
    readonly property int descriptionLineHeight: 16

    implicitWidth: 408
    implicitHeight: titleText.height + descriptionText.height + textSpacing + verticalMargin * 2
    width: implicitWidth
    height: implicitHeight
    Layout.preferredWidth: implicitWidth
    Layout.preferredHeight: implicitHeight
    Layout.fillWidth: true
    imageSourceSize: Qt.size(48, 48)

    Row {
        id: mainRow

        anchors {
            fill: parent
            leftMargin: horizontalMargin
            rightMargin: horizontalMargin
            topMargin: verticalMargin
            bottomMargin: verticalMargin
        }
        spacing: 20

        SvgImage {
            id: icon

            anchors.verticalCenter: parent.verticalCenter
            source: imageSource
            sourceSize: imageSourceSize
        }

        Column {
            id: textsColumn

            width: parent.width - x
            spacing: textSpacing

            Texts.Text {
                id: titleText

                anchors {
                    left: parent.left
                    right: parent.right
                }
                text: title
                lineHeightMode: Text.FixedHeight
                lineHeight: titleLineHeight
                font {
                    pixelSize: Texts.Text.Size.MEDIUM_LARGE
                    weight: Font.Bold
                }
                textMouseArea.cursorShape: buttonCursorShape
            }

            Texts.Text {
                id: descriptionText

                anchors {
                    left: parent.left
                    right: parent.right
                }
                width: 314
                text: description
                color: ColorTheme.textSecondary
                font.pixelSize: Texts.Text.Size.SMALL
                lineHeightMode: Texts.Text.FixedHeight
                lineHeight: descriptionLineHeight
                textMouseArea.cursorShape: buttonCursorShape
            }
        }

    } // Row: mainRow

}
