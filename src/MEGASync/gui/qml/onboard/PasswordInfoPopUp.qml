import QtQuick
import QtQuick.Controls
import QtQuick.Effects

import common

import components.images

Popup {
    id: root

    property alias allChecked: content.allChecked
    property alias validPassword: content.validPassword

    property string password: ""

    focus: false
    closePolicy: Popup.NoAutoClose

    background: Item {
        width: content.width + tip.width
        height: content.height
    }

    contentItem: Item {
        anchors.top: parent.top
        anchors.left: parent.left
        width: content.width + tip.width
        height: content.height

        layer.enabled: true
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: "#44000000"
            shadowHorizontalOffset: 0
            shadowVerticalOffset: 0
            // Old DropShadow radius 16: effective blur = shadowBlur * blurMax
            blurMax: 16
            shadowBlur: 1.0
            autoPaddingEnabled: true
        }

        Row {
            id: mainRow

            anchors.fill: parent

            PasswordInfoContent {
                id: content

                password: root.password
            }

            SvgImage {
                id: tip

                anchors.verticalCenter: parent.verticalCenter
                source: Images.tip
                sourceSize: Qt.size(12, 48)
            }
        }
    }

}
