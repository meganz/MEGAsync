import QtQuick.Layouts

import common

import components.buttons

CardVerticalButton {
    id: root

    property int type: Constants.SyncType.SYNC

    Layout.preferredWidth: width
    Layout.preferredHeight: height
    contentMargin: 24
    contentSpacing: 8
    imageSourceSize: Qt.size(32, 32)
    checkable: false

}


