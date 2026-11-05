import QtQuick
import QtQuick.Controls as Qml
import common

import components.texts as Texts
import components.images

Qml.ToolTip {
    id: root

    property url leftIconSource: ""
    property int maxWidth: 778 - leftIcon.width - 2 * root.padding

    z: 10
    padding: 4

    background: Rectangle {
        id: backgroundRect

        anchors.fill: parent
        color: ColorTheme.buttonPrimary
        radius: 4

        SvgImage {
            id: leftIcon

            anchors {
                left: parent.left
                verticalCenter: parent.verticalCenter
                leftMargin: root.padding
            }
            source: leftIconSource
            color: ColorTheme.iconOnColor
            sourceSize: Qt.size(16, 16)
        }
    }

    contentItem: Item {
        id: content

        implicitWidth: textToolTip.width + leftIcon.width + root.padding
        implicitHeight: Math.max(leftIcon.width, textToolTip.height)

        Texts.Text {
            id: textToolTip

            anchors {
                left: parent.left
                top: parent.top
                leftMargin: leftIcon.width + root.padding
                rightMargin: root.padding
            }
            width: Math.min(textMetrics.width + root.padding, root.maxWidth)
            text: root.text
            color: ColorTheme.textInverse
            wrapMode: Text.Wrap
            lineHeight: Math.max(leftIcon.height, textMetrics.height)
            lineHeightMode: Text.FixedHeight
            verticalAlignment: Qt.AlignVCenter

            TextMetrics {
                id: textMetrics

                font: textToolTip.font
                text: textToolTip.text
            }
        }
    }

}
