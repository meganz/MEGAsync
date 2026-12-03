import QtQuick
import QtQuick.Effects

import common

Button {
    id: root

    readonly property int focusBorderWidth: 4
    readonly property int focusBorderRadius: 10

    property string title
    property string description
    property string imageSource
    property size imageSourceSize

    property Colors colors: Colors {
        background: ColorTheme.pageBackground
        hover: ColorTheme.buttonOutlineBackgroundHover
        pressed: ColorTheme.pageBackground
        border: ColorTheme.borderDisabled
        borderDisabled: ColorTheme.borderDisabled
        borderHover: ColorTheme.borderDisabled
        borderPressed: ColorTheme.borderSubtle
        borderSelected: ColorTheme.borderBrand
    }

    function getBorderColor() {
        if(root.pressed || root.down) {
            return colors.borderPressed;
        }
        else if(root.checked) {
            return colors.borderSelected;
        }
        else if(root.hovered) {
            return  colors.borderHover;
        }
        else if(!root.enabled) {
            return colors.borderDisabled;
        }
        return colors.border;
    }

    function getBackgroundColor() {
        if(root.pressed || root.down) {
            return colors.pressed;
        }
        else if(root.hovered) {
            return colors.hover;
        }
        else if(root.checked) {
            return colors.background;
        }
        else if(!root.enabled) {
            return colors.disabled;
        }
        return colors.background;
    }

    checkable: true
    checked: false
    autoExclusive: true

    background: Rectangle {
        id: focusRect

        color: "transparent"
        radius: root.focusBorderRadius
        border {
            color: root.enabled
                   ? (root.activeFocus ? ColorTheme.focusColor : "transparent")
                   : "transparent"
            width: root.focusBorderWidth
        }

        Rectangle {
            id: buttonBackground

            readonly property int borderRadius: 6

            anchors {
                top: focusRect.top
                left: focusRect.left
                topMargin: root.focusBorderWidth
                leftMargin: root.focusBorderWidth
            }
            width: root.width - 2 * root.focusBorderWidth
            height: root.height - 2 * root.focusBorderWidth
            radius: borderRadius
            color: getBackgroundColor()
            border {
                width: (root.pressed || root.down || root.hovered || root.checked) ? 2 : 1
                color: getBorderColor()
            }

            // Keep the layer alive and toggle only the shadow: flipping
            // layer.enabled would rebuild the FBO + blur chain on every hover
            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: !root.hovered
                shadowColor: "#0d000000"
                shadowHorizontalOffset: 0
                shadowVerticalOffset: 5
                // Old DropShadow radius 5: effective blur = shadowBlur * blurMax
                blurMax: 16
                shadowBlur: 0.3125
                autoPaddingEnabled: true
            }
        }

    } // Rectangle: focusRect

    MouseArea {
        id: mouseArea

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: buttonCursorShape
        onPressed: mouse => {
            mouse.accepted = false;
        }
    }

    Keys.onReleased: event => {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (checkable) {
                checked = true;
            }
            event.accepted = true;
        }
    }
}
