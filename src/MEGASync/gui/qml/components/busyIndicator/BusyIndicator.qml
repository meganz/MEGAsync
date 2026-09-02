import QtQuick
import QtQuick.Controls as Qml
import QtQuick.Shapes
import QtQuick.Effects

import common

import components.images

Qml.BusyIndicator {
    id: root

    property alias color: iconImage.color
    property alias imageSource: iconImage.source
    property alias imageSize: iconImage.sourceSize

    width: imageSize.width
    height: imageSize.height

    contentItem: SvgImage {
        id: iconImage

        source: Images.loader
        anchors.fill: parent
        anchors.centerIn: parent
        visible: root.visible
        // Texture provider for the MultiEffect mask below; smooth avoids
        // nearest-neighbour artifacts while the control rotates
        layer.enabled: true
        layer.smooth: true
    }

    Shape {
        id: gradientOverlay

        anchors.fill: iconImage

        ShapePath {
            strokeColor: "transparent"
            fillGradient: ConicalGradient {
                centerX: gradientOverlay.width / 2
                centerY: gradientOverlay.height / 2
                // Matches Qt5Compat ConicalGradient angle 120: its start was
                // (angle - 90) = 30 deg clockwise from 3 o'clock, and Shapes'
                // QConicalGradient measures counterclockwise, so 360 - 30 = 330
                angle: 330
                GradientStop { position: 0.0; color: "transparent" }
                GradientStop { position: 1.0; color: ColorTheme.iconPrimary }
            }

            startX: 0
            startY: 0
            PathLine { x: gradientOverlay.width; y: 0 }
            PathLine { x: gradientOverlay.width; y: gradientOverlay.height }
            PathLine { x: 0; y: gradientOverlay.height }
            PathLine { x: 0; y: 0 }
        }

        layer.enabled: true
        layer.smooth: true
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: iconImage
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
    }

    RotationAnimator on rotation {
        running: root.visible
        loops: Animation.Infinite
        duration: 2000
        from: 0 ; to: 360
    }

}
