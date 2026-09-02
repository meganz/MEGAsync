import QtQuick
import QtQuick.Controls

import common

import components.textFields
import components.images

TextField {
    id: root

    property alias iconVisibility: iconImage.visible

    property url imageSource
    property bool readOnly: true

    height: outRect.height
    textField {
        leftPadding: 16 + image.width
        readOnly: root.readOnly
    }

    SvgImage {
        id: image

        anchors{
            left: root.left
            leftMargin: 16
        }
        height: root.outRect.height
        sourceSize: Qt.size(16 ,16)
        source: imageSource
        color: ColorTheme.iconSecondary
    }
}
