import QtQuick
import QtQuick.Controls

import common
import components.images

Switch {
    id: root

    property alias implicitHeight: background.implicitHeight
    property alias implicitWidth: background.implicitWidth

    readonly property int tickImageMarginsToHandle: 3
    readonly property int borderSpacing: 2
    readonly property int defaultHeight: 20
    readonly property int defaultWidth: 40
    readonly property int borderWidth: 2

    function getBackgroundColor() {
        let color = ColorTheme.surface1

        if (root.checked) {
            if (!root.enabled) {
                color = ColorTheme.buttonDisabled
            }
            else if (root.pressed) {
                color = ColorTheme.buttonPrimaryPressed
            }
            else if (root.hovered) {
                color = ColorTheme.buttonPrimaryHover
            }
            else {
                color = ColorTheme.buttonPrimary
            }
        }

        return color;
    }

    function getBackgroundBorderColor() {
        if (!root.enabled) {
            return ColorTheme.buttonDisabled
        }
        else if (root.pressed) {
            return ColorTheme.buttonPrimaryPressed
        }
        else if (root.hovered) {
            return ColorTheme.buttonPrimaryHover
        }
        else {
            return ColorTheme.buttonPrimary;
        }
    }

    function getHandleColor() {
        let color = ColorTheme.surface1

        if (!root.checked) {
            if (!root.enabled) {
                return ColorTheme.buttonDisabled;
            }
            else if (root.pressed) {
                return ColorTheme.buttonPrimaryPressed
            }
            else if (root.hovered) {
                color = ColorTheme.buttonPrimaryHover
            }
            else {
                color = ColorTheme.buttonPrimary
            }
        }

        return color;
    }

    indicator: Rectangle {
        id: background

        implicitWidth: defaultWidth
        implicitHeight: defaultHeight
        x: root.leftPadding
        y: parent.height / 2 - height / 2
        radius: height / 2
        color: getBackgroundColor()
        border.color: getBackgroundBorderColor();
        border.width: borderWidth

        Rectangle {
            id: handle

            x: root.checked ? parent.width - width - parent.border.width : parent.border.width + borderSpacing
            y: root.checked ? parent.border.width : parent.border.width + borderSpacing
            width: root.checked ? parent.height - parent.border.width * 2 : parent.height - parent.border.width * 2 - borderSpacing * 2
            height: width
            radius: height / 2.0
            color: getHandleColor()
            border.color: color

            Behavior on x {
                NumberAnimation {
                    duration: 100
                    easing.type: Easing.InOutQuad
                }
            }

            Behavior on width {
                NumberAnimation {
                    duration: 100
                    easing.type: Easing.InOutQuad
                }
            }

            SvgImage {
                id: tickImage

                anchors.fill: parent
                anchors.margins: tickImageMarginsToHandle
                color: getBackgroundColor() // tick color is exactly the same as the background color.
                source: Images.check_medium_regular_solid
                // Rasterize at the anchors-resolved size: ColorImage renders at
                // sourceSize and no longer stretches to fit like the old OpacityMask.
                // Derived from the handle, not from width/height: SvgImage sizes
                // itself from its image, so reading them here is a binding loop.
                sourceSize: Qt.size(parent.width - 2 * anchors.margins,
                                    parent.height - 2 * anchors.margins)
                visible: root.checked
            }
        }
    }
}
