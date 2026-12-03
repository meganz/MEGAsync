import QtQuick
import QtQuick.Controls as Qml
import QtQuick.Effects

import common

import components.texts as Texts
import components.images

Qml.Menu {
    id: root

    readonly property int defaultPadding: 4
    readonly property int defaultMenuWidth: 240
    readonly property int borderRadius: 8
    property Colors colors: Colors {}

    modal: false
    Qml.Overlay.modal: Rectangle {
        color: "transparent"
    }
    topPadding: defaultPadding
    bottomPadding: defaultPadding

    width: {
        var maxMenuItemWidth = 0;
        for (var menuItemIndex = 0; menuItemIndex < count; menuItemIndex++) {
            var menuItem = itemAt(menuItemIndex);
            if (menuItem && menuItem.implicitWidth > maxMenuItemWidth){
                maxMenuItemWidth = menuItem.implicitWidth;
            }
        }
        return maxMenuItemWidth;
    }

    background: Rectangle {
        implicitWidth: Math.max(defaultMenuWidth, root.width)
        border.width: 1
        border.color: colors.menuBorder
        color: colors.menuBackground
        radius: borderRadius
        layer.enabled: true
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: colors.shadowColor
            shadowHorizontalOffset: 0
            shadowVerticalOffset: 8
            // Old DropShadow radius 8: effective blur = shadowBlur * blurMax
            blurMax: 16
            shadowBlur: 0.5
            autoPaddingEnabled: true
        }
    }

    onVisibleChanged: {
        if (visible && count > 0) {
            itemAt(0).forceActiveFocus();
        }
    }
}
