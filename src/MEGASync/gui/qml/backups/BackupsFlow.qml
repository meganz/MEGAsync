import QtQuick
import QtQuick.Controls

import common

import components.views

Item {
    id: root

    required property Component selectFoldersPage
    required property Component confirmFoldersPage

    readonly property string selectBackup: "selectBackup"
    readonly property string confirmBackup: "confirmBackup"

    signal backupFlowMoveToFinal(bool success)
    signal backupFlowMoveToBack

    // Added to avoid qml warning.
    function setInitialFocusPosition() {}

    implicitHeight: view.currentItem.implicitHeight
    height: implicitHeight

    state: root.selectBackup

    states: [
        State {
            name: root.selectBackup
            StateChangeScript {
                script: view.replace(selectFoldersPage);
            }
        },
        State {
            name: root.confirmBackup
            StateChangeScript {
                script: view.replace(confirmFoldersPage);
            }
        }
    ]

    StackViewBase {
        id: view

        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
        }

        implicitHeight: currentItem.implicitHeight

        onCurrentItemChanged: {
            currentItem.setInitialFocusPosition();
        }
    }

    Connections {
        id: selectFolderBackupNavigationConnection

        target: view.currentItem
        ignoreUnknownSignals: true

        function onSelectFolderMoveToBack() {
            root.backupFlowMoveToBack();
        }

        function onSelectFolderMoveToConfirm() {
            backupCandidatesComponentAccess.selectFolderMoveToConfirm();
            root.state = root.confirmBackup;
        }
    }

    Connections {
        id: confirmFolderBackupNavigationConnection

        target: view.currentItem
        ignoreUnknownSignals: true

        function onConfirmFoldersMoveToSelect() {
            backupCandidatesComponentAccess.confirmFoldersMoveToSelect();
            root.state = root.selectBackup;
        }

        function onOpenExclusionsDialog() {
            backupCandidatesComponentAccess.openExclusionsDialog();
        }

        function onConfirmFoldersMoveToFinal(success) {
            root.backupFlowMoveToFinal(success);
        }

        function onCreateBackups() {
            backupCandidatesComponentAccess.createBackups();
        }
    }
}
