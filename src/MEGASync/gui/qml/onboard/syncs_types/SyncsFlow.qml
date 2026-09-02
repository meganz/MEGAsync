import QtQuick

import common

import components.views

Item {
    id: root

    required property Component selectiveSyncPageComponent

    readonly property string selectiveSync: "selectiveSync"

    signal syncsFlowMoveToFinal(int syncType)
    signal syncsFlowMoveToBack()

    // added to avoid qml warning.
    function setInitialFocusPosition() { }

    state: root.selectiveSync

    states: [
        State {
            name: root.selectiveSync
            StateChangeScript {
                script: {
                    view.replace(selectiveSyncPageComponent);
                }
            }
        }
    ]

    StackViewBase {
        id: view

        anchors.fill: parent

        onCurrentItemChanged: {
            currentItem.setInitialFocusPosition();
        }
    }
}
