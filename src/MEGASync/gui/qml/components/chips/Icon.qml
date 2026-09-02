import QtQuick

import common

QtObject {
    id: root

    property color colorEnabled: ColorTheme.textInverseAccent
    property color colorDisabled: ColorTheme.textDisabled
    property color colorHovered: ColorTheme.textInverseAccent
    property color colorPressed: ColorTheme.textInverseAccent
    property string source
    property int position: Icon.Position.RIGHT
    property int busyIndicatorPosition: Icon.Position.RIGHT
    property bool busyIndicatorVisible: false
}

