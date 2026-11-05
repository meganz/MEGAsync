import QtQuick

import common

Item {
    id: root

    property double value: 0.0 // from 0 to 1

    Rectangle {
        id: progressBarRect

        height: root.height
        width: root.width * root.value
        color: ColorTheme.buttonPrimaryPressed
    }
}

