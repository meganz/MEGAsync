import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic

import common

Basic.ProgressBar {
    id: root

    height: 2
    value: 0.0

    onWidthChanged: {
        animation.running = true;
    }

    background: Rectangle {
        id: backgroundRect

        anchors.fill: parent
        radius: height
        color: ColorTheme.surface2
    }

    contentItem: Item {
        id: content

        Rectangle {
            id: contentRect

            width: root.visualPosition * parent.width
            height: parent.height
            radius: height
            color: ColorTheme.buttonPrimary
            visible: !indeterminate
        }

        Rectangle {
            id: indeterminateRect

            width: 30
            height: parent.height
            color: ColorTheme.buttonPrimary
            visible: indeterminate

            SequentialAnimation {
                id: animation

                running: false
                loops: Animation.Infinite

                XAnimator {
                    id: animatorStart

                    target: indeterminateRect
                    from: 0
                    to: root.width - indeterminateRect.width
                    duration: 1500
                }

                XAnimator {
                    id: animatorFinal

                    target: indeterminateRect
                    from: root.width - indeterminateRect.width
                    to: 0
                    duration: 1500
                }
            }
        }

    } // Item: content

}
