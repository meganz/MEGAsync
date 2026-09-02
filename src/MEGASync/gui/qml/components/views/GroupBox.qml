import QtQuick
import QtQuick.Controls as Qml
import QtQuick.Window

import common

import components.texts as Texts

Qml.GroupBox {
    id: root

    property int borderRadius: 12
    property int borderWidth: 1

    topInset:  20

    background: Rectangle {
        radius: borderRadius
        color: "transparent"
        border {
            width: borderWidth
            color: ColorTheme.borderStrong
        }
    }

    label: Texts.Text {
        x: root.x + borderRadius
        font {
            pixelSize: Texts.Text.Size.SMALL
            weight: Font.DemiBold
        }
        text: title
    }
}
