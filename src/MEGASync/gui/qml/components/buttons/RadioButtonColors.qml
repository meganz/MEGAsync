import QtQuick

import common

QtObject {
    id: root

    property color pressed: ColorTheme.buttonPrimaryPressed
    property color hover: ColorTheme.buttonPrimaryHover
    property color disabled: ColorTheme.buttonDisabled
    property color enabled: ColorTheme.buttonPrimary
    property color focus: ColorTheme.focusColor

}

