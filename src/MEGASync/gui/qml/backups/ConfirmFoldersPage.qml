import QtQuick

import common

ConfirmFoldersPageForm {
    id: root

    // added to avoid qml warning.
    function setInitialFocusPosition() { }

    signal openExclusionsDialog
    signal confirmFoldersMoveToSelect
    signal confirmFoldersMoveToFinal(bool success)
    signal createBackups()

    footerButtons {
        leftSecondary.onClicked: {
            root.openExclusionsDialog();
        }

        rightSecondary.onClicked: {
            root.confirmFoldersMoveToSelect();
        }

        rightPrimary.onClicked: {
            footerButtons.enabled = false;
            footerButtons.rightPrimary.icons.busyIndicatorVisible = true;
            root.createBackups();
        }
    }

    Connections {
        target: backupCandidatesAccess

        function onNoneSelected() {
            root.confirmFoldersMoveToSelect();
        }
    }

    Connections {
        target: backupCandidatesComponentAccess

        function onBackupsCreationFinished(success) {
            footerButtons.enabled = true;
            footerButtons.rightPrimary.icons.busyIndicatorVisible = false;
            root.confirmFoldersMoveToFinal(success);
        }
    }
}
