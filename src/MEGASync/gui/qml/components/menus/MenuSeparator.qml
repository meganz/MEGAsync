import QtQuick
import QtQuick.Controls as Qml

import common

import components.texts as Texts
import components.images

Qml.MenuSeparator {
    id: root

    readonly property int horizontalMargin: 4

    padding: 0
    topPadding: 0
    bottomPadding: 0

    contentItem: Rectangle {
        anchors.right: parent.right
        anchors.left: parent.left
        anchors.margins: horizontalMargin
        implicitHeight: Constants.dividerThickness
        color: ColorTheme.surface2
    }
}
